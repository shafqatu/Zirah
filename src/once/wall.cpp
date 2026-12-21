// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-once-wall: the walls of one once-locker ("Open it just this once",
// CONTRACT.md), for Windows programs, documents and links. Linux apps run in
// a fresh Podman container instead.
//
//   zirah-once-wall --home DIR [--show PATH]… [--sound] [--linger] --say-fd N --go-fd N -- PROGRAM ARGS…
//
// Started only by its keeper (zirah-once run). What the program finds:
//
//   - a home folder with nothing in it but what the keeper put there (DIR),
//     at the same path as the person's own, which isn't there at all;
//   - no other users' folders, drives, logs or unusual folders at the top of
//     the disk; its own /tmp, /var/tmp, /run and /dev (graphics, no cameras,
//     no microphones, no USB);
//   - the Wayland socket, and with --sound Zirah's sound door for boxes
//     (playing only); no session bus, no system bus, no keyring, no systemd;
//   - its own processes only, and no cgroup folder: it can't leave the
//     once-locker's service, by which the desktop and the firewall know it;
//   - a network of its own with nothing in it. zirah-once-net and, for "Let
//     it go online", pasta join it from outside.
//
// The program can't undo any of it: the walls belong to a user namespace it
// holds no rights in. It may make namespaces of its own inside (zirah-seal,
// the Windows apps' walls and Firefox each put their own walls up within
// these), which can only take more away.
//
// It says "pid N" on --say-fd when the walls stand and waits for a byte on
// --go-fd, so the network helper is there before the program looks around.
// It ends when the program has (and 5 s later ends what that left running, or
// with --linger waits for it).
#include <cctype>
#include <cerrno>
#include <climits>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <poll.h>
#include <pwd.h>
#include <sched.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#if defined(__x86_64__)
#define ONCE_AUDIT_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define ONCE_AUDIT_ARCH AUDIT_ARCH_AARCH64
#else
#error "zirah-once-wall's seccomp filter is written for x86_64 and aarch64"
#endif

