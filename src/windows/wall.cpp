// zirah-windows-wall: the walls one Windows app runs behind (src/windows/CONTRACT.md).
//
//   zirah-windows-wall --id ID --drive LOWER:UPPER:WORK | --plain-drive DIR
//                       [--folder NAME:see|own:PRIVATE]… [--file REL]… [--no-network]
//                       [--no-drives] [--no-screen] [--report] [-- PROGRAM ARGS…]
//   zirah-windows-wall --link URL       (inside the walls: a link the app opened)
//
// Started by zirah-windows (never by hand). One app = one set of walls, shared
// by every program of that app that runs at the same time: the first start makes
// them, later starts are handed to it through its door
// (/run/user/<uid>/zirah-windows/<id>.door, outside the walls).
//
// Two processes:
//   - the porter, outside the walls: keeps the door and the app's link socket.
//     It opens links the app hands it with zirah-open, a few a minute.
//   - the keeper, inside: makes the walls, then starts programs for the porter
//     and waits for every one of them (it is their subreaper, so wineserver and
//     the programs a program starts come back to it). One that closed by itself
//     (crash.h) is told to the porter, and by it to the app's diary (src/diary).
//
// The walls (the same idea as src/seal, for a program that needs its own drive):
//   - user + mount + IPC namespaces, and a network namespace with nothing in it
//     when the app has no internet;
//   - the home folder is empty, apart from the visible folders the app may see
//     (the others are its own private ones) and its C: drive, an overlay: the
//     account's empty Windows drive below, the app's own changes above;
//   - /run/user/<uid> holds only Wayland, the sound server and its link socket;
//     /tmp, /var/tmp and /dev/shm are its own; the system bus, seatd, sshd's
//     local socket and systemd's credentials service are covered over, and so
//     are removable drives when it may not see them;
//   - Landlock: no signals, ptrace or abstract sockets across the walls (the
//     keeper too: all the app's processes share one domain, as wineserver
//     signals and reads its programs);
//   - each program: a seccomp filter (as zirah-seal's, but Windows programs
//     need modify_ldt, and wineserver needs ptrace and process_vm_* within the
//     walls, which Landlock keeps inside).
// The programs run without capabilities (not 0 in the namespace: dropped at exec).
#include "crash.h"

#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <string>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/seccomp.h>
#include <poll.h>
#include <pwd.h>
#include <sched.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#if defined(__x86_64__)
#define WALL_AUDIT_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define WALL_AUDIT_ARCH AUDIT_ARCH_AARCH64
#else
#error "zirah-windows-wall's seccomp filter is written for x86_64 and aarch64"
#endif

#ifndef __NR_open_tree_attr
#define __NR_open_tree_attr -1
#endif
#ifndef __NR_kexec_file_load
#define __NR_kexec_file_load -1
#endif
#ifndef __NR_lookup_dcookie
#define __NR_lookup_dcookie -1
#endif
#ifndef __NR_nfsservctl
#define __NR_nfsservctl -1
#endif

