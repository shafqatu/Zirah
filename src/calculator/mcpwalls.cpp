// The walls zirah-calculator --mcp puts up around itself before it reads a
// thing (mcp.h). They hold whoever starts it: Zirah's AI service (inside
// systemd's walls too: zirah-ai-calculator@.service), a Linux box's door
// (zirah-box-doors), or an AI app of the person's own. No rights are needed.
//
//   - no new rights, ever (no_new_privs), no core files, a ceiling on memory;
//   - Landlock: read only, and only the system (/usr; of /etc the library
//     and font settings and the time zone), its own /proc, the fonts and their
//     caches, and the currency rates the window saved; nothing written
//     anywhere. Not the person's own libqalculate definitions (a box could
//     ask for their values) and nothing else of theirs. No TCP (ABI 4), no abstract sockets and no
//     signals to other programs (ABI 6);
//   - seccomp: no socket of any kind (so no network, no session or system
//     bus, no other program's socket), no programs started and no processes
//     made (threads only), no tracing, no namespaces or mounts, no kernel
//     keys, BPF, io_uring or modules, signals only to itself, nothing typed
//     into a terminal.
//
// What it was handed stays open: its standard input and output (a pipe, or
// the one connection it was started for).
#include "mcp.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QStringList>

#include <cerrno>
#include <cstddef>
#include <cstring>
#include <vector>

#include <fcntl.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/seccomp.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <termios.h>
#include <unistd.h>

#if defined(__x86_64__)
#define CALC_AUDIT_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define CALC_AUDIT_ARCH AUDIT_ARCH_AARCH64
#else
#error "zirah-calculator --mcp's seccomp filter is written for x86_64 and aarch64"
#endif

#ifndef __NR_mount_setattr
#define __NR_mount_setattr -1
#endif
#ifndef __NR_open_tree_attr
#define __NR_open_tree_attr -1
#endif
#ifndef __NR_kexec_file_load
#define __NR_kexec_file_load -1
#endif
#ifndef __NR_pidfd_send_signal
#define __NR_pidfd_send_signal -1
#endif
#ifndef __NR_process_madvise
#define __NR_process_madvise -1
#endif