namespace
{
constexpr int kFailed = 70;

[[noreturn]] void fail(const std::string &what, int err = errno)
{
    std::fprintf(stderr, "zirah-once-wall: %s%s%s\n", what.c_str(), err ? ": " : "", err ? std::strerror(err) : "");
    std::_Exit(kFailed);
}

// An absolute path without "..", "//" or line breaks
bool cleanPath(const std::string &p)
{
    if (p.size() < 2 || p.size() > 4000 || p[0] != '/' || p.back() == '/') return false;
    if (p.find("//") != std::string::npos || p.find('\n') != std::string::npos) return false;
    return (p + '/').find("/../") == std::string::npos && (p + '/').find("/./") == std::string::npos;
}

bool plainName(const std::string &s)
{
    if (s.empty() || s.size() > 64 || s[0] == '.') return false;
    for (const char c : s)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_' && c != '.') return false;
    return true;
}

std::string parentOf(const std::string &path)
{
    const size_t at = path.rfind('/');
    return at == 0 || at == std::string::npos ? "/" : path.substr(0, at);
}

void writeFile(const std::string &path, const std::string &text, bool make = false)
{
    const int fd = ::open(path.c_str(), O_WRONLY | O_CLOEXEC | (make ? O_CREAT | O_TRUNC : 0), 0644);
    if (fd < 0 || ::write(fd, text.data(), text.size()) != ssize_t(text.size())) fail("can't write " + path);
    ::close(fd);
}

void makeDirs(const std::string &path, mode_t mode = 0755)
{
    for (size_t at = 1; (at = path.find('/', at)) != std::string::npos; ++at) ::mkdir(path.substr(0, at).c_str(), 0755);
    if (::mkdir(path.c_str(), mode) != 0 && errno != EEXIST) fail("can't make " + path);
}

void makeFile(const std::string &path)
{
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
    if (fd >= 0) ::close(fd);
}

void tmpfs(const std::string &at, const char *options, unsigned long flags = MS_NOSUID | MS_NODEV)
{
    if (::mount("zirah-once", at.c_str(), "tmpfs", flags, options) != 0) fail("can't make " + at);
}

// An empty, read-only folder over one that shows something of the person's
void cover(const std::string &path)
{
    struct stat st{};
    if (::lstat(path.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) return;
    tmpfs(path, "size=4k,nr_inodes=1,mode=0555", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC);
}

void readOnly(const std::string &path)
{
    struct mount_attr attr{};
    attr.attr_set = MOUNT_ATTR_RDONLY;
    if (::syscall(__NR_mount_setattr, AT_FDCWD, path.c_str(), AT_RECURSIVE, &attr, sizeof attr) != 0) fail("can't make " + path + " read only");
}

// A place as it is before the walls go up, to be put inside them afterwards
int pickUp(const std::string &path, bool whole = false)
{
    const int fd = int(::syscall(__NR_open_tree, AT_FDCWD, path.c_str(), OPEN_TREE_CLONE | OPEN_TREE_CLOEXEC | (whole ? AT_RECURSIVE : 0)));
    return fd;
}
void putDown(int fd, const std::string &at)
{
    if (::syscall(__NR_move_mount, fd, "", AT_FDCWD, at.c_str(), MOVE_MOUNT_F_EMPTY_PATH) != 0) fail("can't show " + at);
    ::close(fd);
}

// ---- seccomp: what nothing opened this way needs ----------------------------------------
//
// Namespaces and mounts stay allowed (the inner walls need them, and they act
// only inside this locker's own namespace); the kernel's riskier parts don't.
void seccomp()
{
    std::vector<sock_filter> f;
    auto stmt = [&f](__u16 code, __u32 k) { f.push_back(sock_filter{code, 0, 0, k}); };
    auto jump = [&f](__u16 code, __u32 k, __u8 jt, __u8 jf) { f.push_back(sock_filter{code, jt, jf, k}); };
    stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch));
#if defined(__x86_64__)
    // 32-bit system calls: 32-bit Windows programs run in 64-bit processes, and
    // only Wine's own two come (src/windows/wall.cpp says what they're for)
    jump(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_I386, 0, 5);
    stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr));
    jump(BPF_JMP | BPF_JEQ | BPF_K, 243 /* i386 set_thread_area */, 1, 0);
    jump(BPF_JMP | BPF_JEQ | BPF_K, 123 /* i386 modify_ldt */, 0, 1);
    stmt(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
    stmt(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS);
#endif
    jump(BPF_JMP | BPF_JEQ | BPF_K, ONCE_AUDIT_ARCH, 1, 0);
    stmt(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS);
    stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr));
    for (const int nr : {__NR_bpf, __NR_perf_event_open, __NR_userfaultfd, __NR_io_uring_setup, __NR_io_uring_enter, __NR_io_uring_register,
                         __NR_keyctl, __NR_add_key, __NR_request_key, __NR_kexec_load, __NR_init_module, __NR_finit_module,
                         __NR_delete_module, __NR_open_by_handle_at, __NR_syslog, __NR_reboot, __NR_acct, __NR_swapon, __NR_swapoff,
                         __NR_quotactl, __NR_settimeofday, __NR_clock_settime, __NR_clock_adjtime, __NR_adjtimex}) {
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, 1);
        stmt(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM);
    }
    // No typing into a terminal
    jump(BPF_JMP | BPF_JEQ | BPF_K, __NR_ioctl, 0, 4);
    stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, args) + 8);
    jump(BPF_JMP | BPF_JEQ | BPF_K, TIOCSTI, 1, 0);
    jump(BPF_JMP | BPF_JEQ | BPF_K, TIOCLINUX, 0, 1);
    stmt(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM);
    stmt(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
    sock_fprog prog{static_cast<unsigned short>(f.size()), f.data()};
    // Without no_new_privs (it holds CAP_SYS_ADMIN in its own namespace): the sealed
    // apps inside change AppArmor profiles as they start, which that would stop
    if (::syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER, 0, &prog) != 0) fail("seccomp refused the filter");
}

// ---- Inside ------------------------------------------------------------------------------

struct Settings
{
    std::string home;                 // what the program's home folder is
    std::vector<std::string> show;    // places shown read only, at their own paths
    bool sound = false;
    bool linger = false;              // what the program started may stay open after it (Files, in an archive)
    int sayFd = -1, goFd = -1;
    std::vector<std::string> program;
};

