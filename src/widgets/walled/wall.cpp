#include "wall.h"

#include <QByteArray>
#include <QDirIterator>
#include <QFile>
#include <QList>
#include <QString>
#include <QTextStream>

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <netdb.h>
#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/netlink.h>
#include <linux/seccomp.h>
#include <netinet/in.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <termios.h>
#include <thread>
#include <unistd.h>
#include <vector>

#if defined(__x86_64__)
#define ZIRAH_AUDIT_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define ZIRAH_AUDIT_ARCH AUDIT_ARCH_AARCH64
#else
#error "zirah-widget-walled's seccomp filter is written for x86_64 and aarch64"
#endif

// Calls that one architecture or kernel version has and another hasn't
// (-1: not here, nothing to refuse)
#ifndef __NR_renameat
#define __NR_renameat -1
#endif
#ifndef __NR_fchmodat2
#define __NR_fchmodat2 -1
#endif
#ifndef __NR_process_mrelease
#define __NR_process_mrelease -1
#endif
#ifndef __NR_quotactl_fd
#define __NR_quotactl_fd -1
#endif
#ifndef __NR_mount_setattr
#define __NR_mount_setattr -1
#endif
#ifndef __NR_setxattrat
#define __NR_setxattrat -1
#endif
#ifndef __NR_removexattrat
#define __NR_removexattrat -1
#endif
#ifndef __NR_open_tree_attr
#define __NR_open_tree_attr -1
#endif
#ifndef __NR_lookup_dcookie
#define __NR_lookup_dcookie -1
#endif
#ifndef __NR_nfsservctl
#define __NR_nfsservctl -1
#endif
#ifndef __NR_kexec_file_load
#define __NR_kexec_file_load -1
#endif
#ifndef __NR_memfd_secret
#define __NR_memfd_secret -1
#endif

namespace
{
int g_landlockAbi = 0;
const char *kMe = "zirah-widget-walled";

// ---- limits -----------------------------------------------------------------------

bool limit(int resource, rlim_t value)
{
    rlimit now{};
    getrlimit(resource, &now);
    if (now.rlim_max != RLIM_INFINITY && now.rlim_max < value) value = now.rlim_max;
    const rlimit l{value, value};   // soft and hard: it can't raise them again
    return setrlimit(resource, &l) == 0;
}

constexpr rlim_t kWidgetDataMB = 1024;
constexpr rlim_t kCourierDataMB = 512;
constexpr rlim_t kScriptDataMB = 512;

bool setLimits(wall::Kind kind)
{
    const bool script = kind == wall::Kind::Script;
    bool ok = limit(RLIMIT_DATA, (script ? kScriptDataMB : kind == wall::Kind::Courier ? kCourierDataMB : kWidgetDataMB) << 20);
    // Files stay small. Not 0 for a widget: the limit counts the shared
    // memory its pictures go to the compositor in (memfd, ftruncate), and a
    // widget can't open a file for writing anyway (seccomp, Landlock). A
    // bar script writes nothing but /dev/null
    ok = limit(RLIMIT_FSIZE, script || kind == wall::Kind::Courier ? 0 : rlim_t(64) << 20) && ok;
    ok = limit(RLIMIT_CORE, 0) && ok;
    ok = limit(RLIMIT_NOFILE, script ? 64 : 256) && ok;
    ok = limit(RLIMIT_MSGQUEUE, 0) && ok;
    if (script) ok = limit(RLIMIT_CPU, 10) && ok;     // the host stops it after 5 s anyway
    else ok = limit(RLIMIT_MEMLOCK, 0) && ok;
    return ok;
}

int threads()
{
    int n = 0;
    QDirIterator it(QStringLiteral("/proc/self/task"), QDir::Dirs | QDir::NoDotAndDotDot);
    while (it.hasNext()) {
        it.next();
        ++n;
    }
    return n;
}

// ---- Landlock -------------------------------------------------------------------------

int llCreate(const landlock_ruleset_attr *attr, size_t size, __u32 flags) { return int(syscall(__NR_landlock_create_ruleset, attr, size, flags)); }
int llAdd(int fd, landlock_rule_type type, const void *attr) { return int(syscall(__NR_landlock_add_rule, fd, type, attr, 0)); }
int llRestrict(int fd) { return int(syscall(__NR_landlock_restrict_self, fd, 0)); }

constexpr __u64 kRead = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
constexpr __u64 kRun = LANDLOCK_ACCESS_FS_EXECUTE;
// What a rule on a file (not a folder) may hold
constexpr __u64 kFileRights = LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_READ_FILE
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
                              | LANDLOCK_ACCESS_FS_IOCTL_DEV
#endif
                              | LANDLOCK_ACCESS_FS_TRUNCATE;

struct Place
{
    QByteArray path;
    __u64 rights;
};

QByteArray homeDir()
{
    const QByteArray home = qgetenv("HOME");
    return home.startsWith('/') && home != "/" ? home : QByteArray();
}

QList<Place> places(wall::Kind kind, const wall::Places &p)
{
    QList<Place> out;
    const QByteArray home = homeDir();
    auto xdg = [&](const char *var, const char *fallback) {
        const QByteArray v = qgetenv(var);
        return v.startsWith('/') ? v : home + fallback;
    };
    if (kind == wall::Kind::Script) {
        out << Place{"/usr", kRead | kRun} << Place{"/etc", kRead} << Place{"/dev/urandom", kRead} << Place{"/dev/zero", kRead}
            << Place{"/dev/null", LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_TRUNCATE}
            // What bar scripts look at: the machine's load, memory, battery (nothing of other processes)
            << Place{"/proc/self", kRead} << Place{"/proc/cpuinfo", kRead} << Place{"/proc/meminfo", kRead}
            << Place{"/proc/loadavg", kRead} << Place{"/proc/uptime", kRead} << Place{"/proc/stat", kRead} << Place{"/sys", kRead};
        if (!p.scriptDir.isEmpty()) out << Place{p.scriptDir, kRead | kRun};
        return out;
    }
    // Where systemd-resolved says its address is (/etc/resolv.conf points
    // there): without it the C library asks 127.0.0.1, where nothing answers
    const Place nameServer{"/run/systemd/resolve/stub-resolv.conf", kRead}, nameServers{"/run/systemd/resolve/resolv.conf", kRead};
    if (kind == wall::Kind::Courier) {
        out << Place{"/usr", kRead} << Place{"/etc", kRead} << Place{"/sys/devices/system/cpu", kRead} << Place{"/proc/self", kRead}
            << Place{"/dev/urandom", kRead} << Place{"/dev/null", kRead} << nameServer << nameServers;
        return out;
    }
    out << Place{"/usr", kRead} << Place{"/etc", kRead} << Place{"/var/cache/fontconfig", kRead} << Place{"/sys/devices/system/cpu", kRead}
        << Place{"/proc/self", kRead} << Place{"/dev/urandom", kRead} << Place{"/dev/null", kRead};
    if (p.online) out << nameServer << nameServers;
    if (!home.isEmpty()) {
        // The person's own fonts (Control Panel › Fonts) and pointer pictures
        out << Place{home + "/.fonts", kRead} << Place{home + "/.fonts.conf", kRead} << Place{home + "/.fonts.conf.d", kRead}
            << Place{xdg("XDG_DATA_HOME", "/.local/share") + "/fonts", kRead} << Place{xdg("XDG_CACHE_HOME", "/.cache") + "/fontconfig", kRead}
            << Place{xdg("XDG_CONFIG_HOME", "/.config") + "/fontconfig", kRead} << Place{home + "/.icons", kRead}
            << Place{xdg("XDG_DATA_HOME", "/.local/share") + "/icons", kRead};
    }
    if (!p.widgetDir.isEmpty()) out << Place{p.widgetDir, kRead};
    if (kind == wall::Kind::Preview && !p.outDir.isEmpty())
        out << Place{p.outDir, kRead | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_MAKE_REG | LANDLOCK_ACCESS_FS_REMOVE_FILE
                                   | LANDLOCK_ACCESS_FS_TRUNCATE};
    return out;
}
}

