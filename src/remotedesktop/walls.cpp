#include "walls.h"

#include <QDirIterator>
#include <QFile>
#include <QList>
#include <QTextStream>

#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstdio>   // (RENAME_NOREPLACE)
#include <cstring>
#include <fcntl.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/landlock.h>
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
#include <termios.h>
#include <thread>
#include <unistd.h>

#if defined(__x86_64__)
#define ZRD_AUDIT_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define ZRD_AUDIT_ARCH AUDIT_ARCH_AARCH64
#else
#error "zirah-remote-desktop's seccomp filter is written for x86_64 and aarch64"
#endif

// Calls that one architecture or kernel has and another hasn't (-1: nothing to refuse)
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

namespace
{
int g_landlockAbi = 0;
const char *g_name = "zirah-remote-desktop";   // (whose walls: its messages say)
bool g_keeper = false;                          // sealed as the file keeper (its own file size limit)

bool limit(int resource, rlim_t value)
{
    rlimit now{};
    getrlimit(resource, &now);
    if (now.rlim_max != RLIM_INFINITY && now.rlim_max < value) value = now.rlim_max;
    const rlimit l{value, value};   // soft and hard: it can't raise them again
    return setrlimit(resource, &l) == 0;
}

constexpr rlim_t kOpenFiles = 128;
constexpr qint64 kDataMB = 2048;    // a 4K screen in H.264 with its frames, and the graphics chip's driver
constexpr qint64 kFileMB = 256;     // the screen's own picture buffers (memfd), nothing else grows

constexpr qint64 kKeptFileMB = 16 << 10;   // the file keeper: the biggest file (src/remote/line/src/carry.rs MOST_FILE)

bool setLimits(zrd::walls::For who)
{
    bool ok = limit(RLIMIT_DATA, rlim_t(kDataMB) << 20);
    ok = limit(RLIMIT_FSIZE, rlim_t(who == zrd::walls::For::Files ? kKeptFileMB : kFileMB) << 20) && ok;
    ok = limit(RLIMIT_CORE, 0) && ok;
    ok = limit(RLIMIT_NOFILE, kOpenFiles) && ok;
    ok = limit(RLIMIT_MSGQUEUE, 0) && ok;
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

// ---- Landlock -----------------------------------------------------------------------------

int llCreate(const landlock_ruleset_attr *attr, size_t size, __u32 flags) { return int(syscall(__NR_landlock_create_ruleset, attr, size, flags)); }
int llAdd(int fd, landlock_rule_type type, const void *attr) { return int(syscall(__NR_landlock_add_rule, fd, type, attr, 0)); }
int llRestrict(int fd) { return int(syscall(__NR_landlock_restrict_self, fd, 0)); }

// The sound helper's (zirah-remote-sound): its libraries, PipeWire's own
// configuration, and the person's for their PipeWire if they have one
QList<QByteArray> soundPlaces()
{
    const QByteArray home = qgetenv("HOME"), config = qgetenv("XDG_CONFIG_HOME");
    QList<QByteArray> places{"/usr", "/etc/ld.so.cache", "/etc/pipewire", "/etc/localtime", "/proc/self", "/proc/cpuinfo"};
    if (config.startsWith('/')) places << config + "/pipewire";
    else if (home.startsWith('/') && home != "/") places << home + "/.config/pipewire";
    return places;
}

// NVIDIA's device files that are here (the control file, mode setting, CUDA's
// memory files, the cards), each looked for by its name: nothing in /dev is
// listed (its wall lets it read no folder there)
QList<QByteArray> nvidiaFiles()
{
    QList<QByteArray> names{"nvidiactl", "nvidia-modeset", "nvidia-uvm", "nvidia-uvm-tools"};
    for (int n = 0; n < 16; ++n) names << "nvidia" + QByteArray::number(n);
    QList<QByteArray> here;
    for (const QByteArray &name : names) {
        struct stat st{};
        if (stat(("/dev/" + name).constData(), &st) == 0 && S_ISCHR(st.st_mode)) here << "/dev/" + name;
    }
    return here;
}

QList<QByteArray> readablePlaces()
{
    const QByteArray home = qgetenv("HOME");
    auto xdg = [&](const char *var, const char *fallback) {
        const QByteArray v = qgetenv(var);
        return v.startsWith('/') ? v : home + fallback;
    };
    // Its libraries, fonts, keyboard layouts (/usr/share/X11/xkb), the graphics chip's
    // drivers and what they ask of /sys
    QList<QByteArray> places{"/usr", "/etc/ld.so.cache", "/etc/fonts", "/etc/drirc", "/etc/drirc.d", "/etc/ssl", "/etc/localtime",
                             "/var/cache/fontconfig", "/sys/devices", "/sys/dev/char", "/sys/class/drm", "/sys/bus/pci",
                             "/proc/self", "/proc/cpuinfo", "/dev/urandom"};
    if (home.startsWith('/') && home != "/") {
        places << home + "/.fonts" << xdg("XDG_DATA_HOME", "/.local/share") + "/fonts" << xdg("XDG_CACHE_HOME", "/.cache") + "/fontconfig"
               << xdg("XDG_CONFIG_HOME", "/.config") + "/fontconfig";
    }
    // NVIDIA's card (the NVIDIA add-on): what its driver and CUDA say about
    // themselves and the kernel's memory (encoder.cpp, NVENC)
    if (access("/dev/nvidiactl", F_OK) == 0) {
        // (AppArmor keeps /sys/module to NVIDIA's own modules)
        places << "/proc/driver/nvidia" << "/proc/modules" << "/proc/devices" << "/proc/sys/vm/mmap_min_addr"
               << "/proc/sys/vm/max_map_count" << "/etc/nvidia" << "/sys/module";
    }
    return places;
}
}

namespace zrd::walls
{
void early()
{
    signal(SIGPIPE, SIG_IGN);
    signal(SIGXFSZ, SIG_IGN);
}

void hide()
{
    // No other program of this account can read its memory or attach to it from here on
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
}

int landlockAbi() { return g_landlockAbi; }

void name(const char *program) { g_name = program; }

bool landlock(For who, int folder)
{
    // Landlock covers the thread that asks and those it starts after: there must be no other yet
    if (const int n = threads(); n != 1) {
        fprintf(stderr, "%s: %d threads before Landlock; expected 1\n", g_name, n);
        return false;
    }
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return false;
    const int abi = llCreate(nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION);
    // The kernel has no Landlock: seccomp and AppArmor still hold. Not for the
    // file keeper: Landlock is what keeps it to its folder
    if (abi < 1) return who != For::Files;
    if (who == For::Files && folder < 0) return false;
    __u64 fs = LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR
             | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE | LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR
             | LANDLOCK_ACCESS_FS_MAKE_REG | LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK
             | LANDLOCK_ACCESS_FS_MAKE_SYM;
    if (abi >= 2) fs |= LANDLOCK_ACCESS_FS_REFER;
    if (abi >= 3) fs |= LANDLOCK_ACCESS_FS_TRUNCATE;
    __u64 ioctlDev = 0;
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
    if (abi >= 5) ioctlDev = LANDLOCK_ACCESS_FS_IOCTL_DEV;
    fs |= ioctlDev;
#endif
    landlock_ruleset_attr attr{};
    attr.handled_access_fs = fs;
    size_t size = offsetof(landlock_ruleset_attr, handled_access_fs) + sizeof(attr.handled_access_fs);
#ifdef LANDLOCK_ACCESS_NET_BIND_TCP
    if (abi >= 4) {
        attr.handled_access_net = LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;   // and no rule allows either
        size = offsetof(landlock_ruleset_attr, handled_access_net) + sizeof(attr.handled_access_net);
    }
#endif
#ifdef LANDLOCK_SCOPE_SIGNAL
    if (abi >= 6) {
        attr.scoped = LANDLOCK_SCOPE_SIGNAL | LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET;
        size = offsetof(landlock_ruleset_attr, scoped) + sizeof(attr.scoped);
    }
#endif
    const int ruleset = llCreate(&attr, size, 0);
    if (ruleset < 0) {
        fprintf(stderr, "%s: Landlock: %s\n", g_name, strerror(errno));
        return false;
    }
    auto allow = [&](const QByteArray &place, __u64 dirAccess, __u64 fileAccess) {
        const int fd = open(place.constData(), O_PATH | O_CLOEXEC);
        if (fd < 0) return true;   // not here (no such font folder): nothing to allow
        struct stat st{};
        fstat(fd, &st);
        landlock_path_beneath_attr rule{};
        rule.allowed_access = S_ISDIR(st.st_mode) ? dirAccess : fileAccess;
        rule.parent_fd = fd;
        const int rc = llAdd(ruleset, LANDLOCK_RULE_PATH_BENEATH, &rule);
        close(fd);
        if (rc != 0) fprintf(stderr, "%s: Landlock rule for %s: %s\n", g_name, place.constData(), strerror(errno));
        return rc == 0;
    };
    const __u64 read = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
    bool ok = true;
    const QList<QByteArray> places = who == For::Sound ? soundPlaces() : who == For::Files ? QList<QByteArray>{"/usr", "/proc/self"} : readablePlaces();
    for (const QByteArray &place : places) ok = allow(place, read, LANDLOCK_ACCESS_FS_READ_FILE) && ok;
    // The file keeper's folder: files made in it, written, renamed there (a
    // rename takes the old name away: REMOVE_FILE; seccomp lets it take
    // nothing away otherwise); nothing read, no folders, no links
    if (who == For::Files) {
        landlock_path_beneath_attr rule{};
        rule.allowed_access = LANDLOCK_ACCESS_FS_MAKE_REG | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_REMOVE_FILE
                            | (abi >= 3 ? __u64(LANDLOCK_ACCESS_FS_TRUNCATE) : 0);
        rule.parent_fd = folder;
        if (llAdd(ruleset, LANDLOCK_RULE_PATH_BENEATH, &rule) != 0) {
            fprintf(stderr, "%s: Landlock rule for its folder: %s\n", g_name, strerror(errno));
            ok = false;
        }
    }
    // The graphics chip, for H.264 made there (VA-API): its render nodes, read, written, asked
    if (who == For::Screen)
        ok = allow("/dev/dri", read | LANDLOCK_ACCESS_FS_WRITE_FILE | ioctlDev, LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE | ioctlDev) && ok;
    // NVIDIA's card, for H.264 made there (NVENC, through CUDA): its device
    // files, as the chip's (the control file, the cards, mode setting, CUDA's
    // memory files; the NVIDIA add-on makes them all at start-up)
    if (who == For::Screen)
        for (const QByteArray &file : nvidiaFiles()) ok = allow(file, 0, LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE | ioctlDev) && ok;
    if (!ok) {
        close(ruleset);
        return false;
    }
    const int rc = llRestrict(ruleset);
    close(ruleset);
    if (rc != 0) {
        fprintf(stderr, "%s: Landlock: %s\n", g_name, strerror(errno));
        return false;
    }
    g_landlockAbi = abi;
    return true;
}

// ---- seccomp ------------------------------------------------------------------------------

namespace
{
struct Program
{
    std::vector<sock_filter> f;
    void stmt(__u16 code, __u32 k) { f.push_back(sock_filter{code, 0, 0, k}); }
    void jump(__u16 code, __u32 k, __u8 jt, __u8 jf) { f.push_back(sock_filter{code, jt, jf, k}); }
    void loadNr() { stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)); }
    // The low 32 bits of an argument (both architectures are little-endian)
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
    // Refused unless the argument's bits under `mask` are one of `values`
    void refuseUnlessMaskedIn(int nr, int arg, __u32 mask, std::initializer_list<__u32> values)
    {
        const int n = int(values.size());
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, __u8(n + 4));
        loadArg(arg);
        stmt(BPF_ALU | BPF_AND | BPF_K, mask);
        int k = 0;
        for (__u32 v : values) {
            jump(BPF_JMP | BPF_JEQ | BPF_K, v, __u8(n - k), 0);
            ++k;
        }
        ret(SECCOMP_RET_ERRNO | EPERM);
        loadNr();
    }
    void threadsOnly(int nr, __u32 namespaces)
    {
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, 5);
        loadArg(0);
        jump(BPF_JMP | BPF_JSET | BPF_K, namespaces, 1, 0);
        jump(BPF_JMP | BPF_JSET | BPF_K, CLONE_THREAD, 1, 0);
        ret(SECCOMP_RET_ERRNO | EPERM);
        loadNr();
    }
};