[[noreturn]] void inside(const Settings &s, const std::string &home, uid_t uid)
{
    ::prctl(PR_SET_PDEATHSIG, SIGKILL);
    const std::string run = "/run/user/" + std::to_string(uid);
    if (::mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) != 0) fail("can't make the mounts private");

    // ---- What goes in, picked up before anything is covered
    const int homeTree = pickUp(s.home);
    if (homeTree < 0) fail("can't reach its home folder");
    std::vector<std::pair<int, std::string>> shown;
    for (const std::string &p : s.show) {
        struct stat st{};
        if (::stat(p.c_str(), &st) != 0) continue;
        const int fd = pickUp(p);
        if (fd < 0) fail("can't show " + p);
        shown.emplace_back(fd, p);
    }
    const char *display = std::getenv("WAYLAND_DISPLAY");
    const std::string screen = display && *display ? display : "wayland-0";
    if (!plainName(screen)) fail("WAYLAND_DISPLAY isn't a plain name", 0);
    const int wayland = pickUp(run + '/' + screen);
    if (wayland < 0) fail("can't reach the desktop's socket");
    const int sound = s.sound ? pickUp(run + "/pulse/zirah-box") : -1;
    std::vector<std::pair<int, std::string>> devices;
    for (const char *d : {"null", "zero", "full", "random", "urandom", "tty", "dri", "udmabuf"})
        if (const int fd = pickUp(std::string("/dev/") + d, true); fd >= 0) devices.emplace_back(fd, d);
    if (DIR *dev = ::opendir("/dev")) {
        while (const dirent *e = ::readdir(dev))
            if (std::strncmp(e->d_name, "nvidia", 6) == 0)   // NVIDIA's own graphics devices
                if (const int fd = pickUp(std::string("/dev/") + e->d_name, true); fd >= 0) devices.emplace_back(fd, e->d_name);
        ::closedir(dev);
    }

    // ---- The disk: the system stays (it's the same for everyone); what's
    // anyone's goes. Folders Zirah doesn't know at the top may hold anything.
    if (DIR *top = ::opendir("/")) {
        std::vector<std::string> names;
        while (const dirent *e = ::readdir(top)) names.emplace_back(e->d_name);
        ::closedir(top);
        static const char *const system[] = {".", "..", "usr", "bin", "sbin", "lib", "lib32", "lib64", "libx32", "etc", "opt", "var",
                                             "proc", "sys", "dev", "run", "tmp"};
        for (const std::string &n : names) {
            bool known = false;
            for (const char *k : system) known = known || n == k;
            if (!known && n != "home") cover('/' + n);
        }
    }
    for (const char *p : {"/var/log", "/var/mail", "/var/spool", "/var/backups", "/var/crash", "/var/lib/systemd", "/var/lib/zirah"}) cover(p);
    tmpfs("/tmp", "mode=1777,size=2g");
    tmpfs("/var/tmp", "mode=1777,size=2g");

    // Its home, where the person's own was (all of /home went with it)
    const std::string homes = parentOf(home);
    if (homes == "/") fail("the home folder is at the top of the disk", 0);
    tmpfs(homes, "mode=0755,size=64k");
    makeDirs(home, 0700);
    putDown(homeTree, home);
    for (const auto &[fd, path] : shown) {
        struct stat st{};
        ::fstat(fd, &st);
        makeDirs(S_ISDIR(st.st_mode) ? path : parentOf(path), 0700);
        if (!S_ISDIR(st.st_mode)) makeFile(path);
        putDown(fd, path);
        readOnly(path);
    }

    // /run: its own runtime folder, and which name lookup to ask (zirah-once-net,
    // on the address systemd-resolved has outside)
    struct stat resolv{};
    const bool resolvLink = ::lstat("/etc/resolv.conf", &resolv) == 0 && S_ISLNK(resolv.st_mode);
    tmpfs("/run", "mode=0755,size=16m");
    makeDirs("/run/systemd/resolve");
    const std::string lookup = "# Just this once: this locker's own (zirah-once-net)\nnameserver 127.0.0.53\noptions edns0 trust-ad\n";
    writeFile("/run/systemd/resolve/stub-resolv.conf", lookup, true);
    writeFile("/run/systemd/resolve/resolv.conf", lookup, true);
    if (!resolvLink && ::access("/etc/resolv.conf", F_OK) == 0) putDown(pickUp("/run/systemd/resolve/stub-resolv.conf"), "/etc/resolv.conf");
    makeDirs(run, 0700);
    tmpfs(run, "mode=0700,size=64m");   // its own file system: zirah-seal's apps know their walls by it
    makeFile(run + '/' + screen);
    putDown(wayland, run + '/' + screen);
    if (sound >= 0) {
        makeDirs(run + "/pulse", 0700);
        makeFile(run + "/pulse/native");
        putDown(sound, run + "/pulse/native");
        ::setenv("PULSE_SERVER", ("unix:" + run + "/pulse/native").c_str(), 1);
    }

    // /dev: the plain ones and graphics
    tmpfs("/dev", "mode=0755,size=64k", MS_NOSUID);
    for (const auto &[fd, name] : devices) {
        struct stat st{};
        ::fstat(fd, &st);
        const std::string at = "/dev/" + name;
        if (S_ISDIR(st.st_mode)) makeDirs(at);
        else makeFile(at);
        putDown(fd, at);
    }
    for (const auto &[to, at] : {std::pair{"/proc/self/fd", "/dev/fd"}, {"/proc/self/fd/0", "/dev/stdin"}, {"/proc/self/fd/1", "/dev/stdout"},
                                 {"/proc/self/fd/2", "/dev/stderr"}, {"pts/ptmx", "/dev/ptmx"}})
        if (::symlink(to, at) != 0) fail("can't make its /dev");
    makeDirs("/dev/shm");
    tmpfs("/dev/shm", "mode=1777,size=50%");
    makeDirs("/dev/pts");
    if (::mount("devpts", "/dev/pts", "devpts", MS_NOSUID | MS_NOEXEC, "newinstance,ptmxmode=0666,mode=620") != 0) fail("can't make /dev/pts");

    // Its own processes only; and no way to another cgroup
    if (::mount("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, nullptr) != 0) fail("can't make /proc");
    cover("/sys/fs/cgroup");
    if (::sethostname("zirah", 6) != 0) fail("can't name the locker");

    seccomp();

    // ---- The walls stand: wait for the network helper, then start the program
    char go = 0;
    if (::read(s.goFd, &go, 1) != 1) ::_exit(0);   // the keeper went, or changed its mind
    ::close(s.goFd);

    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGCHLD);
    sigaddset(&mask, SIGTERM);
    ::sigprocmask(SIG_BLOCK, &mask, nullptr);
    const int signals = ::signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK);
    const pid_t app = ::fork();
    if (app < 0) fail("can't start the program");
    if (app == 0) {
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
        ::signal(SIGPIPE, SIG_DFL);
        ::setsid();
        if (::chdir(home.c_str()) != 0) ::_exit(kFailed);
        std::vector<char *> argv;
        for (const std::string &a : s.program) argv.push_back(const_cast<char *>(a.c_str()));
        argv.push_back(nullptr);
        ::execv(argv[0], argv.data());
        std::fprintf(stderr, "zirah-once-wall: can't start %s: %s\n", argv[0], std::strerror(errno));
        ::_exit(127);
    }
    int result = 0, left = -1;   // left: seconds for what the program left running
    for (;;) {
        for (;;) {
            int status = 0;
            const pid_t p = ::waitpid(-1, &status, WNOHANG);
            if (p < 0 && errno == ECHILD) ::_exit(result);
            if (p <= 0) break;
            if (p == app) {
                result = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
                if (!s.linger) left = 5;
            }
        }
        pollfd w{signals, POLLIN, 0};
        const int got = ::poll(&w, 1, left < 0 ? -1 : 1000);
        if (got > 0) {
            signalfd_siginfo si{};
            while (::read(signals, &si, sizeof si) == sizeof si)
                if (si.ssi_signo == SIGTERM) {
                    ::kill(-1, SIGTERM);   // closed from outside: everything in here
                    left = 4;
                }
        } else if (got == 0 && left >= 0 && --left <= 0) {
            ::_exit(result);   // the end of process 1 ends the rest
        }
    }
}