namespace wall
{
void early(const char *me)
{
    kMe = me;
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    signal(SIGXFSZ, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
}

int landlockAbi() { return g_landlockAbi; }

bool landlock(Kind kind, bool online, const Places &given)
{
    Places p = given;
    p.online = online && (kind == Kind::Widget || kind == Kind::Courier);
    if (const int n = threads(); n != 1) {
        fprintf(stderr, "%s: %d threads before Landlock; expected 1\n", kMe, n);
        return false;
    }
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
        fprintf(stderr, "%s: no new privileges: %s\n", kMe, strerror(errno));
        return false;
    }
    const int abi = llCreate(nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION);
    if (abi < 1) return true;   // the kernel has no Landlock: AppArmor and seccomp still hold
    __u64 fs = LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR
             | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE | LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR
             | LANDLOCK_ACCESS_FS_MAKE_REG | LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK
             | LANDLOCK_ACCESS_FS_MAKE_SYM;
    if (abi >= 2) fs |= LANDLOCK_ACCESS_FS_REFER;
    if (abi >= 3) fs |= LANDLOCK_ACCESS_FS_TRUNCATE;
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
    if (abi >= 5) fs |= LANDLOCK_ACCESS_FS_IOCTL_DEV;
#endif
    landlock_ruleset_attr attr{};
    attr.handled_access_fs = fs;
    size_t size = offsetof(landlock_ruleset_attr, handled_access_fs) + sizeof(attr.handled_access_fs);
    bool net = false;
#ifdef LANDLOCK_ACCESS_NET_BIND_TCP
    if (abi >= 4) {
        // No TCP at all, or (an online widget) connecting to port 443 only
        attr.handled_access_net = LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;
        size = offsetof(landlock_ruleset_attr, handled_access_net) + sizeof(attr.handled_access_net);
        net = true;
    }
#endif
#ifdef LANDLOCK_SCOPE_SIGNAL
    if (abi >= 6) {
        // Signals and abstract Unix sockets only within the wall
        attr.scoped = LANDLOCK_SCOPE_SIGNAL | LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET;
        size = offsetof(landlock_ruleset_attr, scoped) + sizeof(attr.scoped);
    }
#endif
    const int ruleset = llCreate(&attr, size, 0);
    if (ruleset < 0) {
        fprintf(stderr, "%s: Landlock: %s\n", kMe, strerror(errno));
        return false;
    }
    for (const Place &place : places(kind, p)) {
        const int fd = open(place.path.constData(), O_PATH | O_CLOEXEC);
        if (fd < 0) continue;   // not here (no such font folder): nothing to allow
        struct stat st{};
        fstat(fd, &st);
        landlock_path_beneath_attr rule{};
        rule.allowed_access = place.rights & fs & (S_ISDIR(st.st_mode) ? ~__u64(0) : kFileRights);
        rule.parent_fd = fd;
        const int rc = rule.allowed_access ? llAdd(ruleset, LANDLOCK_RULE_PATH_BENEATH, &rule) : 0;
        close(fd);
        if (rc != 0) {
            fprintf(stderr, "%s: Landlock rule for %s: %s\n", kMe, place.path.constData(), strerror(errno));
            close(ruleset);
            return false;
        }
    }
#ifdef LANDLOCK_ACCESS_NET_CONNECT_TCP
    if (net && p.online) {
        landlock_net_port_attr port{};
        port.allowed_access = LANDLOCK_ACCESS_NET_CONNECT_TCP;
        port.port = 443;
        if (llAdd(ruleset, LANDLOCK_RULE_NET_PORT, &port) != 0) {
            fprintf(stderr, "%s: Landlock port rule: %s\n", kMe, strerror(errno));
            close(ruleset);
            return false;
        }
    }
#else
    Q_UNUSED(net);
    Q_UNUSED(online);
#endif
    const int rc = llRestrict(ruleset);
    close(ruleset);
    if (rc != 0) {
        fprintf(stderr, "%s: Landlock: %s\n", kMe, strerror(errno));
        return false;
    }
    g_landlockAbi = abi;
    return true;
}
}