namespace
{
constexpr int kFailed = 70;
const char *const kRuntime = "/usr/lib/zirah/windows/bin/";
const char *const kOpener = "/usr/bin/zirah-open";
const char *const kDiary = "/usr/bin/zirah-diary";
// Started by a putting back, to see whether the app starts (src/diary): what falls
// over this soon isn't its diary's, it's the answer, as the walls' own end code
constexpr long long kChecking = 16000;
constexpr int kFellOver = 71;

const char *const kHiddenFolders[] = {"/run/dbus", "/run/ssh-unix-local", "/run/pcscd"};
const char *const kHiddenSockets[] = {"/run/seatd.sock", "/run/systemd/io.systemd.Credentials"};
const char *const kHiddenOffline[] = {"/run/systemd/resolve", "/run/avahi-daemon"};
const char *const kDrives[] = {"/media", "/run/media", "/mnt"};

// ---- Small helpers ----------------------------------------------------------------

[[noreturn]] void fail(const std::string &what, int err = errno)
{
    std::fprintf(stderr, "zirah-windows-wall: %s%s%s\n", what.c_str(), err ? ": " : "", err ? std::strerror(err) : "");
    std::_Exit(kFailed);
}

void note(const std::string &what) { std::fprintf(stderr, "zirah-windows-wall: %s\n", what.c_str()); }

// Milliseconds since the computer started, as the kernel dates processes
long long sinceBoot()
{
    timespec t{};
    ::clock_gettime(CLOCK_BOOTTIME, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

// …as a moment on the clock
long long onTheClock(long long boot)
{
    timespec t{};
    ::clock_gettime(CLOCK_REALTIME, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000 - (sinceBoot() - boot);
}

// A process's name and when it began; also of one that just ended and isn't reaped yet
std::string nameOf(pid_t pid, long long *born)
{
    char buf[1024];
    const int fd = ::open(("/proc/" + std::to_string(pid) + "/stat").c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return {};
    const ssize_t n = ::read(fd, buf, sizeof buf - 1);
    ::close(fd);
    const std::string s(buf, n > 0 ? size_t(n) : 0);
    const size_t open = s.find('('), close = s.rfind(')');
    if (open == std::string::npos || close == std::string::npos || close < open) return {};
    // The 22nd field, in ticks; the name is the 2nd
    size_t at = close + 1;
    for (int field = 2; field < 22 && at != std::string::npos; ++field) at = s.find(' ', at + (field > 2 ? 1 : 0));
    const long ticks = ::sysconf(_SC_CLK_TCK);
    if (at != std::string::npos && ticks > 0) *born = std::atoll(s.c_str() + at + 1) * 1000LL / ticks;
    return s.substr(open + 1, close - open - 1);
}

bool writeFile(const std::string &path, const std::string &text)
{
    const int fd = ::open(path.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd < 0) return false;
    const bool ok = ::write(fd, text.data(), text.size()) == ssize_t(text.size());
    ::close(fd);
    return ok;
}

bool isDir(const std::string &path)
{
    struct stat st{};
    return ::lstat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

// An app id: [a-z0-9-], 1–40
bool plainId(const std::string &s)
{
    if (s.empty() || s.size() > 40) return false;
    for (char c : s)
        if (!(std::islower(static_cast<unsigned char>(c)) || std::isdigit(static_cast<unsigned char>(c)) || c == '-')) return false;
    return true;
}

// A plain name: no slashes, no dot names (a folder or socket name)
bool plainName(const std::string &s)
{
    if (s.empty() || s.size() > 128 || s == "." || s == "..") return false;
    for (char c : s)
        if (c == '/' || c == '\0' || static_cast<unsigned char>(c) < 0x20) return false;
    return true;
}

// An absolute path without "..", ".", doubled slashes, control characters, or
// the characters overlay's options can't carry
bool cleanPath(const std::string &s, bool forOverlay = false)
{
    if (s.size() < 2 || s[0] != '/' || s.size() > 1024) return false;
    if (s.find("//") != std::string::npos || s.find("/../") != std::string::npos || s.find("/./") != std::string::npos) return false;
    if (s.size() >= 3 && (s.compare(s.size() - 3, 3, "/..") == 0 || s.compare(s.size() - 2, 2, "/.") == 0)) return false;
    for (char c : s) {
        if (static_cast<unsigned char>(c) < 0x20) return false;
        if (forOverlay && (c == ',' || c == ':' || c == '\\')) return false;
    }
    return true;
}

void mkdirOwn(const std::string &path)
{
    if (::mkdir(path.c_str(), 0700) != 0 && errno != EEXIST) fail("can't make " + path);
    struct stat st{};
    if (::lstat(path.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::getuid()) fail(path + " isn't the person's own folder", 0);
}

// The place an entry is shown at: a folder for a folder, an empty file for anything else
void placeholder(const std::string &path, bool dir)
{
    struct stat st{};
    if (::lstat(path.c_str(), &st) == 0) {
        if (S_ISDIR(st.st_mode) == dir && !S_ISLNK(st.st_mode)) return;
        if (S_ISDIR(st.st_mode)) ::rmdir(path.c_str());
        else ::unlink(path.c_str());
    }
    if (dir) {
        if (::mkdir(path.c_str(), 0700) != 0 && errno != EEXIST) fail("can't make " + path);
        return;
    }
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) fail("can't make " + path);
    ::close(fd);
}

void bind(const std::string &from, const std::string &to, unsigned long extra = 0)
{
    if (::mount(from.c_str(), to.c_str(), nullptr, MS_BIND | extra, nullptr) != 0) fail("can't show " + from + " at " + to);
}

void readOnly(const std::string &path)
{
    struct mount_attr attr{};
    attr.attr_set = MOUNT_ATTR_RDONLY;
    if (::syscall(__NR_mount_setattr, AT_FDCWD, path.c_str(), 0, &attr, sizeof attr) != 0) fail("can't make " + path + " read only");
}

void tmpfs(const std::string &path, const char *options)
{
    if (::mount("zirah-windows", path.c_str(), "tmpfs", MS_NOSUID | MS_NODEV, options) != 0) fail("can't make " + path);
}

void coverFolder(const char *path)
{
    if (!isDir(path)) return;
    if (::mount("zirah-windows", path, "tmpfs", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, "size=4k,nr_inodes=1,mode=0755") != 0)
        fail(std::string("can't cover ") + path);
}

void coverSocket(const char *path)
{
    struct stat st{};
    if (::lstat(path, &st) != 0 || S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) return;
    bind("/dev/null", path);
}

bool sendAll(int fd, const std::string &msg)
{
    return ::send(fd, msg.data(), msg.size(), MSG_NOSIGNAL) == ssize_t(msg.size());
}

// One SEQPACKET message, NUL-separated fields
std::vector<std::string> fields(const char *buf, size_t n)
{
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i = 0; i < n; ++i)
        if (buf[i] == '\0') {
            out.emplace_back(buf + start, i - start);
            start = i + 1;
        }
    if (start < n) out.emplace_back(buf + start, n - start);
    return out;
}

std::string join(const std::vector<std::string> &f)
{
    std::string s;
    for (size_t i = 0; i < f.size(); ++i) {
        if (i) s.push_back('\0');
        s += f[i];
    }
    return s;
}

constexpr size_t kMaxMessage = 64 * 1024;

bool peerIsUs(int fd)
{
    ucred cred{};
    socklen_t len = sizeof cred;
    return ::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) == 0 && cred.uid == ::getuid();
}

int listenAt(const std::string &path, int type)
{
    const int fd = ::socket(AF_UNIX, type | SOCK_CLOEXEC, 0);
    if (fd < 0) fail("can't make a socket");
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof addr.sun_path) fail(path + " is too long", 0);
    std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    ::unlink(path.c_str());
    if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0) fail("can't open " + path);
    ::chmod(path.c_str(), 0600);
    if (::listen(fd, 16) != 0) fail("can't listen at " + path);
    return fd;
}

int connectTo(const std::string &path, int type)
{
    const int fd = ::socket(AF_UNIX, type | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof addr.sun_path) { ::close(fd); return -1; }
    std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

// ---- seccomp (each program) --------------------------------------------------------

struct Program
{
    std::vector<sock_filter> f;
    void stmt(__u16 code, __u32 k) { f.push_back(sock_filter{code, 0, 0, k}); }
    void jump(__u16 code, __u32 k, __u8 jt, __u8 jf) { f.push_back(sock_filter{code, jt, jf, k}); }
    void loadNr() { stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)); }
    void loadArg(int i) { stmt(BPF_LD | BPF_W | BPF_ABS, __u32(offsetof(seccomp_data, args) + 8 * i)); }
    void ret(__u32 v) { stmt(BPF_RET | BPF_K, v); }
    void refuse(int nr, int err = EPERM)
    {
        if (nr < 0) return;
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, 1);
        ret(SECCOMP_RET_ERRNO | __u32(err));
    }
    void refuseIfAnyBit(int nr, int arg, __u32 mask)
    {
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, 4);
        loadArg(arg);
        jump(BPF_JMP | BPF_JSET | BPF_K, mask, 0, 1);
        ret(SECCOMP_RET_ERRNO | EPERM);
        loadNr();
    }
    void refuseIfEqual(int nr, int arg, std::initializer_list<__u32> values)
    {
        const int n = int(values.size());
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, __u8(n + 3));
        loadArg(arg);
        int k = 0;
        for (__u32 v : values) {
            jump(BPF_JMP | BPF_JEQ | BPF_K, v, __u8(n - k - 1), k == n - 1 ? 1 : 0);
            ++k;
        }
        ret(SECCOMP_RET_ERRNO | EPERM);
        loadNr();
    }
};

bool seccompFilter()
{
    Program p;
    p.stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch));
