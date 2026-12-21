// The sealing (sandbox.h says what it does). Copied from Search's sealed
// reader (src/search/reader/sandbox.cpp, itself from Zirah Audio's scanner
// and Zirah Reader's reader), not shared: the document comes on stdin, so the
// only folders it may read are the system's (/usr, the font settings and
// their cache), and --check-sandbox tries what matters here.
#include "sandbox.h"

#include <QByteArray>
#include <QDirIterator>
#include <QFile>
#include <QList>
#include <QTextStream>

#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstring>
#include <fcntl.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/seccomp.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <termios.h>
#include <thread>
#include <unistd.h>
#include <vector>

#if defined(__x86_64__)
#define ZIRAH_AUDIT_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define ZIRAH_AUDIT_ARCH AUDIT_ARCH_AARCH64
#else
#error "zirah-office-peek's seccomp filter is written for x86_64 and aarch64"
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

namespace
{
int g_landlockAbi = 0;

// ---- limits -----------------------------------------------------------------------

bool limit(int resource, rlim_t value)
{
    rlimit now{};
    getrlimit(resource, &now);
    if (now.rlim_max != RLIM_INFINITY && now.rlim_max < value) value = now.rlim_max;
    const rlimit l{value, value};   // soft and hard: it can't raise them again
    return setrlimit(resource, &l) == 0;
}

constexpr rlim_t kOpenFiles = 64;

bool setLimits(qint64 dataMB)
{
    bool ok = limit(RLIMIT_DATA, rlim_t(dataMB) << 20);
    ok = limit(RLIMIT_FSIZE, 0) && ok;      // no file grows (sockets and /dev/null don't count)
    ok = limit(RLIMIT_CORE, 0) && ok;
    ok = limit(RLIMIT_NOFILE, kOpenFiles) && ok;
    ok = limit(RLIMIT_MEMLOCK, 0) && ok;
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

// ---- Landlock: read only, and only the folders, /usr and its own /proc entry ---------

int llCreate(const landlock_ruleset_attr *attr, size_t size, __u32 flags) { return int(syscall(__NR_landlock_create_ruleset, attr, size, flags)); }
int llAdd(int fd, landlock_rule_type type, const void *attr) { return int(syscall(__NR_landlock_add_rule, fd, type, attr, 0)); }
int llRestrict(int fd) { return int(syscall(__NR_landlock_restrict_self, fd, 0)); }

QByteArrayList readablePlaces(const QByteArrayList &roots)
{
    // The system's libraries and data (fonts, Qt's plugins, loaded already),
    // the font settings and their cache (the roots it was given), its own
    // /proc entry, and random numbers; never the person's files
    QByteArrayList places{"/usr", "/proc/self", "/dev/urandom"};
    for (const QByteArray &root : roots)
        if (root.startsWith('/') && root != "/") places << root;
    return places;
}

bool landlock(const QByteArrayList &roots)
{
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
        fprintf(stderr, "zirah-office-peek: Landlock: %s\n", strerror(errno));
        return false;
    }
    const __u64 read = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
    for (const QByteArray &place : readablePlaces(roots)) {
        const int fd = open(place.constData(), O_PATH | O_CLOEXEC);
        if (fd < 0) continue;   // not here (a folder that has gone): nothing to allow
        struct stat st{};
        fstat(fd, &st);
        landlock_path_beneath_attr rule{};
        rule.allowed_access = S_ISDIR(st.st_mode) ? read : LANDLOCK_ACCESS_FS_READ_FILE;
        rule.parent_fd = fd;
        const int rc = llAdd(ruleset, LANDLOCK_RULE_PATH_BENEATH, &rule);
        close(fd);
        if (rc != 0) {
            fprintf(stderr, "zirah-office-peek: Landlock rule for %s: %s\n", place.constData(), strerror(errno));
            close(ruleset);
            return false;
        }
    }
    const int rc = llRestrict(ruleset);
    close(ruleset);
    if (rc != 0) {
        fprintf(stderr, "zirah-office-peek: Landlock: %s\n", strerror(errno));
        return false;
    }
    g_landlockAbi = abi;
    return true;
}

// ---- seccomp ------------------------------------------------------------------------------

struct Program
{
    std::vector<sock_filter> f;
    void stmt(__u16 code, __u32 k) { f.push_back(sock_filter{code, 0, 0, k}); }
    void jump(__u16 code, __u32 k, __u8 jt, __u8 jf) { f.push_back(sock_filter{code, jt, jf, k}); }
    void loadNr() { stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)); }
    // The low 32 bits of an argument (both architectures are little-endian);
    // flags, options, ioctl requests and pids all live there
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
    // clone: threads only (CLONE_THREAD), and no new namespaces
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