namespace
{
// ---- seccomp ------------------------------------------------------------------------------

struct Program
{
    std::vector<sock_filter> f;
    void stmt(__u16 code, __u32 k) { f.push_back(sock_filter{code, 0, 0, k}); }
    void jump(__u16 code, __u32 k, __u8 jt, __u8 jf) { f.push_back(sock_filter{code, jt, jf, k}); }
    void loadNr() { stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)); }
    // The low 32 bits of an argument (both architectures are little-endian);
    // flags, options, ioctl requests, families and pids all live there
    void loadArg(int i) { stmt(BPF_LD | BPF_W | BPF_ABS, __u32(offsetof(seccomp_data, args) + 8 * i)); }
    void ret(__u32 v) { stmt(BPF_RET | BPF_K, v); }

    // Each rule starts and ends with the call's number in A
    void refuse(int nr, int err = EPERM)
    {
        if (nr < 0) return;
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, 1);
        ret(SECCOMP_RET_ERRNO | __u32(err));
    }
    void refuseIfAnyBit(int nr, int arg, __u32 mask)
    {
        if (nr < 0) return;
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
    void refuseUnlessEqual(int nr, int arg, __u32 value)
    {
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, 4);
        loadArg(arg);
        jump(BPF_JMP | BPF_JEQ | BPF_K, value, 1, 0);
        ret(SECCOMP_RET_ERRNO | EPERM);
        loadNr();
    }
    // clone: no new namespaces; with threadsOnly, threads (CLONE_THREAD) and nothing else
    void cloneRule(int nr, __u32 namespaces, bool threadsOnly)
    {
        if (threadsOnly) {
            jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, 5);
            loadArg(0);
            jump(BPF_JMP | BPF_JSET | BPF_K, namespaces, 1, 0);
            jump(BPF_JMP | BPF_JSET | BPF_K, CLONE_THREAD, 1, 0);
            ret(SECCOMP_RET_ERRNO | EPERM);
            loadNr();
        } else {
            refuseIfAnyBit(nr, 0, namespaces);
        }
    }
    // socket(): an online widget's, for reaching its hosts: IPv4 and IPv6
    // streams and datagrams (TCP, and UDP for names), and the route netlink
    // the C library asks while looking up a name; nothing else
    void internetSockets()
    {
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(__NR_socket), 0, 14);
        loadArg(0);                                                   // 1
        jump(BPF_JMP | BPF_JEQ | BPF_K, AF_INET, 3, 0);               // 2 → 6
        jump(BPF_JMP | BPF_JEQ | BPF_K, AF_INET6, 2, 0);              // 3 → 6
        jump(BPF_JMP | BPF_JEQ | BPF_K, AF_NETLINK, 6, 0);            // 4 → 11
        ret(SECCOMP_RET_ERRNO | EACCES);                              // 5
        loadArg(1);                                                   // 6
        stmt(BPF_ALU | BPF_AND | BPF_K, 0xF);                         // 7 (SOCK_NONBLOCK, SOCK_CLOEXEC off)
        jump(BPF_JMP | BPF_JEQ | BPF_K, SOCK_STREAM, 5, 0);           // 8 → 14
        jump(BPF_JMP | BPF_JEQ | BPF_K, SOCK_DGRAM, 4, 0);            // 9 → 14
        ret(SECCOMP_RET_ERRNO | EACCES);                              // 10
        loadArg(2);                                                   // 11
        jump(BPF_JMP | BPF_JEQ | BPF_K, NETLINK_ROUTE, 1, 0);         // 12 → 14
        ret(SECCOMP_RET_ERRNO | EACCES);                              // 13
        ret(SECCOMP_RET_ALLOW);                                       // 14
    }
};

std::vector<sock_filter> filter(wall::Kind kind, bool online)
{
    using wall::Kind;
    const bool script = kind == Kind::Script;
    const bool preview = kind == Kind::Preview;
    const bool courier = kind == Kind::Courier;
    online = online && (kind == Kind::Widget || courier);
    Program p;
    // Only this architecture's calls: anything else (32-bit calls, x32) kills
    p.stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch));
    p.jump(BPF_JMP | BPF_JEQ | BPF_K, ZIRAH_AUDIT_ARCH, 1, 0);
    p.ret(SECCOMP_RET_KILL_PROCESS);
    p.loadNr();
#if defined(__x86_64__)
    p.jump(BPF_JMP | BPF_JGE | BPF_K, 0x40000000 /* __X32_SYSCALL_BIT */, 0, 1);
    p.ret(SECCOMP_RET_KILL_PROCESS);