#if defined(__x86_64__)
    // 32-bit system calls: two of them are Wine's own, for every 32-bit Windows
    // program (ntdll's alloc_fs_sel and modify_ldt, through int 0x80: they give
    // a thread the segment its Windows data is reached by, and touch nothing
    // else). Windows programs make none, so any other one ends the program.
    p.jump(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_I386, 0, 5);
    p.loadNr();
    p.jump(BPF_JMP | BPF_JEQ | BPF_K, 243 /* i386 set_thread_area */, 1, 0);
    p.jump(BPF_JMP | BPF_JEQ | BPF_K, 123 /* i386 modify_ldt */, 0, 1);
    p.ret(SECCOMP_RET_ALLOW);
    p.ret(SECCOMP_RET_KILL_PROCESS);
#endif
    p.jump(BPF_JMP | BPF_JEQ | BPF_K, WALL_AUDIT_ARCH, 1, 0);
    p.ret(SECCOMP_RET_KILL_PROCESS);
    p.loadNr();
#if defined(__x86_64__)
    p.jump(BPF_JMP | BPF_JGE | BPF_K, 0x40000000 /* __X32_SYSCALL_BIT */, 0, 1);
    p.ret(SECCOMP_RET_KILL_PROCESS);
#endif
    for (int nr : {__NR_unshare, __NR_setns, __NR_mount, __NR_umount2, __NR_mount_setattr, __NR_move_mount, __NR_open_tree,
                   __NR_open_tree_attr, __NR_fsopen, __NR_fsconfig, __NR_fsmount, __NR_fspick, __NR_pivot_root, __NR_chroot})
        p.refuse(nr);
    // ptrace and process_vm_*: wineserver reads and suspends its programs;
    // Landlock keeps both inside the walls
    for (int nr : {__NR_kcmp, __NR_pidfd_getfd, __NR_bpf, __NR_perf_event_open, __NR_userfaultfd, __NR_io_uring_setup,
                   __NR_io_uring_enter, __NR_io_uring_register, __NR_keyctl, __NR_add_key, __NR_request_key, __NR_kexec_load,
                   __NR_kexec_file_load, __NR_init_module, __NR_finit_module, __NR_delete_module, __NR_open_by_handle_at,
                   __NR_name_to_handle_at, __NR_syslog, __NR_reboot, __NR_acct, __NR_swapon, __NR_swapoff, __NR_quotactl,
                   __NR_lookup_dcookie, __NR_nfsservctl, __NR_vhangup, __NR_settimeofday, __NR_clock_settime,
                   __NR_clock_adjtime, __NR_adjtimex, __NR_sethostname, __NR_setdomainname})
        p.refuse(nr);
#if defined(__x86_64__)
    // modify_ldt stays: 32-bit Windows programs need their own segments
    for (int nr : {__NR_iopl, __NR_ioperm, __NR_uselib, __NR__sysctl})
        p.refuse(nr);
#endif
    p.refuse(__NR_clone3, ENOSYS);
    p.refuseIfAnyBit(__NR_clone, 0,
                     CLONE_NEWNS | CLONE_NEWCGROUP | CLONE_NEWUTS | CLONE_NEWIPC | CLONE_NEWUSER | CLONE_NEWPID | CLONE_NEWNET | CLONE_NEWTIME);
    p.refuseIfEqual(__NR_ioctl, 1, {TIOCSTI, TIOCLINUX});
    p.ret(SECCOMP_RET_ALLOW);
    sock_fprog prog{static_cast<unsigned short>(p.f.size()), p.f.data()};
    return ::syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER, 0, &prog) == 0;
}

bool landlockScope()
{
#ifdef LANDLOCK_SCOPE_SIGNAL
    const long abi = ::syscall(__NR_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION);
    if (abi < 6) {
        note("this kernel's Landlock can't scope signals and abstract sockets");
        return true;
    }
    landlock_ruleset_attr attr{};
    attr.scoped = LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET | LANDLOCK_SCOPE_SIGNAL;
    const int fd = int(::syscall(__NR_landlock_create_ruleset, &attr, offsetof(landlock_ruleset_attr, scoped) + sizeof attr.scoped, 0));
    if (fd < 0) return false;
    const long rc = ::syscall(__NR_landlock_restrict_self, fd, 0);
    ::close(fd);
    return rc == 0;
#else
    return true;
#endif
}

// ---- Settings ------------------------------------------------------------------------

struct Folder
{
    std::string name;      // relative to home ("Documents")
    bool see = false;      // the person's own; otherwise the app's private one
    std::string own;       // the private one (absolute)
};

struct Settings
{
    std::string id;
    std::string lower, upper, work;   // the overlay drive
    std::string plain;                // or a plain folder as the drive (making the account's empty drive)
    std::vector<Folder> folders;
    bool network = true, drives = true, screen = true, report = false;
    std::vector<std::string> program;   // first program and its arguments (may be empty)
    std::vector<std::string> files;     // the first program's files: "SLOT\t/abs/path"
    std::string cwd;                    // the first program's folder (inside the walls)
};

std::vector<std::string> split(const std::string &s, char sep)
{
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
        const size_t at = s.find(sep, start);
        out.push_back(s.substr(start, at == std::string::npos ? std::string::npos : at - start));
        if (at == std::string::npos) break;
        start = at + 1;
    }
    return out;
}

[[noreturn]] void usage()
{
    std::fprintf(stderr,
                 "usage: zirah-windows-wall --id ID (--drive LOWER:UPPER:WORK | --plain-drive DIR) [--folder NAME:see|own:PRIVATE]…\n"
                 "                           [--file SLOT<tab>PATH]… [--cwd DIR] [--no-network] [--no-drives] [--no-screen] [--report]\n"
                 "                           [-- PROGRAM ARGS…]\n"
                 "       zirah-windows-wall --link URL\n"
                 "(started by zirah-windows)\n");
    std::_Exit(2);
}