std::vector<sock_filter> filter(zrd::walls::For who)
{
    const bool keeper = who == zrd::walls::For::Files;
    Program p;
    p.stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch));
    p.jump(BPF_JMP | BPF_JEQ | BPF_K, ZRD_AUDIT_ARCH, 1, 0);
    p.ret(SECCOMP_RET_KILL_PROCESS);
    p.loadNr();
#if defined(__x86_64__)
    p.jump(BPF_JMP | BPF_JGE | BPF_K, 0x40000000 /* __X32_SYSCALL_BIT */, 0, 1);
    p.ret(SECCOMP_RET_KILL_PROCESS);
#endif
    // Running programs, new sockets and connections (its two sockets, the screen's
    // and the other computer's, are open already; sendmsg is the screen's)
    for (int nr : {__NR_execve, __NR_execveat, __NR_socket, __NR_socketpair, __NR_connect, __NR_bind, __NR_listen, __NR_accept, __NR_accept4})
        p.refuse(nr);
    // Other processes: debugging, reading or writing their memory, their files, signals
    for (int nr : {__NR_ptrace, __NR_process_vm_readv, __NR_process_vm_writev, __NR_process_madvise, __NR_process_mrelease, __NR_kcmp,
                   __NR_pidfd_open, __NR_pidfd_getfd, __NR_pidfd_send_signal, __NR_tkill, __NR_rt_sigqueueinfo, __NR_rt_tgsigqueueinfo,
                   __NR_move_pages, __NR_migrate_pages})
        p.refuse(nr);
    // Namespaces, mounts, the root, keys, BPF, perf, userfaultfd, io_uring, kernels and modules, personality
    for (int nr : {__NR_mount, __NR_umount2, __NR_mount_setattr, __NR_move_mount, __NR_open_tree, __NR_open_tree_attr, __NR_fsopen,
                   __NR_fsconfig, __NR_fsmount, __NR_fspick, __NR_unshare, __NR_setns, __NR_pivot_root, __NR_chroot, __NR_keyctl,
                   __NR_add_key, __NR_request_key, __NR_bpf, __NR_perf_event_open, __NR_userfaultfd, __NR_io_uring_setup,
                   __NR_io_uring_enter, __NR_io_uring_register, __NR_kexec_load, __NR_kexec_file_load, __NR_init_module,
                   __NR_finit_module, __NR_delete_module, __NR_open_by_handle_at, __NR_name_to_handle_at, __NR_personality})
        p.refuse(nr);
    // Changing files and folders (it never writes any; the file keeper makes,
    // writes and renames files in its folder, never over another, Landlock
    // keeps it there, and marks where they came from on the file it has open;
    // it takes nothing away: the shell does)
    for (int nr : {__NR_mkdirat, __NR_linkat, __NR_symlinkat, __NR_mknodat, __NR_fchmod, __NR_fchmodat, __NR_fchmodat2, __NR_fchown,
                   __NR_fchownat, __NR_truncate, __NR_utimensat, __NR_setxattr, __NR_lsetxattr, __NR_setxattrat, __NR_removexattr,
                   __NR_lremovexattr, __NR_fremovexattr, __NR_removexattrat, __NR_fanotify_init, __NR_fanotify_mark, __NR_quotactl,
                   __NR_quotactl_fd, __NR_swapon, __NR_swapoff, __NR_acct})
        p.refuse(nr);
    if (!keeper) {
        for (int nr : {__NR_unlinkat, __NR_renameat, __NR_renameat2, __NR_fsetxattr}) p.refuse(nr);
    } else {
        for (int nr : {__NR_unlinkat, __NR_renameat}) p.refuse(nr);
        p.refuseUnlessEqual(__NR_renameat2, 4, RENAME_NOREPLACE);   // (never over a file, never two swapped)
    }
    // The machine: rebooting, its log, its name, its clock
    for (int nr : {__NR_reboot, __NR_syslog, __NR_vhangup, __NR_sethostname, __NR_setdomainname, __NR_settimeofday,
                   __NR_clock_settime, __NR_clock_adjtime, __NR_adjtimex, __NR_lookup_dcookie, __NR_nfsservctl})
        p.refuse(nr);