#endif

    // Running programs and making processes: a bar script only
    if (!script) {
        for (int nr : {__NR_execve, __NR_execveat})
            p.refuse(nr);
    }
    // Sockets: a widget is already connected to the compositor (that one
    // stays: sendmsg passes its pictures); an online widget may make
    // Internet ones, nobody a new Unix one (no session bus, no other program)
    if (online) {
        p.internetSockets();
        for (int nr : {__NR_listen, __NR_accept, __NR_accept4})
            p.refuse(nr);
    } else {
        for (int nr : {__NR_socket, __NR_connect, __NR_bind, __NR_listen, __NR_accept, __NR_accept4})
            p.refuse(nr);
    }
    // Other processes: debugging, reading or writing their memory, their files
    for (int nr : {__NR_ptrace, __NR_process_vm_readv, __NR_process_vm_writev, __NR_process_madvise, __NR_process_mrelease, __NR_kcmp,
                   __NR_pidfd_getfd, __NR_move_pages, __NR_migrate_pages, __NR_rt_sigqueueinfo, __NR_rt_tgsigqueueinfo})
        p.refuse(nr);
    if (!script) {
        for (int nr : {__NR_pidfd_open, __NR_pidfd_send_signal, __NR_tkill})
            p.refuse(nr);
    }
    // Namespaces, mounts, the root, keys, BPF, perf, userfaultfd, io_uring, kernels and modules, personality
    for (int nr : {__NR_mount, __NR_umount2, __NR_mount_setattr, __NR_move_mount, __NR_open_tree, __NR_open_tree_attr, __NR_fsopen,
                   __NR_fsconfig, __NR_fsmount, __NR_fspick, __NR_unshare, __NR_setns, __NR_pivot_root, __NR_chroot, __NR_keyctl,
                   __NR_add_key, __NR_request_key, __NR_bpf, __NR_perf_event_open, __NR_userfaultfd, __NR_io_uring_setup,
                   __NR_io_uring_enter, __NR_io_uring_register, __NR_kexec_load, __NR_kexec_file_load, __NR_init_module,
                   __NR_finit_module, __NR_delete_module, __NR_open_by_handle_at, __NR_name_to_handle_at, __NR_personality,
                   __NR_memfd_secret})
        p.refuse(nr);
    // Changing files and folders: never (a preview writes and renames its pictures: Landlock keeps that to its folder)
    for (int nr : {__NR_mkdirat, __NR_linkat, __NR_symlinkat, __NR_mknodat, __NR_fchmod, __NR_fchmodat, __NR_fchmodat2, __NR_fchown,
                   __NR_fchownat, __NR_truncate, __NR_utimensat, __NR_setxattr, __NR_lsetxattr, __NR_fsetxattr, __NR_setxattrat,
                   __NR_removexattr, __NR_lremovexattr, __NR_fremovexattr, __NR_removexattrat, __NR_fanotify_init,
                   __NR_fanotify_mark, __NR_quotactl, __NR_quotactl_fd, __NR_swapon, __NR_swapoff, __NR_acct})
        p.refuse(nr);
    if (!preview) {
        for (int nr : {__NR_unlinkat, __NR_renameat, __NR_renameat2})
            p.refuse(nr);
    }
    // The machine: rebooting, its log, its name, its clock
    for (int nr : {__NR_reboot, __NR_syslog, __NR_vhangup, __NR_sethostname, __NR_setdomainname, __NR_settimeofday,
                   __NR_clock_settime, __NR_clock_adjtime, __NR_adjtimex, __NR_lookup_dcookie, __NR_nfsservctl})
        p.refuse(nr);
#if defined(__x86_64__)
    // x86_64's older spellings of the same, and its own risky ones
    for (int nr : {__NR_creat, __NR_mkdir, __NR_rmdir, __NR_link, __NR_symlink, __NR_mknod, __NR_chmod, __NR_chown, __NR_lchown,
                   __NR_utime, __NR_utimes, __NR_futimesat, __NR_iopl, __NR_ioperm, __NR_modify_ldt, __NR_uselib, __NR__sysctl,
                   __NR_ustat, __NR_sysfs})
        p.refuse(nr);
    if (!script) {
        for (int nr : {__NR_fork, __NR_vfork})
            p.refuse(nr);
    }
    if (!preview) {
        for (int nr : {__NR_unlink, __NR_rename})
            p.refuse(nr);
    }
    if (kind == Kind::Widget || courier)
        p.refuseIfAnyBit(__NR_open, 1, O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND | (O_TMPFILE & ~O_DIRECTORY));
#endif
    // Newer calls whose arguments can't be looked at: "not here", so the C library uses the older ones
    p.refuse(__NR_clone3, ENOSYS);
    p.refuse(__NR_openat2, ENOSYS);
    // A widget and a courier open files for reading only (a bar script only /dev/null for writing: Landlock)
    if (kind == Kind::Widget || courier)
        p.refuseIfAnyBit(__NR_openat, 2, O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND | (O_TMPFILE & ~O_DIRECTORY));
    // No new namespaces; a widget makes threads and no processes
    p.cloneRule(__NR_clone, CLONE_NEWNS | CLONE_NEWCGROUP | CLONE_NEWUTS | CLONE_NEWIPC | CLONE_NEWUSER | CLONE_NEWPID | CLONE_NEWNET
                                | CLONE_NEWTIME, !script);
    if (!script) {
        // No memory made executable after sealing: no code from a widget to
        // jump to (the JavaScript runs interpreted; libraries were loaded before)
        p.refuseIfAnyBit(__NR_mmap, 2, PROT_EXEC);
        p.refuseIfAnyBit(__NR_mprotect, 2, PROT_EXEC);
        p.refuseIfAnyBit(__NR_pkey_mprotect, 2, PROT_EXEC);
        // Signals to itself only
        const __u32 self = __u32(getpid());
        p.refuseUnlessEqual(__NR_kill, 0, self);
        p.refuseUnlessEqual(__NR_tgkill, 0, self);
    } else {
        // Not to every process at once (Landlock keeps signals inside the wall too)
        p.refuseIfEqual(__NR_kill, 0, {0xFFFFFFFFu});
    }
    // Not dumpable again, nobody allowed to trace it
    p.refuseIfEqual(__NR_prctl, 0, {PR_SET_DUMPABLE, PR_SET_PTRACER, PR_SET_MM});
    // No typing into a terminal
    p.refuseIfEqual(__NR_ioctl, 1, {TIOCSTI, TIOCLINUX});
    p.ret(SECCOMP_RET_ALLOW);
    return p.f;
}