namespace calcmcp {
namespace {

// ---- Landlock -----------------------------------------------------------------

long landlockAbi()
{
    const long abi = ::syscall(__NR_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION);
    return abi < 0 ? 0 : abi;
}

__u64 fsRights(long abi)
{
    __u64 all = LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR
                | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE | LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR
                | LANDLOCK_ACCESS_FS_MAKE_REG | LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK
                | LANDLOCK_ACCESS_FS_MAKE_SYM;
#ifdef LANDLOCK_ACCESS_FS_REFER
    if (abi >= 2) all |= LANDLOCK_ACCESS_FS_REFER;
#endif
#ifdef LANDLOCK_ACCESS_FS_TRUNCATE
    if (abi >= 3) all |= LANDLOCK_ACCESS_FS_TRUNCATE;
#endif
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
    if (abi >= 5) all |= LANDLOCK_ACCESS_FS_IOCTL_DEV;
#endif
    return all;
}

// One place it may read (a folder and all under it, or one file); not there: nothing to allow
void allow(int ruleset, const QByteArray &path, __u64 rights)
{
    const int fd = ::open(path.constData(), O_PATH | O_CLOEXEC);
    if (fd < 0) return;
    struct stat st{};
    if (::fstat(fd, &st) != 0) {
        ::close(fd);
        return;
    }
    // A file takes only a file's rights
    if (!S_ISDIR(st.st_mode)) rights &= LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE;
    landlock_path_beneath_attr rule{};
    rule.allowed_access = rights;
    rule.parent_fd = fd;
    ::syscall(__NR_landlock_add_rule, ruleset, LANDLOCK_RULE_PATH_BENEATH, &rule, 0);
    ::close(fd);
}

bool landlock(QString *why)
{
    const long abi = landlockAbi();
    if (abi < 1) {
        *why = QStringLiteral("this kernel has no Landlock, so the Calculator can't wall itself in");
        return false;
    }
    landlock_ruleset_attr attr{};
    attr.handled_access_fs = fsRights(abi);
    size_t size = offsetof(landlock_ruleset_attr, handled_access_fs) + sizeof attr.handled_access_fs;
#ifdef LANDLOCK_ACCESS_NET_CONNECT_TCP
    if (abi >= 4) {
        attr.handled_access_net = LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;
        size = offsetof(landlock_ruleset_attr, handled_access_net) + sizeof attr.handled_access_net;
    }
#endif
#ifdef LANDLOCK_SCOPE_SIGNAL
    if (abi >= 6) {
        attr.scoped = LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET | LANDLOCK_SCOPE_SIGNAL;
        size = offsetof(landlock_ruleset_attr, scoped) + sizeof attr.scoped;
    }
#endif
    const int ruleset = int(::syscall(__NR_landlock_create_ruleset, &attr, size, 0));
    if (ruleset < 0) {
        *why = QStringLiteral("Landlock refused the Calculator's walls (%1)").arg(QString::fromLocal8Bit(std::strerror(errno)));
        return false;
    }
    const __u64 read = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
    const QByteArray home = QFile::encodeName(QDir::homePath());
    auto xdg = [&home](const char *var, const char *fallback) {
        const QByteArray v = qgetenv(var);
        return v.startsWith('/') ? v : home + fallback;
    };
    // The system: its libraries, Qt's plugins, the fonts, libqalculate's definitions
    for (const char *p : {"/usr", "/etc/fonts", "/etc/xdg", "/var/cache/fontconfig", "/sys/devices/system/cpu"}) allow(ruleset, p, read);
    for (const char *p : {"/etc/ld.so.cache", "/etc/localtime", "/etc/timezone"}) allow(ruleset, p, LANDLOCK_ACCESS_FS_READ_FILE);
    // Its own /proc only (the C library reads its memory map; Qt its own name), never other programs'
    for (const char *p : {"/proc/self", "/proc/thread-self", "/proc/sys/vm/overcommit_memory", "/proc/meminfo", "/proc/cpuinfo", "/proc/stat"})
        allow(ruleset, p, read);
    allow(ruleset, "/dev/null", LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE);
    allow(ruleset, "/dev/urandom", LANDLOCK_ACCESS_FS_READ_FILE);
    // The person's fonts and their caches (read only: fontconfig just doesn't save)
    allow(ruleset, xdg("XDG_CACHE_HOME", "/.cache") + "/fontconfig", read);
    allow(ruleset, xdg("XDG_CONFIG_HOME", "/.config") + "/fontconfig", read);
    allow(ruleset, xdg("XDG_DATA_HOME", "/.local/share") + "/fonts", read);
    allow(ruleset, home + "/.fonts", read);
    // The currency rates the window saved (libqalculate's own folder, its files
    // at the top only: not its definitions folder, which holds the person's own)
    const QString own = QFile::decodeName(xdg("XDG_DATA_HOME", "/.local/share") + "/qalculate");
    for (const QFileInfo &fi : QDir(own).entryInfoList(QDir::Files | QDir::Hidden | QDir::NoSymLinks))
        if (fi.size() < 64 * 1024 * 1024) allow(ruleset, QFile::encodeName(fi.absoluteFilePath()), LANDLOCK_ACCESS_FS_READ_FILE);

    const long rc = ::syscall(__NR_landlock_restrict_self, ruleset, 0);
    ::close(ruleset);
    if (rc != 0) {
        *why = QStringLiteral("Landlock didn't take the Calculator's walls (%1)").arg(QString::fromLocal8Bit(std::strerror(errno)));
        return false;
    }
    return true;
}

// ---- seccomp ------------------------------------------------------------------------

struct Filter
{
    std::vector<sock_filter> f;
    void stmt(__u16 code, __u32 k) { f.push_back(sock_filter{code, 0, 0, k}); }
    void jump(__u16 code, __u32 k, __u8 jt, __u8 jf) { f.push_back(sock_filter{code, jt, jf, k}); }
    void loadNr() { stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)); }
    // The low and high 32 bits of an argument (both little-endian machines)
    void loadArgLow(int i) { stmt(BPF_LD | BPF_W | BPF_ABS, __u32(offsetof(seccomp_data, args) + 8 * i)); }
    void loadArgHigh(int i) { stmt(BPF_LD | BPF_W | BPF_ABS, __u32(offsetof(seccomp_data, args) + 8 * i + 4)); }
    void ret(__u32 v) { stmt(BPF_RET | BPF_K, v); }
    void refuse(int nr, int err = EPERM)
    {
        if (nr < 0) return;
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, 1);
        ret(SECCOMP_RET_ERRNO | __u32(err));
    }
    // nr with an argument that has none of `mask`'s bits: refused
    void refuseUnlessBit(int nr, int arg, __u32 mask)
    {
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, 4);
        loadArgLow(arg);
        jump(BPF_JMP | BPF_JSET | BPF_K, mask, 1, 0);
        ret(SECCOMP_RET_ERRNO | EPERM);
        loadNr();
    }
    // nr whose argument isn't exactly `value` (a pid: positive, so its high half is 0): refused
    void refuseUnlessEqual(int nr, int arg, __u32 value)
    {
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, 6);
        loadArgHigh(arg);
        jump(BPF_JMP | BPF_JEQ | BPF_K, 0, 0, 2);
        loadArgLow(arg);
        jump(BPF_JMP | BPF_JEQ | BPF_K, value, 1, 0);
        ret(SECCOMP_RET_ERRNO | EPERM);
        loadNr();
    }
    void refuseIfEqual(int nr, int arg, std::initializer_list<__u32> values)
    {
        const int n = int(values.size());
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, __u8(n + 3));
        loadArgLow(arg);
        int k = 0;
        for (__u32 v : values) {
            jump(BPF_JMP | BPF_JEQ | BPF_K, v, __u8(n - k - 1), k == n - 1 ? 1 : 0);
            ++k;
        }
        ret(SECCOMP_RET_ERRNO | EPERM);
        loadNr();
    }
};