#if defined(__x86_64__)
    for (int nr : {__NR_fork, __NR_vfork, __NR_creat, __NR_unlink, __NR_rename, __NR_mkdir, __NR_rmdir, __NR_link, __NR_symlink,
                   __NR_mknod, __NR_chmod, __NR_chown, __NR_lchown, __NR_utime, __NR_utimes, __NR_futimesat, __NR_iopl, __NR_ioperm,
                   __NR_modify_ldt, __NR_uselib, __NR__sysctl, __NR_ustat, __NR_sysfs})
        p.refuse(nr);
    if (!keeper) p.refuseIfAnyBit(__NR_open, 1, O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND | (O_TMPFILE & ~O_DIRECTORY));
    else p.refuse(__NR_open);   // (the keeper opens only in its folder: openat)
#endif
    // Newer calls whose arguments can't be looked at: "not here", so the C library uses the older ones
    p.refuse(__NR_clone3, ENOSYS);
    p.refuse(__NR_openat2, ENOSYS);
    // Files opened for reading only (the graphics chip's were opened before);
    // the file keeper's are new ones (O_EXCL), never one that's there
    if (!keeper) {
        p.refuseIfAnyBit(__NR_openat, 2, O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND | (O_TMPFILE & ~O_DIRECTORY));
    } else {
        // read only, or written only as a new file of its own (O_CREAT | O_EXCL):
        // never one that's there, even in its folder
        p.refuseIfAnyBit(__NR_openat, 2, O_TRUNC | O_APPEND | (O_TMPFILE & ~O_DIRECTORY));
        p.refuseUnlessMaskedIn(__NR_openat, 2, O_ACCMODE | O_CREAT | O_EXCL, {O_RDONLY, O_WRONLY | O_CREAT | O_EXCL});
    }
    // Threads, but no new processes and no namespaces
    p.threadsOnly(__NR_clone, CLONE_NEWNS | CLONE_NEWCGROUP | CLONE_NEWUTS | CLONE_NEWIPC | CLONE_NEWUSER | CLONE_NEWPID | CLONE_NEWNET
                                  | CLONE_NEWTIME);
    // No memory made executable: nothing sent from the other computer to jump to
    p.refuseIfAnyBit(__NR_mmap, 2, PROT_EXEC);
    p.refuseIfAnyBit(__NR_mprotect, 2, PROT_EXEC);
    p.refuseIfAnyBit(__NR_pkey_mprotect, 2, PROT_EXEC);
    // Signals to itself only
    const __u32 self = __u32(getpid());
    p.refuseUnlessEqual(__NR_kill, 0, self);
    p.refuseUnlessEqual(__NR_tgkill, 0, self);
    p.refuseIfEqual(__NR_prctl, 0, {PR_SET_DUMPABLE, PR_SET_PTRACER, PR_SET_MM});
    // No typing into a terminal
    p.refuseIfEqual(__NR_ioctl, 1, {TIOCSTI, TIOCLINUX});
    p.ret(SECCOMP_RET_ALLOW);
    return p.f;
}
}