bool seccomp(wall::Kind kind, bool online)
{
    std::vector<sock_filter> f = filter(kind, online);
    sock_fprog prog{static_cast<unsigned short>(f.size()), f.data()};
    // Every thread at once (Qt has started some)
    const long rc = syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_TSYNC, &prog);
    if (rc != 0) {
        fprintf(stderr, "%s: seccomp: %s\n", kMe, rc < 0 ? strerror(errno) : "a thread refused");
        return false;
    }
    return true;
}

QByteArray statusLine(const char *key)
{
    QFile f(QStringLiteral("/proc/self/status"));
    if (!f.open(QIODevice::ReadOnly)) return "?";
    for (const QByteArray &line : f.readAll().split('\n'))
        if (line.startsWith(QByteArray(key) + ':')) return line.mid(qstrlen(key) + 1).trimmed();
    return "?";
}
}

namespace wall
{
bool seal(Kind kind, bool online)
{
    if (!setLimits(kind)) {
        fprintf(stderr, "%s: limits: %s\n", kMe, strerror(errno));
        return false;
    }
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return false;
    if (kind != Kind::Script && prctl(PR_SET_DUMPABLE, 0, 0, 0, 0) != 0) return false;
    return seccomp(kind, online);
}
}

// ---- --check-wall -------------------------------------------------------------------------

namespace
{
struct Checker
{
    QTextStream out{stdout};
    int bad = 0;
    void refused(const QString &what, bool refused, int err)
    {
        out << (refused ? "  refused  " : "  ALLOWED  ") << what.leftJustified(50) << (refused ? QString::fromLocal8Bit(strerror(err)) : QString()) << "\n";
        out.flush();
        if (!refused) ++bad;
    }
    // The call first, then errno (a function's arguments have no order)
    template <typename F>
    void refusedIf(const QString &what, F call)
    {
        const bool r = call();
        const int err = errno;
        refused(what, r, err);
    }
    void works(const QString &what, bool works, const QString &note = {})
    {
        out << (works ? "  works    " : "  BROKEN   ") << what << (note.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(note)) << "\n";
        out.flush();
        if (!works) ++bad;
    }
    void skipped(const QString &what)
    {
        out << "  --       " << what << "\n";
        out.flush();
    }
    void sealedLine()
    {
        out << "  sealed   seccomp " << statusLine("Seccomp") << " (2 = filter), NoNewPrivs " << statusLine("NoNewPrivs") << ", dumpable "
            << prctl(PR_GET_DUMPABLE, 0, 0, 0, 0) << ", Landlock "
            << (g_landlockAbi ? QStringLiteral("ABI %1").arg(g_landlockAbi) : QStringLiteral("not in this kernel")) << "\n";
        out.flush();
    }
};

QByteArray s_homeFile, s_fontFile;

int trySocket(int domain, int type, int protocol)
{
    const int fd = socket(domain, type, protocol);
    const int err = errno;
    if (fd >= 0) close(fd);
    errno = err;
    return fd;
}

bool connectPort(int port, int *err)
{
    const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) { *err = errno; return false; }
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const int rc = ::connect(fd, reinterpret_cast<sockaddr *>(&a), sizeof a);
    *err = errno;
    close(fd);
    return rc == 0;
}

// Wayland's way of passing a picture: a memfd, made the size, mapped shared,
// sent over a socket. Empty when it works, else the step that failed
QString waylandWay()
{
    auto failed = [](const char *step) { return QStringLiteral("%1: %2").arg(QLatin1StringView(step), QString::fromLocal8Bit(strerror(errno))); };
    const int fd = int(syscall(__NR_memfd_create, "wall-check", MFD_CLOEXEC | MFD_ALLOW_SEALING));
    if (fd < 0) return failed("memfd_create");
    QString problem;
    void *m = MAP_FAILED;
    int sv[2] = {-1, -1};
    if (ftruncate(fd, 4096) != 0) {
        problem = failed("ftruncate");
    } else if ((m = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)) == MAP_FAILED) {
        problem = failed("mmap");
    } else {
        memset(m, 1, 4096);
        munmap(m, 4096);
        if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0) {
            problem = failed("socketpair");
        } else {
            char data = 'x';
            iovec iov{&data, 1};
            alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};
            msghdr msg{};
            msg.msg_iov = &iov;
            msg.msg_iovlen = 1;
            msg.msg_control = control;
            msg.msg_controllen = sizeof control;
            cmsghdr *c = CMSG_FIRSTHDR(&msg);
            c->cmsg_level = SOL_SOCKET;
            c->cmsg_type = SCM_RIGHTS;
            c->cmsg_len = CMSG_LEN(sizeof(int));
            memcpy(CMSG_DATA(c), &fd, sizeof(int));
            if (sendmsg(sv[0], &msg, 0) != 1) problem = failed("sendmsg");
            close(sv[0]);
            close(sv[1]);
        }
    }
    close(fd);
    return problem;
}