[[noreturn]] void usage()
{
    std::fprintf(stderr, "usage: zirah-once-wall --home DIR [--show PATH]… [--sound] [--linger] --say-fd N --go-fd N -- PROGRAM ARGS…\n(started by zirah-once)\n");
    std::_Exit(2);
}
}

int main(int argc, char *argv[])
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
        if (a == "--home") s.home = value();
        else if (a == "--show") s.show.push_back(value());
        else if (a == "--sound") s.sound = true;
        else if (a == "--linger") s.linger = true;
        else if (a == "--say-fd") s.sayFd = std::atoi(value().c_str());
        else if (a == "--go-fd") s.goFd = std::atoi(value().c_str());
        else usage();
    }
    for (; i < argc; ++i) s.program.push_back(argv[i]);
    if (s.program.empty() || s.sayFd < 3 || s.goFd < 3) usage();
    if (!cleanPath(s.home)) fail("its home folder's path isn't plain", 0);
    for (const std::string &p : s.show)
        if (!cleanPath(p)) fail("a path to show isn't plain: " + p, 0);
    if (s.program[0].rfind("/usr/", 0) != 0) fail("only the system's own programs start here", 0);

    const uid_t uid = ::getuid();
    const gid_t gid = ::getgid();
    if (uid == 0) fail("not for root", 0);
    const passwd *pw = ::getpwuid(uid);
    char real[PATH_MAX];
    if (!pw || !pw->pw_dir || !::realpath(pw->pw_dir, real) || !cleanPath(real)) fail("the home folder isn't known", 0);
    // $HOME keeps the name people know; the walls work on the real folder
    const std::string home = real;
    ::setenv("HOME", pw->pw_dir, 1);

    // Nothing else left open goes in
    for (int fd = 3; fd < 1024; ++fd)
        if (fd != s.sayFd && fd != s.goFd) ::close(fd);
    ::fcntl(s.sayFd, F_SETFD, FD_CLOEXEC);
    ::fcntl(s.goFd, F_SETFD, FD_CLOEXEC);
    for (const char *e : {"DBUS_SESSION_BUS_ADDRESS", "DBUS_SYSTEM_BUS_ADDRESS", "SSH_AUTH_SOCK", "GNUPGHOME", "DISPLAY", "NOTIFY_SOCKET",
                          "LISTEN_FDS", "LISTEN_PID", "JOURNAL_STREAM", "INVOCATION_ID", "WAYFIRE_SOCKET", "PULSE_SERVER"})
        ::unsetenv(e);

    if (::unshare(CLONE_NEWUSER | CLONE_NEWNS | CLONE_NEWIPC | CLONE_NEWUTS | CLONE_NEWNET | CLONE_NEWPID) != 0) fail("can't make the locker's namespaces");
    writeFile("/proc/self/setgroups", "deny");
    writeFile("/proc/self/uid_map", std::to_string(uid) + ' ' + std::to_string(uid) + " 1");
    writeFile("/proc/self/gid_map", std::to_string(gid) + ' ' + std::to_string(gid) + " 1");

    sigset_t mask;
    sigemptyset(&mask);
    for (const int sig : {SIGTERM, SIGINT, SIGHUP, SIGCHLD}) sigaddset(&mask, sig);
    ::sigprocmask(SIG_BLOCK, &mask, nullptr);
    const pid_t child = ::fork();   // process 1 of the locker's own processes
    if (child < 0) fail("can't start the locker");
    if (child == 0) {
        ::close(s.sayFd);
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
        inside(s, home, uid);
    }
    ::close(s.goFd);
    const std::string line = "pid " + std::to_string(child) + "\n";
    if (::write(s.sayFd, line.data(), line.size()) < 0) ::kill(child, SIGKILL);
    ::prctl(PR_SET_PDEATHSIG, SIGTERM);
    for (;;) {
        int sig = 0;
        ::sigwait(&mask, &sig);
        if (sig != SIGCHLD) {
            ::kill(child, SIGTERM);
            continue;
        }
        int status = 0;
        if (::waitpid(child, &status, WNOHANG) == child) std::_Exit(WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status));
    }
}