Settings parse(int argc, char *argv[])
{
    Settings s;
    int i = 1;
    for (; i < argc; ++i) {
        const std::string a = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) usage();
            return argv[++i];
        };
        if (a == "--") { ++i; break; }
        if (a == "--id") s.id = value();
        else if (a == "--drive") {
            const auto p = split(value(), ':');
            if (p.size() != 3) usage();
            s.lower = p[0], s.upper = p[1], s.work = p[2];
        } else if (a == "--plain-drive") s.plain = value();
        else if (a == "--folder") {
            const auto p = split(value(), ':');
            if (p.size() < 2 || (p[1] != "see" && p[1] != "own")) usage();
            Folder f{p[0], p[1] == "see", p.size() > 2 ? p[2] : std::string()};
            if (!plainName(f.name) || (!f.see && !cleanPath(f.own))) fail("a folder isn't plain: " + p[0], 0);
            s.folders.push_back(f);
        } else if (a == "--file") s.files.push_back(value());
        else if (a == "--cwd") {
            s.cwd = value();
            if (!cleanPath(s.cwd)) fail("the program's folder isn't plain", 0);
        }
        else if (a == "--no-network") s.network = false;
        else if (a == "--no-drives") s.drives = false;
        else if (a == "--no-screen") s.screen = false;
        else if (a == "--report") s.report = true;
        else usage();
    }
    for (; i < argc; ++i) s.program.push_back(argv[i]);
    if (!plainId(s.id)) fail("the app id isn't plain", 0);
    if (s.plain.empty() == s.lower.empty()) usage();
    for (const std::string &p : {s.lower, s.upper, s.work, s.plain})
        if (!p.empty() && !cleanPath(p, true)) fail("a drive path isn't plain: " + p, 0);
    return s;
}

// Programs the walls start: only the Windows runtime's own
bool allowedProgram(const std::string &p)
{
    const std::string dir = kRuntime;
    if (p.compare(0, dir.size(), dir) != 0) return false;
    const std::string name = p.substr(dir.size());
    return name == "wine" || name == "wineserver";
}

// ---- The keeper (inside the walls) ----------------------------------------------

struct Keeper
{
    Settings s;
    std::string home, run;
    // The places the walls cover, as they were before (files handed in later are
    // found through these): the home folder, /tmp, /var/tmp, removable drives
    std::vector<std::pair<std::string, int>> before;
    int porter = -1;       // to the porter: requests in, answers out
    std::map<pid_t, std::string> waiting;   // program → request whose answer waits for its end
    bool started = false;
    time_t born = 0;
    unsigned opened = 0;
    zirahwindows::CrashWatch crashes;