std::vector<sock_filter> filter()
{
    Filter p;
    p.stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch));
    p.jump(BPF_JMP | BPF_JEQ | BPF_K, CALC_AUDIT_ARCH, 1, 0);
    p.ret(SECCOMP_RET_KILL_PROCESS);
    p.loadNr();
#if defined(__x86_64__)
    p.jump(BPF_JMP | BPF_JGE | BPF_K, 0x40000000 /* __X32_SYSCALL_BIT */, 0, 1);
    p.ret(SECCOMP_RET_KILL_PROCESS);
#endif
    // No sockets at all: no network, no buses, no other program's socket
    p.refuse(__NR_socket, EACCES);
    // No programs, no processes (threads only: clone3's flags can't be looked
    // at, so "not here" and the C library uses clone, whose flags can)
    p.refuse(__NR_execve, EACCES);
    p.refuse(__NR_execveat, EACCES);
#if defined(__x86_64__)
    p.refuse(__NR_fork);
    p.refuse(__NR_vfork);
#endif
    p.refuse(__NR_clone3, ENOSYS);
    p.refuseUnlessBit(__NR_clone, 0, CLONE_THREAD);
    // Signals only to itself (raise() and abort() use tgkill with its own number)
    const __u32 self = __u32(::getpid());
    p.refuseUnlessEqual(__NR_kill, 0, self);
    p.refuseUnlessEqual(__NR_tgkill, 0, self);
    p.refuse(__NR_tkill);
    p.refuse(__NR_rt_sigqueueinfo);
    p.refuse(__NR_rt_tgsigqueueinfo);
    p.refuse(__NR_pidfd_send_signal);
    // Namespaces, mounts and the root: the walls stay as they are
    for (int nr : {__NR_unshare, __NR_setns, __NR_mount, __NR_umount2, __NR_mount_setattr, __NR_move_mount, __NR_open_tree,
                   __NR_open_tree_attr, __NR_fsopen, __NR_fsconfig, __NR_fsmount, __NR_fspick, __NR_pivot_root, __NR_chroot})
        p.refuse(nr);
    // Other processes, the kernel's riskier parts, the machine
    for (int nr : {__NR_ptrace, __NR_process_vm_readv, __NR_process_vm_writev, __NR_process_madvise, __NR_kcmp, __NR_pidfd_getfd,
                   __NR_bpf, __NR_perf_event_open, __NR_userfaultfd, __NR_io_uring_setup, __NR_io_uring_enter, __NR_io_uring_register,
                   __NR_keyctl, __NR_add_key, __NR_request_key, __NR_kexec_load, __NR_kexec_file_load, __NR_init_module,
                   __NR_finit_module, __NR_delete_module, __NR_open_by_handle_at, __NR_name_to_handle_at, __NR_syslog, __NR_reboot,
                   __NR_acct, __NR_swapon, __NR_swapoff, __NR_quotactl, __NR_vhangup, __NR_settimeofday, __NR_clock_settime,
                   __NR_clock_adjtime, __NR_adjtimex, __NR_sethostname, __NR_setdomainname, __NR_landlock_create_ruleset})
        p.refuse(nr);
#if defined(__x86_64__)
    for (int nr : {__NR_iopl, __NR_ioperm, __NR_modify_ldt, __NR_uselib, __NR__sysctl})
        p.refuse(nr);
#endif
    // Nothing typed into a terminal it was started from
    p.refuseIfEqual(__NR_ioctl, 1, {TIOCSTI, TIOCLINUX});
    p.ret(SECCOMP_RET_ALLOW);
    return p.f;
}

bool seccomp(QString *why)
{
    std::vector<sock_filter> f = filter();
    sock_fprog prog{static_cast<unsigned short>(f.size()), f.data()};
    if (::syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER, 0, &prog) != 0) {
        *why = QStringLiteral("seccomp refused the Calculator's filter (%1)").arg(QString::fromLocal8Bit(std::strerror(errno)));
        return false;
    }
    return true;
}

void limit(int what, rlim_t most)
{
    rlimit r{};
    if (::getrlimit(what, &r) != 0) return;
    if (r.rlim_cur == RLIM_INFINITY || r.rlim_cur > most) r.rlim_cur = most;
    if (r.rlim_max == RLIM_INFINITY || r.rlim_max > most) r.rlim_max = most;
    ::setrlimit(what, &r);
}

} // namespace

bool wallIn(QString *why)
{
    // Before any thread exists: every thread made later is inside the same walls
    if (::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
        *why = QStringLiteral("no_new_privs couldn't be set");
        return false;
    }
    if (::prctl(PR_SET_DUMPABLE, 0, 0, 0, 0) != 0) {
        *why = QStringLiteral("it couldn't stop others reading its memory");
        return false;
    }
    limit(RLIMIT_CORE, 0);
    // A program that fills its memory is stopped by the kernel, not the computer slowed down
    // (the language keeps to 50 million numbers, 400 MB; threads reserve room too)
    limit(RLIMIT_AS, rlim_t(4) << 30);
    limit(RLIMIT_NOFILE, 256);
    if (!landlock(why)) return false;
    if (!seccomp(why)) return false;
    return true;
}

} // namespace calcmcp