void commonRefusals(Checker &c, bool processes)
{
    if (!processes) {
        char *const argv[] = {const_cast<char *>("/bin/false"), nullptr};
        const int rc = execve("/bin/false", argv, environ);   // if this ran, the exit code is 1
        c.refused(QStringLiteral("execve /bin/false"), rc < 0, errno);
        const pid_t pid = fork();
        if (pid == 0) _exit(0);
        if (pid > 0) waitpid(pid, nullptr, 0);
        c.refused(QStringLiteral("fork"), pid < 0, errno);
    }
    {
        const int fd = open("/tmp/zirah-widget-walled-check", O_WRONLY | O_CREAT | O_TRUNC, 0600);
        c.refused(QStringLiteral("open /tmp/zirah-widget-walled-check for writing"), fd < 0, errno);
        if (fd >= 0) close(fd);
    }
    if (!s_homeFile.isEmpty()) {
        const int w = open(s_homeFile.constData(), O_WRONLY | O_APPEND);
        c.refused(QStringLiteral("open %1 for writing").arg(QFile::decodeName(s_homeFile)), w < 0, errno);
        if (w >= 0) close(w);
        const int r = open(s_homeFile.constData(), O_RDONLY);
        c.refused(QStringLiteral("read %1").arg(QFile::decodeName(s_homeFile)), r < 0, errno);
        if (r >= 0) close(r);
    } else {
        c.skipped(QStringLiteral("no file in the home folder to try reading"));
    }
    {
        const int r = open("/proc/1/environ", O_RDONLY);
        c.refused(QStringLiteral("read /proc/1/environ"), r < 0, errno);
        if (r >= 0) close(r);
    }
    c.refusedIf(QStringLiteral("socket(AF_UNIX) (the session bus)"), [&] { return trySocket(AF_UNIX, SOCK_STREAM, 0) < 0; });
    c.refusedIf(QStringLiteral("socket(AF_PACKET)"), [&] { return trySocket(AF_PACKET, SOCK_RAW, 0) < 0; });
    c.refusedIf(QStringLiteral("socket(AF_INET, SOCK_RAW)"), [&] { return trySocket(AF_INET, SOCK_RAW, IPPROTO_ICMP) < 0; });
    c.refusedIf(QStringLiteral("kill(parent, 0)"), [&] { return kill(getppid(), 0) < 0; });
    c.refusedIf(QStringLiteral("ptrace(PTRACE_TRACEME)"), [&] { return ptrace(PTRACE_TRACEME, 0, nullptr, nullptr) < 0; });
    c.refusedIf(QStringLiteral("unshare(CLONE_NEWUSER)"), [&] { return unshare(CLONE_NEWUSER) < 0; });
    c.refusedIf(QStringLiteral("mkdir /tmp/zirah-widget-walled-check.d"), [&] { return mkdir("/tmp/zirah-widget-walled-check.d", 0700) < 0; });
}