    // A file handed to a program: shown at ~/.opened/SLOT/NAME. Paths under the
    // home folder are found from before the walls; others as they are here.
    std::string showFile(const std::string &spec)
    {
        const size_t tab = spec.find('\t');
        if (tab == std::string::npos) return "the file isn't named";
        const std::string slot = spec.substr(0, tab), path = spec.substr(tab + 1);
        for (char c : slot)
            if (!(std::isalnum(static_cast<unsigned char>(c)))) return "the slot isn't plain";
        if (slot.empty() || slot.size() > 32 || !cleanPath(path)) return "the file's path isn't plain";
        const size_t cut = path.rfind('/');
        const std::string name = path.substr(cut + 1);
        if (!plainName(name)) return "the file's name isn't plain";
        int src = -1;
        const std::pair<std::string, int> *from = nullptr;
        for (const auto &b : before)
            if (path.compare(0, b.first.size() + 1, b.first + "/") == 0 && (!from || b.first.size() > from->first.size())) from = &b;
        if (from)
            src = int(::syscall(__NR_open_tree, from->second, path.substr(from->first.size() + 1).c_str(), OPEN_TREE_CLONE | OPEN_TREE_CLOEXEC));
        else
            src = int(::syscall(__NR_open_tree, AT_FDCWD, path.c_str(), OPEN_TREE_CLONE | OPEN_TREE_CLOEXEC));
        if (src < 0) return std::string("can't reach the file: ") + std::strerror(errno);
        const std::string dir = home + "/.opened/" + slot;
        ::mkdir((home + "/.opened").c_str(), 0700);
        ::mkdir(dir.c_str(), 0700);
        const std::string to = dir + '/' + name;
        struct stat st{};
        if (::fstat(src, &st) != 0) { ::close(src); return "can't look at the file"; }
        if (S_ISDIR(st.st_mode)) ::mkdir(to.c_str(), 0700);
        else {
            const int fd = ::open(to.c_str(), O_WRONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
            if (fd >= 0) ::close(fd);
        }
        const long rc = ::syscall(__NR_move_mount, src, "", AT_FDCWD, to.c_str(), MOVE_MOUNT_F_EMPTY_PATH);
        const int err = errno;
        ::close(src);
        if (rc != 0) return std::string("can't show the file: ") + std::strerror(err);
        ++opened;
        return {};
    }

    // Starts one program: "" or why not
    std::string start(const std::string &cwd, const std::vector<std::string> &files, const std::vector<std::string> &args, pid_t *pid)
    {
        if (args.empty() || !allowedProgram(args[0])) return "not a program of the Windows runtime";
        for (const std::string &f : files)
            if (std::string why = showFile(f); !why.empty()) return why;
        const pid_t child = ::fork();
        if (child < 0) return "can't start it";
        if (child == 0) {
            ::close(porter);
            for (const auto &b : before) ::close(b.second);
            sigset_t none;
            sigemptyset(&none);
            ::sigprocmask(SIG_SETMASK, &none, nullptr);
            ::signal(SIGPIPE, SIG_DFL);
            ::setsid();
            if (cwd.empty() || ::chdir(cwd.c_str()) != 0) {
                if (::chdir(home.c_str()) != 0) ::_exit(kFailed);
            }
            // No pipes or sockets as the program's standard streams. On Windows a
            // program opened from the desktop has none; here they would be the
            // journal's socket (an app opened from the dock), which Wine hands the
            // program as a pipe it can't open: Node and so every Electron app (VS
            // Code, Slack, Discord, Teams) stops at start with "open EBADF". They
            // become /dev/null; a file or a terminal (someone running it from a
            // shell, ZIRAH_WINDOWS_DEBUG) stays as it is.
            if (const int null = ::open("/dev/null", O_RDWR | O_CLOEXEC); null >= 0) {
                for (int fd = 0; fd <= 2; ++fd) {
                    struct stat st;
                    if (::fstat(fd, &st) != 0 || S_ISSOCK(st.st_mode) || S_ISFIFO(st.st_mode)) ::dup2(null, fd);
                }
                ::close(null);
            }
            if (!seccompFilter()) {
                note("seccomp refused the program's filter");
                ::_exit(kFailed);
            }
            std::vector<char *> argv;
            for (const std::string &a : args) argv.push_back(const_cast<char *>(a.c_str()));
            argv.push_back(nullptr);
            ::execv(argv[0], argv.data());
            ::_exit(127);
        }
        started = true;
        *pid = child;
        return {};
    }

    void answer(const std::vector<std::string> &f) { sendAll(porter, join(f)); }

    void handle(const std::vector<std::string> &f)
    {
        // S, ID, REPORT, CWD, NFILES, FILES…, ARGS…
        if (f.size() >= 2 && f[0] == "K") {
            stopAll();
            return;
        }
        if (f.size() < 5 || f[0] != "S") return;
        const std::string &id = f[1];
        const bool report = f[2] == "1";
        const size_t nfiles = size_t(std::atoi(f[4].c_str()));
        if (nfiles > 64 || f.size() < 5 + nfiles + 1) {
            answer({"N", id, "the request isn't whole"});
            return;
        }
        const std::vector<std::string> files(f.begin() + 5, f.begin() + 5 + long(nfiles));
        const std::vector<std::string> args(f.begin() + 5 + long(nfiles), f.end());
        pid_t pid = 0;
        const std::string why = start(f[3], files, args, &pid);
        if (!why.empty()) {
            answer({"N", id, why});
            return;
        }
        answer({"O", id, std::to_string(pid)});
        if (report) waiting[pid] = id;
        else crashes.started(pid, sinceBoot());
    }

    // Closed by itself: for the app's diary, which the porter can reach
    void tellCrash(bool last)
    {
        zirahwindows::CrashWatch::Crash c;
        if (crashes.due(sinceBoot(), last, &c)) answer({"C", c.first ? "1" : "0", std::to_string(onTheClock(c.from)), std::to_string(onTheClock(c.gone)), std::to_string(onTheClock(c.run))});
    }

    void stopAll()
    {
        crashes.stopping();
        // wineserver -k ends every program on this drive; whatever is left after
        // that (or without it) ends with the keeper's signal to its domain
        const pid_t k = ::fork();
        if (k == 0) {
            if (!seccompFilter()) ::_exit(kFailed);
            const std::string ws = std::string(kRuntime) + "wineserver";
            ::execl(ws.c_str(), ws.c_str(), "-k", static_cast<char *>(nullptr));
            ::_exit(127);
        }
        ::alarm(4);
    }

    [[noreturn]] void loop()
    {
        ::prctl(PR_SET_CHILD_SUBREAPER, 1);
        sigset_t mask;
        sigemptyset(&mask);
        sigaddset(&mask, SIGCHLD);
        sigaddset(&mask, SIGALRM);
        sigaddset(&mask, SIGTERM);
        ::sigprocmask(SIG_BLOCK, &mask, nullptr);
        const int sfd = ::signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK);
        if (sfd < 0) fail("can't watch signals");
        born = ::time(nullptr);

        if (!s.program.empty()) {
            pid_t pid = 0;
            const std::string why = start(s.cwd, s.files, s.program, &pid);
            if (!why.empty()) fail("can't start the program: " + why, 0);
            answer({"O", "0", std::to_string(pid)});
            if (s.report) waiting[pid] = "0";
            else crashes.started(pid, sinceBoot());
        }

        bool porterGone = false;
        for (;;) {
            // Reap
            for (;;) {
                // Looked at before it's reaped: its name is gone after that
                siginfo_t si{};
                if (::waitid(P_ALL, 0, &si, WEXITED | WNOHANG | WNOWAIT) == 0 && si.si_pid > 0) {
                    long long from = 0;
                    const std::string name = nameOf(si.si_pid, &from);
                    crashes.ended(si.si_pid, name, from, sinceBoot());
                }
                int status = 0;
                const pid_t p = si.si_pid > 0 ? ::waitpid(si.si_pid, &status, WNOHANG) : ::waitpid(-1, &status, WNOHANG);
                if (p <= 0) {
                    if (p < 0 && errno == ECHILD && (started || ::time(nullptr) - born > 20 || porterGone)) {
                        // Nothing runs any more: the walls come down
                        tellCrash(true);
                        ::_exit(0);
                    }
                    break;
                }
                auto it = waiting.find(p);
                if (it != waiting.end()) {
                    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
                    answer({"X", it->second, std::to_string(code)});
                    waiting.erase(it);
                }
            }
            tellCrash(false);
            const long long soon = crashes.wait(sinceBoot());
            pollfd p[2] = {{sfd, POLLIN, 0}, {porterGone ? -1 : porter, POLLIN, 0}};
            if (::poll(p, 2, soon < 0 || soon > 1000 ? 1000 : int(soon) + 1) < 0 && errno != EINTR) fail("can't wait");
            if (p[0].revents & POLLIN) {
                signalfd_siginfo si{};
                while (::read(sfd, &si, sizeof si) == sizeof si) {
                    if (si.ssi_signo == SIGTERM) stopAll();
                    if (si.ssi_signo == SIGALRM) ::kill(-1, SIGKILL);   // only the app's processes: Landlock's domain
                }
            }
            if (p[1].revents & (POLLIN | POLLHUP | POLLERR)) {
                char buf[kMaxMessage];
                const ssize_t n = ::recv(porter, buf, sizeof buf, 0);
                if (n > 0) handle(fields(buf, size_t(n)));
                else if (n == 0 || (errno != EINTR && errno != EAGAIN)) {
                    // The porter went (stopped from outside): end the programs too
                    porterGone = true;
                    stopAll();
                }
            }
        }
    }
};