bool seal(For who)
{
    g_keeper = who == For::Files;
    if (!setLimits(who)) {
        fprintf(stderr, "%s: limits: %s\n", g_name, strerror(errno));
        return false;
    }
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 || prctl(PR_SET_DUMPABLE, 0, 0, 0, 0) != 0) return false;
    std::vector<sock_filter> f = filter(who);
    sock_fprog prog{static_cast<unsigned short>(f.size()), f.data()};
    // Every thread at once (the H.264 maker's too)
    const long rc = syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_TSYNC, &prog);
    if (rc != 0) {
        fprintf(stderr, "%s: seccomp: %s\n", g_name, rc < 0 ? strerror(errno) : "a thread refused");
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

int check(const Works &works)
{
    QTextStream out(stdout);
    QByteArray homeFile;
    const QByteArray home = qgetenv("HOME");
    for (const char *name : {"/.bashrc", "/.profile", "/.zshrc", "/.config/user-dirs.dirs", "/.ssh/known_hosts"})
        if (access((home + name).constData(), F_OK) == 0) { homeFile = home + name; break; }
    out << g_name << " --check-sandbox\n";
    out << "  sealed   seccomp " << statusLine("Seccomp") << " (2 = filter), NoNewPrivs " << statusLine("NoNewPrivs") << ", dumpable "
        << prctl(PR_GET_DUMPABLE, 0, 0, 0, 0) << ", Landlock "
        << (g_landlockAbi ? QStringLiteral("ABI %1").arg(g_landlockAbi) : QStringLiteral("not in this kernel")) << "\n";
    out << "  limits   data " << kDataMB << " MB, file size " << (g_keeper ? kKeptFileMB : kFileMB) << " MB, core 0, open files " << kOpenFiles << "\n";
    int bad = 0;
    auto expectRefused = [&](const QString &what, bool refused, int err) {
        out << (refused ? "  refused  " : "  ALLOWED  ") << what.leftJustified(52) << (refused ? QString::fromLocal8Bit(strerror(err)) : QString()) << "\n";
        out.flush();
        if (!refused) ++bad;
    };
    {
        char *const argv[] = {const_cast<char *>("/bin/false"), nullptr};
        const int rc = execve("/bin/false", argv, environ);
        expectRefused(QStringLiteral("execve /bin/false"), rc < 0, errno);
    }
    {
        const int fd = socket(AF_INET, SOCK_STREAM, 0);
        expectRefused(QStringLiteral("socket(AF_INET)"), fd < 0, errno);
        const int fdu = socket(AF_UNIX, SOCK_STREAM, 0);
        expectRefused(QStringLiteral("socket(AF_UNIX)"), fdu < 0, errno);
        int sv[2];
        expectRefused(QStringLiteral("socketpair"), socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0, errno);
    }
    {
        const int fd = open("/tmp/zirah-remote-desktop-check", O_WRONLY | O_CREAT | O_TRUNC, 0600);
        expectRefused(QStringLiteral("open /tmp/zirah-remote-desktop-check for writing"), fd < 0, errno);
        if (fd >= 0) close(fd);
    }
    if (!homeFile.isEmpty()) {
        const int r = open(homeFile.constData(), O_RDONLY);
        expectRefused(QStringLiteral("read %1").arg(QFile::decodeName(homeFile)), r < 0, errno);
        if (r >= 0) close(r);
    } else {
        out << "  --       no file in the home folder to try reading\n";
    }
    {
        const int r = open("/etc/passwd", O_RDONLY);
        expectRefused(QStringLiteral("read /etc/passwd"), r < 0, errno);
        if (r >= 0) close(r);
    }
    {
        const pid_t pid = fork();
        if (pid == 0) _exit(0);
        expectRefused(QStringLiteral("fork"), pid < 0, errno);
    }
    expectRefused(QStringLiteral("kill(parent, 0)"), kill(getppid(), 0) < 0, errno);
    expectRefused(QStringLiteral("ptrace(PTRACE_TRACEME)"), ptrace(PTRACE_TRACEME, 0, nullptr, nullptr) < 0, errno);
    expectRefused(QStringLiteral("unshare(CLONE_NEWUSER)"), unshare(CLONE_NEWUSER) < 0, errno);
    {
        void *m = mmap(nullptr, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        expectRefused(QStringLiteral("mmap(PROT_EXEC)"), m == MAP_FAILED, errno);
    }
    expectRefused(QStringLiteral("prctl(PR_SET_DUMPABLE, 1)"), prctl(PR_SET_DUMPABLE, 1, 0, 0, 0) < 0, errno);
    {
        const size_t big = size_t(kDataMB + 64) << 20;
        void *m = mmap(nullptr, big, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        expectRefused(QStringLiteral("%1 MB of memory").arg(kDataMB + 64), m == MAP_FAILED, errno);
        if (m != MAP_FAILED) munmap(m, big);
    }
    auto expectWorks = [&](const QString &what, bool works) {
        out << (works ? "  works    " : "  BROKEN   ") << what << "\n";
        out.flush();
        if (!works) ++bad;
    };
    {
        bool ran = false;
        std::thread t([&] { ran = true; });
        t.join();
        expectWorks(QStringLiteral("a thread"), ran);
    }
    for (const auto &[what, test] : works) expectWorks(what, test());
    out << (bad == 0 ? "all refused, and it still works\n" : QStringLiteral("%1 checks failed\n").arg(bad));
    return bad == 0 ? 0 : 1;
}
}