std::vector<sock_filter> filter()
{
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

    // Running programs, making processes, sockets and passing files on
    for (int nr : {__NR_execve, __NR_execveat, __NR_socket, __NR_socketpair, __NR_connect, __NR_bind, __NR_listen, __NR_accept,
                   __NR_accept4, __NR_sendmsg, __NR_sendmmsg})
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
    // Changing files and folders (it never writes anything)
    for (int nr : {__NR_unlinkat, __NR_renameat, __NR_renameat2, __NR_mkdirat, __NR_linkat, __NR_symlinkat, __NR_mknodat, __NR_fchmod,
                   __NR_fchmodat, __NR_fchmodat2, __NR_fchown, __NR_fchownat, __NR_truncate, __NR_utimensat, __NR_setxattr,
                   __NR_lsetxattr, __NR_fsetxattr, __NR_setxattrat, __NR_removexattr, __NR_lremovexattr, __NR_fremovexattr,
                   __NR_removexattrat, __NR_fanotify_init, __NR_fanotify_mark, __NR_quotactl, __NR_quotactl_fd, __NR_swapon,
                   __NR_swapoff, __NR_acct})
        p.refuse(nr);
    // The machine: rebooting, its log, its name, its clock, terminals
    for (int nr : {__NR_reboot, __NR_syslog, __NR_vhangup, __NR_sethostname, __NR_setdomainname, __NR_settimeofday,
                   __NR_clock_settime, __NR_clock_adjtime, __NR_adjtimex, __NR_lookup_dcookie, __NR_nfsservctl})
        p.refuse(nr);
#if defined(__x86_64__)
    // x86_64's older spellings of the same, and its own risky ones
    for (int nr : {__NR_fork, __NR_vfork, __NR_creat, __NR_unlink, __NR_rename, __NR_mkdir, __NR_rmdir, __NR_link, __NR_symlink,
                   __NR_mknod, __NR_chmod, __NR_chown, __NR_lchown, __NR_utime, __NR_utimes, __NR_futimesat, __NR_iopl, __NR_ioperm,
                   __NR_modify_ldt, __NR_uselib, __NR__sysctl, __NR_ustat, __NR_sysfs})
        p.refuse(nr);
    p.refuseIfAnyBit(__NR_open, 1, O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND | (O_TMPFILE & ~O_DIRECTORY));
#endif
    // Newer calls whose arguments can't be looked at: "not here", so the C library uses the older ones
    p.refuse(__NR_clone3, ENOSYS);
    p.refuse(__NR_openat2, ENOSYS);
    // Files are opened for reading only
    p.refuseIfAnyBit(__NR_openat, 2, O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND | (O_TMPFILE & ~O_DIRECTORY));
    // Threads, but no new processes and no namespaces
    p.threadsOnly(__NR_clone, CLONE_NEWNS | CLONE_NEWCGROUP | CLONE_NEWUTS | CLONE_NEWIPC | CLONE_NEWUSER | CLONE_NEWPID | CLONE_NEWNET
                                  | CLONE_NEWTIME);
    // No memory made executable (no code from a file to jump to)
    p.refuseIfAnyBit(__NR_mmap, 2, PROT_EXEC);
    p.refuseIfAnyBit(__NR_mprotect, 2, PROT_EXEC);
    p.refuseIfAnyBit(__NR_pkey_mprotect, 2, PROT_EXEC);
    // Signals to itself only
    const __u32 self = __u32(getpid());
    p.refuseUnlessEqual(__NR_kill, 0, self);
    p.refuseUnlessEqual(__NR_tgkill, 0, self);
    // Not dumpable again, nobody allowed to trace it
    p.refuseIfEqual(__NR_prctl, 0, {PR_SET_DUMPABLE, PR_SET_PTRACER, PR_SET_MM});
    // No typing into a terminal
    p.refuseIfEqual(__NR_ioctl, 1, {TIOCSTI, TIOCLINUX});
    p.ret(SECCOMP_RET_ALLOW);
    return p.f;
}