// Makes the walls in this (new) process and becomes the keeper
[[noreturn]] void keeper(const Settings &s, int porter, const std::string &own)
{
    Keeper k;
    k.s = s;
    k.porter = porter;
    const uid_t uid = ::getuid();
    const gid_t gid = ::getgid();
    const passwd *pw = ::getpwuid(uid);
    if (!pw || !pw->pw_dir || !cleanPath(pw->pw_dir)) fail("the home folder isn't known", 0);
    k.home = pw->pw_dir;
    k.run = "/run/user/" + std::to_string(uid);


    int flags = CLONE_NEWUSER | CLONE_NEWNS | CLONE_NEWIPC;
    if (!s.network) flags |= CLONE_NEWNET;
    if (::unshare(flags) != 0) fail("can't make the app's namespaces");
    if (!writeFile("/proc/self/setgroups", "deny") || !writeFile("/proc/self/uid_map", std::to_string(uid) + ' ' + std::to_string(uid) + " 1")
        || !writeFile("/proc/self/gid_map", std::to_string(gid) + ' ' + std::to_string(gid) + " 1"))
        fail("can't map the person's number");
    if (::mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) != 0) fail("can't make the mounts private");
    // (In the new namespace: mounts are cloned only from one's own)
    for (const std::string &place : {k.home, std::string("/tmp"), std::string("/var/tmp"), std::string("/media"), std::string("/run/media")}) {
        const int fd = ::open(place.c_str(), O_PATH | O_DIRECTORY | O_CLOEXEC);
        if (fd >= 0) k.before.emplace_back(place, fd);
        else if (place == k.home) fail("can't open the home folder");
    }

    // ---- The home folder, made aside and then put over the real one ----------
    const std::string stage = own + "/.home";
    tmpfs(stage, "mode=0700,size=512m");
    const std::string drive = stage + "/.windows";
    ::mkdir(drive.c_str(), 0700);
    if (!s.plain.empty()) bind(s.plain, drive);
    else {
        // The account's empty drive below (never written), the app's own changes above
        const std::string opts = "lowerdir=" + s.lower + ",upperdir=" + s.upper + ",workdir=" + s.work + ",userxattr";
        for (int tries = 0;; ++tries) {
            if (::mount("overlay", drive.c_str(), "overlay", MS_NOSUID | MS_NODEV, opts.c_str()) == 0) break;
            // EBUSY: the walls that just came down still hold it for a moment
            if (errno != EBUSY || tries >= 30) fail("can't make its C: drive");
            ::usleep(100 * 1000);
        }
    }
    for (const Folder &f : s.folders) {
        const std::string to = stage + '/' + f.name;
        ::mkdir(to.c_str(), 0700);
        if (f.see) {
            const std::string from = k.home + '/' + f.name;
            if (isDir(from)) bind(from, to, MS_REC);
        } else {
            mkdirOwn(f.own);
            bind(f.own, to);
        }
    }
    // What Windows programs' fonts and folders are found from
    for (const char *rel : {".config/user-dirs.dirs", ".local/share/fonts", ".config/fontconfig"}) {
        const std::string from = k.home + '/' + rel;
        struct stat st{};
        if (::stat(from.c_str(), &st) != 0) continue;
        std::string to = stage;
        const auto parts = split(rel, '/');
        for (size_t i = 0; i + 1 < parts.size(); ++i) {
            to += '/' + parts[i];
            ::mkdir(to.c_str(), 0700);
        }
        to += '/' + parts.back();
        placeholder(to, S_ISDIR(st.st_mode));
        bind(from, to, MS_REC);
        readOnly(to);
    }
    bind(stage, k.home, MS_REC);
    if (::umount2(stage.c_str(), MNT_DETACH) != 0) fail("can't put the home folder in place");

    // ---- The runtime folder: Wayland, the sound server, the app's link socket -----
    if (s.screen) {
        const char *display = std::getenv("WAYLAND_DISPLAY");
        const std::string name = display && *display ? display : "wayland-0";
        struct stat st{};
        if (plainName(name) && ::lstat((own + '/' + name).c_str(), &st) == 0 && S_ISREG(st.st_mode)) bind(k.run + '/' + name, own + '/' + name);
    }
    if (isDir(own + "/pulse") && isDir(k.run + "/pulse")) {
        // (whole: in a once-locker, src/once, the sound server's socket is a mount of its own in there)
        bind(k.run + "/pulse", own + "/pulse", MS_REC);
        readOnly(own + "/pulse");
    }
    bind(own, k.run, MS_REC);
    tmpfs("/tmp", "mode=1777");
    tmpfs("/var/tmp", "mode=1777");
    if (isDir("/dev/shm")) tmpfs("/dev/shm", "mode=1777");
    for (const char *f : kHiddenFolders) coverFolder(f);
    for (const char *f : kHiddenSockets) coverSocket(f);
    if (!s.network)
        for (const char *f : kHiddenOffline) coverFolder(f);
    if (!s.drives)
        for (const char *f : kDrives) coverFolder(f);

    if (!landlockScope()) fail("Landlock refused the walls' scope");

    ::unsetenv("DBUS_SESSION_BUS_ADDRESS");
    ::unsetenv("DISPLAY");   // Wayland only
    ::unsetenv("SSH_AUTH_SOCK");
    ::unsetenv("GNUPGHOME");
    if (!s.screen) ::unsetenv("WAYLAND_DISPLAY");
    ::setenv("ZIRAH_WINDOWS_APP", s.id.c_str(), 1);
    ::setenv("XDG_RUNTIME_DIR", k.run.c_str(), 1);
    if (::chdir(k.home.c_str()) != 0) fail("can't go home");
    k.loop();
}

// ---- The porter (outside) -------------------------------------------------------------

// A link the app opened: to zirah-open, a few a minute
struct LinkGate
{
    time_t window = 0;
    int count = 0;
    bool allow()
    {
        const time_t now = ::time(nullptr);
        if (now - window >= 60) window = now, count = 0;
        return ++count <= 12;
    }
};

bool goodLink(const std::string &url)
{
    if (url.size() > 4096) return false;
    for (char c : url)
        if (static_cast<unsigned char>(c) <= 0x20 || c == 0x7f) return false;
    return url.rfind("https://", 0) == 0 || url.rfind("http://", 0) == 0 || url.rfind("mailto:", 0) == 0;
}

void openLink(const std::string &url)
{
    const pid_t a = ::fork();
    if (a != 0) {
        if (a > 0) ::waitpid(a, nullptr, 0);
        return;
    }
    if (::fork() != 0) ::_exit(0);   // the opener isn't the porter's child
    ::setsid();
    const int null = ::open("/dev/null", O_RDWR);
    if (null >= 0) ::dup2(null, 0);
    ::execl(kOpener, kOpener, "url", url.c_str(), static_cast<char *>(nullptr));
    ::_exit(127);
}

// The app closed by itself: one line in its diary. The diary's service asks whose
// child says so (this porter's, for its own app only), so it's waited for at the end.
struct DiaryTeller
{
    std::vector<pid_t> out;
    long long last = 0;
    int count = 0;

    void tell(const std::string &app, const std::string &first, long long from, long long gone, long long run)
    {
        const long long now = sinceBoot();
        if (count >= 200 || (last && now - last < 2000) || ::access(kDiary, X_OK) != 0) return;
        last = now;
        ++count;
        const std::string key = "windows:" + app, f = std::to_string(from), g = std::to_string(gone), r = std::to_string(run);
        const pid_t pid = ::fork();
        if (pid == 0) {
            sigset_t none;
            sigemptyset(&none);
            ::sigprocmask(SIG_SETMASK, &none, nullptr);
            ::signal(SIGPIPE, SIG_DFL);
            if (const int null = ::open("/dev/null", O_RDWR); null >= 0) {
                ::dup2(null, 0);
                ::dup2(null, 1);
            }
            ::close_range(3, ~0U, 0);
            ::execl(kDiary, kDiary, "crashed", key.c_str(), "--from", f.c_str(), "--gone", g.c_str(), "--run", r.c_str(), first == "1" ? "--first" : static_cast<char *>(nullptr), static_cast<char *>(nullptr));
            ::_exit(127);
        }
        if (pid > 0) out.push_back(pid);
    }
    // Those that are done; at the end, up to `ms` for the others
    void reap(int ms = 0)
    {
        for (;; ms -= 50) {
            for (size_t i = out.size(); i-- > 0;)
                if (::waitpid(out[i], nullptr, WNOHANG) != 0) out.erase(out.begin() + long(i));
            if (out.empty() || ms <= 0) return;
            ::usleep(50 * 1000);
        }
    }
};