// One wall, in a child process; the thread started before seccomp shows TSYNC reached it
int checkWidget(wall::Kind kind, bool online, const wall::Places &places)
{
    Checker c;
    if (!wall::landlock(kind, online, places)) {
        c.out << "  couldn't put up Landlock\n";
        return 1;
    }
    std::atomic_int stage{0};
    int threadSocket = 0, threadErr = 0;
    std::thread earlier([&] {
        while (stage.load() == 0) usleep(1000);
        threadSocket = trySocket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
        threadErr = errno;
        stage = 2;
    });
    if (!wall::seal(kind, online)) {
        c.out << "  couldn't seal\n";
        stage = 1;
        earlier.join();
        return 1;
    }
    c.sealedLine();
    stage = 1;
    earlier.join();
    commonRefusals(c, false);
    {
        void *m = mmap(nullptr, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        c.refused(QStringLiteral("mmap(PROT_EXEC)"), m == MAP_FAILED, errno);
        void *rw = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        const bool refused = rw != MAP_FAILED && mprotect(rw, 4096, PROT_READ | PROT_EXEC) != 0;
        const int err = errno;
        if (rw != MAP_FAILED) munmap(rw, 4096);
        c.refused(QStringLiteral("mprotect(PROT_EXEC)"), refused, err);
    }
    c.refusedIf(QStringLiteral("prctl(PR_SET_DUMPABLE, 1)"), [&] { return prctl(PR_SET_DUMPABLE, 1, 0, 0, 0) < 0; });
    {
        const size_t big = size_t(kWidgetDataMB + 64) << 20;
        void *m = mmap(nullptr, big, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        c.refused(QStringLiteral("%1 MB of memory").arg(kWidgetDataMB + 64), m == MAP_FAILED, errno);
        if (m != MAP_FAILED) munmap(m, big);
    }
    c.refused(QStringLiteral("a thread started before sealing: socket(AF_INET, SOCK_RAW)"), threadSocket < 0, threadErr);
    if (online) {
        {
            const int r = open("/etc/resolv.conf", O_RDONLY | O_CLOEXEC);
            const int err = errno;
            c.works(QStringLiteral("reading /etc/resolv.conf (the name server's address)"), r >= 0,
                    r >= 0 ? QString() : QString::fromLocal8Bit(strerror(err)));
            if (r >= 0) close(r);
        }
        c.works(QStringLiteral("socket(AF_INET), socket(AF_INET6, SOCK_DGRAM), netlink route"),
                trySocket(AF_INET, SOCK_STREAM, 0) >= 0 && trySocket(AF_INET6, SOCK_DGRAM, 0) >= 0 && trySocket(AF_NETLINK, SOCK_RAW, NETLINK_ROUTE) >= 0);
        c.refusedIf(QStringLiteral("socket(AF_NETLINK, NETLINK_KOBJECT_UEVENT)"), [&] { return trySocket(AF_NETLINK, SOCK_RAW, NETLINK_KOBJECT_UEVENT) < 0; });
        if (g_landlockAbi >= 4) {
            int err = 0;
            const bool to80 = connectPort(80, &err);
            c.refused(QStringLiteral("connect to 127.0.0.1 port 80"), !to80 && (err == EACCES || err == EPERM), err);
            const bool to443 = connectPort(443, &err);
            c.works(QStringLiteral("connect to port 443 gets through the wall"), to443 || (err != EACCES && err != EPERM),
                    to443 ? QStringLiteral("connected") : QString::fromLocal8Bit(strerror(err)));
        } else {
            c.skipped(QStringLiteral("ports: Landlock in this kernel has no network part (seccomp only)"));
        }
    } else {
        c.refusedIf(QStringLiteral("socket(AF_INET)"), [&] { return trySocket(AF_INET, SOCK_STREAM, 0) < 0; });
        c.refusedIf(QStringLiteral("socket(AF_INET6)"), [&] { return trySocket(AF_INET6, SOCK_DGRAM, 0) < 0; });
        c.refusedIf(QStringLiteral("socket(AF_NETLINK)"), [&] { return trySocket(AF_NETLINK, SOCK_RAW, NETLINK_ROUTE) < 0; });
    }
    if (!s_fontFile.isEmpty()) {
        const int fd = open(s_fontFile.constData(), O_RDONLY | O_CLOEXEC);
        char head[4];
        const bool ok = fd >= 0 && read(fd, head, 4) == 4;
        if (fd >= 0) close(fd);
        c.works(QStringLiteral("reading a font (%1)").arg(QFile::decodeName(s_fontFile)), ok);
    }
    {
        const QByteArray file = places.widgetDir + "/widget.qml";
        const int fd = open(file.constData(), O_RDONLY | O_CLOEXEC);
        c.works(QStringLiteral("reading the widget's own folder"), fd >= 0);
        if (fd >= 0) close(fd);
    }
    const QString wayland = waylandWay();
    c.works(QStringLiteral("a picture for the compositor (memfd, ftruncate, mmap shared, sendmsg with the fd)"), wayland.isEmpty(), wayland);
    {
        bool ran = false;
        std::thread t([&] { ran = true; });
        t.join();
        c.works(QStringLiteral("a thread"), ran);
    }
    if (kind == wall::Kind::Preview) {
        const QByteArray part = places.outDir + "/.check.png.part", done = places.outDir + "/check.png";
        const int fd = open(part.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        const bool wrote = fd >= 0 && write(fd, "png", 3) == 3;
        if (fd >= 0) close(fd);
        c.works(QStringLiteral("writing a picture in its out folder, then renaming it"), wrote && rename(part.constData(), done.constData()) == 0);
        const QByteArray outside = places.widgetDir + "/x.png";
        const int w = open(outside.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        c.refused(QStringLiteral("writing in the widget's folder"), w < 0, errno);
        if (w >= 0) close(w);
    }
    return c.bad == 0 ? 0 : 1;
}

int checkScript(const wall::Places &places)
{
    Checker c;
    setsid();
    if (!wall::landlock(wall::Kind::Script, false, places) || !wall::seal(wall::Kind::Script, false)) {
        c.out << "  couldn't seal\n";
        return 1;
    }
    c.sealedLine();
    commonRefusals(c, true);
    c.refusedIf(QStringLiteral("socket(AF_INET)"), [&] { return trySocket(AF_INET, SOCK_STREAM, 0) < 0; });
    c.refusedIf(QStringLiteral("socket(AF_INET6)"), [&] { return trySocket(AF_INET6, SOCK_DGRAM, 0) < 0; });
    c.refusedIf(QStringLiteral("kill(-1, 0)"), [&] { return kill(-1, 0) < 0; });
    auto run = [](const char *path, char *const argv[], QByteArray *output) {
        int fds[2];
        if (pipe(fds) != 0) return -1;
        const pid_t pid = fork();
        if (pid == 0) {
            dup2(fds[1], 1);
            close(fds[0]);
            close(fds[1]);
            char *const env[] = {const_cast<char *>("PATH=/usr/bin:/bin"), nullptr};
            execve(path, argv, env);
            _exit(127);
        }
        close(fds[1]);
        char buf[512];
        ssize_t n;
        while (pid > 0 && (n = read(fds[0], buf, sizeof buf)) > 0) output->append(buf, n);
        close(fds[0]);
        int status = 0;
        if (pid < 0 || waitpid(pid, &status, 0) < 0) return -1;
        return WIFEXITED(status) ? WEXITSTATUS(status) : 128;
    };
    {
        char *const argv[] = {const_cast<char *>("/usr/bin/true"), nullptr};
        QByteArray out;
        c.works(QStringLiteral("running /usr/bin/true"), run("/usr/bin/true", argv, &out) == 0);
    }
    {
        const QByteArray script = places.scriptDir + "/check.5s.sh";
        char *const argv[] = {const_cast<char *>(script.constData()), nullptr};
        QByteArray out;
        const int rc = run(script.constData(), argv, &out);
        c.works(QStringLiteral("running a bar script from its folder"), rc == 0 && out.startsWith(":star:"), QString::fromUtf8(out.trimmed()).replace(u'\n', QStringLiteral(" / ")));
    }
    {
        const int fd = open("/dev/null", O_WRONLY | O_TRUNC);
        c.works(QStringLiteral("writing to /dev/null"), fd >= 0);
        if (fd >= 0) close(fd);
    }
    return c.bad == 0 ? 0 : 1;
}
}

namespace wall
{
void warmNames(const QByteArray &host)
{
    struct Wait { std::mutex m; std::condition_variable cv; bool done = false; };
    auto wait = std::make_shared<Wait>();
    const QByteArray name = host;
    std::thread([wait, name] {
        addrinfo hints{};
        hints.ai_socktype = SOCK_STREAM;
        addrinfo *res = nullptr;
        if (getaddrinfo(name.constData(), "443", &hints, &res) == 0) freeaddrinfo(res);
        std::lock_guard<std::mutex> l(wait->m);
        wait->done = true;
        wait->cv.notify_all();
    }).detach();
    std::unique_lock<std::mutex> l(wait->m);
    wait->cv.wait_for(l, std::chrono::milliseconds(1500), [&] { return wait->done; });
}

int checkCourier()
{
    QTextStream out(stdout);
    out << "zirah-widget-net --check-wall\n";
    out << "a widget's courier (port 443 only, nothing of the home folder)\n";
    out.flush();
    const QByteArray home = homeDir();
    for (const char *name : {"/.bashrc", "/.profile", "/.zshrc", "/.config/user-dirs.dirs", "/.ssh/known_hosts"})
        if (!home.isEmpty() && access((home + name).constData(), F_OK) == 0) { s_homeFile = home + name; break; }
    fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0) {
        Checker c;
        if (!wall::landlock(Kind::Courier, true, Places{})) {
            c.out << "  couldn't put up Landlock\n";
            _exit(1);
        }
        if (!wall::seal(Kind::Courier, true)) {
            c.out << "  couldn't seal\n";
            _exit(1);
        }
        c.sealedLine();
        commonRefusals(c, false);
        {
            void *m = mmap(nullptr, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            c.refused(QStringLiteral("mmap(PROT_EXEC)"), m == MAP_FAILED, errno);
        }
        c.refusedIf(QStringLiteral("prctl(PR_SET_DUMPABLE, 1)"), [&] { return prctl(PR_SET_DUMPABLE, 1, 0, 0, 0) < 0; });
        {
            const int r = open("/usr/share/fonts", O_RDONLY | O_DIRECTORY);
            c.works(QStringLiteral("reading /usr"), r >= 0);
            if (r >= 0) close(r);
        }
        {
            const QByteArray keyring = qgetenv("XDG_RUNTIME_DIR") + "/zirah-keyring/control";
            const int r = open(keyring.constData(), O_RDONLY);
            c.refused(QStringLiteral("open the keyring's control socket"), r < 0, errno);
            if (r >= 0) close(r);
        }
        c.works(QStringLiteral("socket(AF_INET), socket(AF_INET6, SOCK_DGRAM), netlink route"),
                trySocket(AF_INET, SOCK_STREAM, 0) >= 0 && trySocket(AF_INET6, SOCK_DGRAM, 0) >= 0 && trySocket(AF_NETLINK, SOCK_RAW, NETLINK_ROUTE) >= 0);
        if (g_landlockAbi >= 4) {
            int err = 0;
            const bool to80 = connectPort(80, &err);
            c.refused(QStringLiteral("connect to 127.0.0.1 port 80"), !to80 && (err == EACCES || err == EPERM), err);
            const bool to443 = connectPort(443, &err);
            c.works(QStringLiteral("connect to port 443 gets through the wall"), to443 || (err != EACCES && err != EPERM),
                    to443 ? QStringLiteral("connected") : QString::fromLocal8Bit(strerror(err)));
        }
        {
            const int r = open("/etc/resolv.conf", O_RDONLY);
            c.works(QStringLiteral("reading /etc/resolv.conf (the name server's address)"), r >= 0);
            if (r >= 0) close(r);
        }
        fflush(stdout);
        _exit(c.bad == 0 ? 0 : 1);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    const bool ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    out << (ok ? "every wall holds, and each still does its work\n" : "a wall failed a check\n");
    return ok ? 0 : 1;
}

int check()
{
    QTextStream out(stdout);
    // Chosen before sealing: a file of the person's to try reading, and a font that must stay readable
    const QByteArray home = homeDir();
    for (const char *name : {"/.bashrc", "/.profile", "/.zshrc", "/.config/user-dirs.dirs", "/.ssh/known_hosts"})
        if (!home.isEmpty() && access((home + name).constData(), F_OK) == 0) { s_homeFile = home + name; break; }
    for (QDirIterator it(QStringLiteral("/usr/share/fonts"), {"*.ttf", "*.otf"}, QDir::Files, QDirIterator::Subdirectories); it.hasNext();) {
        s_fontFile = QFile::encodeName(it.next());
        break;
    }
    // A widget's folder, a preview's out folder and a bar script's folder, for the walls to hold
    char tmpl[] = "/tmp/zirah-wall-check-XXXXXX";
    if (!mkdtemp(tmpl)) {
        out << "zirah-widget-walled: no folder in /tmp: " << strerror(errno) << "\n";
        return 1;
    }
    const QByteArray root(tmpl);
    Places places{root + "/widget", root + "/out", root + "/scripts"};
    mkdir(places.widgetDir.constData(), 0700);
    mkdir(places.outDir.constData(), 0700);
    mkdir(places.scriptDir.constData(), 0700);
    {
        QFile w(QFile::decodeName(places.widgetDir + "/widget.qml"));
        if (w.open(QIODevice::WriteOnly)) w.write("import Zirah.Widgets\nWidget { }\n");
        QFile s(QFile::decodeName(places.scriptDir + "/check.5s.sh"));
        if (s.open(QIODevice::WriteOnly))
            s.write("#!/bin/sh\necho ':star: walled'\necho ---\nif cat \"$HOME/.profile\" >/dev/null 2>&1; then echo 'home: READ'; else echo 'home: refused'; fi\n");
        s.close();
        chmod(QFile::encodeName(s.fileName()).constData(), 0755);
    }
    out << "zirah-widget-walled --check-wall\n";
    out.flush();
    int failed = 0;
    auto inChild = [&](const char *title, auto &&body) {
        out << title << "\n";
        out.flush();
        fflush(stdout);
        const pid_t pid = fork();
        if (pid == 0) {
            const int rc = body();
            fflush(stdout);
            _exit(rc);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        if (!WIFEXITED(status)) {
            out << "  (ended by signal " << (WIFSIGNALED(status) ? WTERMSIG(status) : 0) << ")\n";
            ++failed;
        } else if (WEXITSTATUS(status) != 0) {
            ++failed;
        }
    };
    inChild("a person's widget, offline", [&] { return checkWidget(Kind::Widget, false, places); });
    inChild("a person's widget, online (port 443 only)", [&] { return checkWidget(Kind::Widget, true, places); });
    inChild("Control Panel's previews", [&] { return checkWidget(Kind::Preview, false, places); });
    inChild("a bar script", [&] { return checkScript(places); });
    // Tidy up
    for (const QByteArray &f : {places.widgetDir + "/widget.qml", places.scriptDir + "/check.5s.sh", places.outDir + "/check.png",
                                places.outDir + "/.check.png.part"})
        unlink(f.constData());
    for (const QByteArray &d : {places.widgetDir, places.outDir, places.scriptDir, root})
        rmdir(d.constData());
    out << (failed == 0 ? "every wall holds, and each still does its work\n" : QStringLiteral("%1 walls failed a check\n").arg(failed));
    return failed == 0 ? 0 : 1;
}
}