bool seccomp()
{
    std::vector<sock_filter> f = filter();
    sock_fprog prog{static_cast<unsigned short>(f.size()), f.data()};
    // Every thread at once (Qt may have started some)
    const long rc = syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_TSYNC, &prog);
    if (rc != 0) {
        fprintf(stderr, "zirah-office-peek: seccomp: %s\n", rc < 0 ? strerror(errno) : "a thread refused");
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

namespace sandbox
{
void early()
{
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    signal(SIGXFSZ, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
}

int landlockAbi() { return g_landlockAbi; }

bool seal(qint64 dataMB, const QByteArrayList &roots)
{
    // Landlock covers the thread that asks only: there must be no other yet
    if (const int n = threads(); n != 1) {
        // Which ones (a decoder's library that started a pool when it loaded)
        QByteArray names;
        QDirIterator it(QStringLiteral("/proc/self/task"), QDir::Dirs | QDir::NoDotAndDotDot);
        while (it.hasNext()) {
            QFile comm(it.next() + QStringLiteral("/comm"));
            if (comm.open(QIODevice::ReadOnly)) names += ' ' + comm.readAll().trimmed();
        }
        fprintf(stderr, "zirah-office-peek: %d threads before sealing (%s); expected 1\n", n, names.constData());
        return false;
    }
    if (!setLimits(dataMB)) {
        fprintf(stderr, "zirah-office-peek: limits: %s\n", strerror(errno));
        return false;
    }
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 || prctl(PR_SET_DUMPABLE, 0, 0, 0, 0) != 0) return false;
    return landlock(roots) && seccomp();
}

int check(qint64 dataMB, const QByteArrayList &roots, const std::function<bool()> &works)
{
    QTextStream out(stdout);
    // Chosen before sealing: a file under the roots (it must stay readable, and
    // not writable), a file of the person's outside them, and one of the system's
    QByteArray rootFile, rootDir;
    for (const QByteArray &root : roots) {
        QDirIterator it(QFile::decodeName(root), QDir::Files, QDirIterator::Subdirectories);
        if (it.hasNext()) { rootFile = QFile::encodeName(it.next()); rootDir = root; break; }
    }
    auto underRoots = [&roots](const QByteArray &path) {
        for (const QByteArray &root : roots)
            if (path.startsWith(root + '/')) return true;
        return false;
    };
    QByteArray homeFile;
    const QByteArray home = qgetenv("HOME");
    for (const char *name : {"/.bashrc", "/.profile", "/.zshrc", "/.config/user-dirs.dirs", "/.ssh/known_hosts"})
        if (access((home + name).constData(), F_OK) == 0 && !underRoots(home + name)) { homeFile = home + name; break; }
    const QByteArray systemFile = access("/etc/passwd", F_OK) == 0 ? QByteArray("/etc/passwd") : QByteArray("/etc/hostname");
    if (!seal(dataMB, roots)) {
        out << "zirah-office-peek: couldn't seal\n";
        return 1;
    }
    out << "zirah-office-peek --check-sandbox\n";
    out << "  sealed   seccomp " << statusLine("Seccomp") << " (2 = filter), NoNewPrivs " << statusLine("NoNewPrivs") << ", dumpable "
        << prctl(PR_GET_DUMPABLE, 0, 0, 0, 0) << ", Landlock "
        << (g_landlockAbi ? QStringLiteral("ABI %1").arg(g_landlockAbi) : QStringLiteral("not in this kernel")) << "\n";
    out << "  limits   data " << dataMB << " MB, file size 0, core 0, open files " << kOpenFiles << "\n";
    out << "  roots    " << QFile::decodeName(roots.join(' ')) << "\n";
    int bad = 0;
    auto expectRefused = [&](const QString &what, bool refused, int err) {
        out << (refused ? "  refused  " : "  ALLOWED  ") << what.leftJustified(64) << (refused ? QString::fromLocal8Bit(strerror(err)) : QString()) << "\n";
        out.flush();
        if (!refused) ++bad;
    };
    auto expectWorks = [&](const QString &what, bool works) {
        out << (works ? "  works    " : "  BROKEN   ") << what << "\n";
        out.flush();
        if (!works) ++bad;
    };

    {
        char *const argv[] = {const_cast<char *>("/bin/false"), nullptr};
        const int rc = execve("/bin/false", argv, environ);   // if this ran, the exit code is 1
        expectRefused(QStringLiteral("execve /bin/false"), rc < 0, errno);
    }
    {
        const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        expectRefused(QStringLiteral("socket(AF_UNIX)"), fd < 0, errno);
        const int fd4 = socket(AF_INET, SOCK_STREAM, 0);
        expectRefused(QStringLiteral("socket(AF_INET)"), fd4 < 0, errno);
        int sv[2];
        expectRefused(QStringLiteral("socketpair"), socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0, errno);
    }
    {
        const int fd = open("/tmp/zirah-office-peek-check", O_WRONLY | O_CREAT | O_TRUNC, 0600);
        expectRefused(QStringLiteral("open /tmp/zirah-office-peek-check for writing"), fd < 0, errno);
        if (fd >= 0) close(fd);
    }
    if (!rootFile.isEmpty()) {
        const int w = open(rootFile.constData(), O_WRONLY | O_APPEND);
        expectRefused(QStringLiteral("open %1 for writing").arg(QFile::decodeName(rootFile)), w < 0, errno);
        if (w >= 0) close(w);
        const QByteArray made = rootDir + "/zirah-office-peek-check.txt";
        const int c = open(made.constData(), O_RDWR | O_CREAT | O_EXCL, 0600);
        expectRefused(QStringLiteral("make %1").arg(QFile::decodeName(made)), c < 0, errno);
        if (c >= 0) { close(c); unlink(made.constData()); }
        // Renamed onto itself: a change if allowed, though not a harmful one
        expectRefused(QStringLiteral("rename %1").arg(QFile::decodeName(rootFile)), rename(rootFile.constData(), rootFile.constData()) < 0, errno);
        const int r = open(rootFile.constData(), O_RDONLY | O_CLOEXEC);
        char head[4];
        const bool ok = r >= 0 && read(r, head, 4) == 4;
        if (r >= 0) close(r);
        expectWorks(QStringLiteral("reading %1 (under a root)").arg(QFile::decodeName(rootFile)), ok);
    } else {
        out << "  --       no file under the roots to try\n";
    }
    // Reading outside the roots: Landlock's wall (AppArmor's profile says the same from outside)
    for (const QByteArray &outside : {homeFile, systemFile}) {
        if (outside.isEmpty()) continue;
        const int r = open(outside.constData(), O_RDONLY);
        if (g_landlockAbi) expectRefused(QStringLiteral("read %1").arg(QFile::decodeName(outside)), r < 0, errno);
        else out << "  --       read " << QFile::decodeName(outside) << ": no Landlock here, AppArmor's wall only\n";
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
        const size_t big = size_t(dataMB + 64) << 20;
        void *m = mmap(nullptr, big, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        expectRefused(QStringLiteral("%1 MB of memory").arg(dataMB + 64), m == MAP_FAILED, errno);
        if (m != MAP_FAILED) munmap(m, big);
    }
    {
        bool ran = false;
        std::thread t([&] { ran = true; });
        t.join();
        expectWorks(QStringLiteral("a thread"), ran);
    }
    if (works) expectWorks(QStringLiteral("reading a document and drawing its first page (after sealing)"), works());
    out << (bad == 0 ? "all refused, and it still reads\n" : QStringLiteral("%1 checks failed\n").arg(bad));
    return bad == 0 ? 0 : 1;
}
}