struct Client
{
    int fd;
    std::string id;
    bool report;   // waits for the program's end too
};

[[noreturn]] void porter(const Settings &s, const std::string &doorPath, int door, int lock, const std::string &own)
{
    // The door's own file, to take away only ours when the walls come down
    struct stat doorFile{};
    ::stat(doorPath.c_str(), &doorFile);
    int pair[2];
    if (::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair) != 0) fail("can't talk to the keeper");
    const std::string linkPath = own + "/zirah-windows-link";
    const int link = listenAt(linkPath, SOCK_STREAM);

    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGCHLD);
    sigaddset(&mask, SIGTERM);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGHUP);
    ::sigprocmask(SIG_BLOCK, &mask, nullptr);

    const pid_t inside = ::fork();
    if (inside < 0) fail("can't start the keeper");
    if (inside == 0) {
        ::close(pair[0]);
        ::close(door);
        ::close(link);
        ::close(lock);
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
        keeper(s, pair[1], own);
    }
    ::close(pair[1]);
    const int k = pair[0];
    // The walls are being made; the door is open from now on
    ::flock(lock, LOCK_UN);
    ::close(lock);

    const int sfd = ::signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK);
    std::vector<Client> clients;   // waiting for an answer
    unsigned next = 1;
    LinkGate gate;
    DiaryTeller diary;
    const bool checking = std::getenv("ZIRAH_DIARY_CHECKING") != nullptr;
    const long long since = onTheClock(sinceBoot());
    bool fellOver = false;
    int exitCode = 0;
    bool keeperGone = false;

    // C, FIRST, FROM, GONE, RUN: the app closed by itself. It comes from inside, so only
    // the moments are taken from it, and only sensible ones
    auto crashed = [&](const std::vector<std::string> &f) {
        if (f.size() != 5 || f[0] != "C") return false;
        const long long now = onTheClock(sinceBoot()) + 5, from = std::atoll(f[2].c_str()), gone = std::atoll(f[3].c_str()), run = std::atoll(f[4].c_str());
        if (run < since - 1000 || from < run - 1000 || gone < from - 1000 || gone > now || s.id.rfind("once-", 0) == 0) return true;
        if (checking && from < since + kChecking) fellOver = true;
        else diary.tell(s.id, f[1], from, gone, run);
        return true;
    };
    auto closeDoor = [&]() {
        if (door < 0) return;
        // Only our own door (a later app start may have made a new one)
        struct stat now{};
        if (::stat(doorPath.c_str(), &now) == 0 && now.st_ino == doorFile.st_ino && now.st_dev == doorFile.st_dev) ::unlink(doorPath.c_str());
        ::close(door);
        door = -1;
    };

    for (;;) {
        std::vector<pollfd> p{{sfd, POLLIN, 0}, {keeperGone ? -1 : k, POLLIN, 0}, {door, POLLIN, 0}, {link, POLLIN, 0}};
        for (const Client &c : clients) p.push_back({c.fd, POLLIN, 0});
        if (::poll(p.data(), p.size(), -1) < 0 && errno != EINTR) fail("can't wait");

        if (p[0].revents & POLLIN) {
            signalfd_siginfo si{};
            while (::read(sfd, &si, sizeof si) == sizeof si) {
                if (si.ssi_signo == SIGCHLD) {
                    diary.reap();
                    int status = 0;
                    if (::waitpid(inside, &status, WNOHANG) == inside) {
                        keeperGone = true;
                        exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
                    }
                } else {
                    // Stopped (the app's unit, the session ending): the keeper ends the programs
                    closeDoor();
                    const std::string stop = join({"K", "0"});
                    sendAll(k, stop);
                }
            }
        }
        if (keeperGone) {
            closeDoor();
            // Its last word may still lie there
            char buf[kMaxMessage];
            for (ssize_t n; (n = ::recv(k, buf, sizeof buf, MSG_DONTWAIT)) > 0;) crashed(fields(buf, size_t(n)));
            for (const Client &c : clients) {
                sendAll(c.fd, join({"N", "the app's walls came down"}));
                ::close(c.fd);
            }
            ::unlink(linkPath.c_str());
            diary.reap(5000);
            std::_Exit(fellOver && exitCode == 0 ? kFellOver : exitCode);
        }
        if (p[1].revents & (POLLIN | POLLHUP)) {
            char buf[kMaxMessage];
            const ssize_t n = ::recv(k, buf, sizeof buf, MSG_DONTWAIT);
            if (n > 0) {
                std::vector<std::string> f = fields(buf, size_t(n));
                if (!crashed(f) && f.size() >= 2) {
                    const std::string id = f[1];
                    f.erase(f.begin() + 1);
                    if (id == "0" && s.report) {
                        // The first program (from the command line): on standard output
                        std::printf("%s %s\n", f[0] == "O" ? "started" : f[0] == "X" ? "ended" : "refused", f.size() > 1 ? f[1].c_str() : "");
                        std::fflush(stdout);
                    }
                    for (size_t i = 0; i < clients.size(); ++i)
                        if (clients[i].id == id) {
                            const bool last = f[0] != "O" || !clients[i].report;
                            sendAll(clients[i].fd, join(f));
                            if (last) {
                                ::close(clients[i].fd);
                                clients.erase(clients.begin() + long(i));
                            }
                            break;
                        }
                }
            }
        }
        if (door >= 0 && (p[2].revents & POLLIN)) {
            const int c = ::accept4(door, nullptr, nullptr, SOCK_CLOEXEC);
            if (c >= 0) {
                char buf[kMaxMessage];
                pollfd w{c, POLLIN, 0};
                ssize_t n = -1;
                if (peerIsUs(c) && ::poll(&w, 1, 2000) == 1) n = ::recv(c, buf, sizeof buf, 0);
                std::vector<std::string> f = n > 0 ? fields(buf, size_t(n)) : std::vector<std::string>{};
                if (f.size() >= 1 && (f[0] == "S" || f[0] == "K")) {
                    const std::string id = std::to_string(next++);
                    f.insert(f.begin() + 1, id);
                    const bool report = f[0] == "S" && f.size() > 2 && f[2] == "1";
                    if (!sendAll(k, join(f))) {
                        sendAll(c, join({"N", "the app's walls are coming down"}));
                        ::close(c);
                    } else if (f[0] == "K") {
                        sendAll(c, join({"O", "0"}));
                        ::close(c);
                    } else {
                        clients.push_back({c, id, report});
                    }
                } else {
                    ::close(c);
                }
            }
        }
        if (p[3].revents & POLLIN) {
            const int c = ::accept4(link, nullptr, nullptr, SOCK_CLOEXEC);
            if (c >= 0) {
                char buf[4200];
                pollfd w{c, POLLIN, 0};
                ssize_t n = -1;
                if (peerIsUs(c) && ::poll(&w, 1, 1000) == 1) n = ::recv(c, buf, sizeof buf - 1, 0);
                if (n > 4) {
                    std::string line(buf, size_t(n));
                    if (const size_t nl = line.find('\n'); nl != std::string::npos) line.resize(nl);
                    if (line.rfind("url ", 0) == 0 && goodLink(line.substr(4)) && gate.allow()) openLink(line.substr(4));
                }
                ::close(c);
            }
        }
        for (size_t i = 4; i < p.size(); ++i)
            if (p[i].revents & (POLLHUP | POLLERR)) {
                // A client that stopped waiting: its program runs on
                const int fd = p[i].fd;
                for (size_t j = 0; j < clients.size(); ++j)
                    if (clients[j].fd == fd) {
                        ::close(fd);
                        clients.erase(clients.begin() + long(j));
                        break;
                    }
            }
    }
}

// Hands a start to the app's running walls: true when they took it
bool handOver(const std::string &doorPath, const Settings &s)
{
    const int fd = connectTo(doorPath, SOCK_SEQPACKET);
    if (fd < 0) return false;
    std::vector<std::string> f{"S", s.report ? "1" : "0", s.cwd, std::to_string(s.files.size())};
    for (const std::string &x : s.files) f.push_back(x);
    for (const std::string &x : s.program) f.push_back(x);
    if (!sendAll(fd, join(f))) { ::close(fd); return false; }
    char buf[kMaxMessage];
    for (;;) {
        const ssize_t n = ::recv(fd, buf, sizeof buf, 0);
        if (n <= 0) { ::close(fd); return false; }
        const std::vector<std::string> a = fields(buf, size_t(n));
        if (a.empty()) continue;
        if (a[0] == "N") {
            ::close(fd);
            if (a.size() > 1 && a[1].find("walls") != std::string::npos) return false;   // coming down: make new ones
            fail("the app didn't start: " + (a.size() > 1 ? a[1] : std::string()), 0);
        }
        if (s.report) {
            std::printf("%s %s\n", a[0] == "O" ? "started" : "ended", a.size() > 1 ? a[1].c_str() : "");
            std::fflush(stdout);
        }
        if (a[0] == "O" && !s.report) { ::close(fd); return true; }
        if (a[0] == "X") {
            ::close(fd);
            std::_Exit(a.size() > 1 ? std::atoi(a[1].c_str()) : 0);
        }
    }
}

// ---- Inside: a link the app opened ------------------------------------------------

int link(const char *url)
{
    const char *run = std::getenv("XDG_RUNTIME_DIR");
    if (!run || !std::getenv("ZIRAH_WINDOWS_APP")) return 2;
    const std::string u = url;
    if (!goodLink(u)) return 2;
    const int fd = connectTo(std::string(run) + "/zirah-windows-link", SOCK_STREAM);
    if (fd < 0) return 1;
    const bool ok = sendAll(fd, "url " + u + "\n");
    ::close(fd);
    return ok ? 0 : 1;
}
}

int main(int argc, char *argv[])
{
    // /usr/libexec/zirah-windows-link (a link to this program): the app's "browser"
    const char *self = std::strrchr(argv[0], '/');
    if (std::strcmp(self ? self + 1 : argv[0], "zirah-windows-link") == 0) return argc >= 2 ? link(argv[argc - 1]) : 2;
    if (argc == 3 && std::strcmp(argv[1], "--link") == 0) return link(argv[2]);
    // winebrowser hands over "%s" with the link as its one argument, sometimes after a flag
    if (argc >= 2 && std::strcmp(argv[1], "--link") == 0) return link(argv[argc - 1]);

    const Settings s = parse(argc, argv);
    ::signal(SIGPIPE, SIG_IGN);
    ::close_range(3, ~0U, 0);

    const uid_t uid = ::getuid();
    if (uid == 0) fail("not for root", 0);
    const std::string run = "/run/user/" + std::to_string(uid);
    struct stat st{};
    if (::lstat(run.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != uid) fail(run + " isn't the person's runtime folder", 0);

    // ---- One set of walls per app: its door decides --------------------------------
    const std::string doors = run + "/zirah-windows";
    mkdirOwn(doors);
    const std::string doorPath = doors + '/' + s.id + ".door";
    const int lock = ::open((doors + '/' + s.id + ".lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0 || ::flock(lock, LOCK_EX) != 0) fail("can't lock the app's door");
    if (handOver(doorPath, s)) return 0;
    const int door = listenAt(doorPath, SOCK_SEQPACKET);

    // ---- The app's runtime folder and what it shows --------------------------------
    const std::string apps = run + "/zirah-apps";
    mkdirOwn(apps);
    const std::string own = apps + "/windows-" + s.id;
    mkdirOwn(own);
    mkdirOwn(own + "/.home");
    if (s.screen) {
        const char *display = std::getenv("WAYLAND_DISPLAY");
        const std::string name = display && *display ? display : "wayland-0";
        if (!plainName(name)) fail("WAYLAND_DISPLAY isn't a plain name", 0);
        const std::string from = run + '/' + name;
        // The places for Wayland and the sound server are made here; the keeper
        // binds them, in its own namespace only
        if (::lstat(from.c_str(), &st) == 0 && S_ISSOCK(st.st_mode) && st.st_uid == uid) placeholder(own + '/' + name, false);
    }
    if (::lstat((run + "/pulse").c_str(), &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == uid) placeholder(own + "/pulse", true);

    porter(s, doorPath, door, lock, own);
}
