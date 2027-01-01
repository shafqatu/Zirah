// zirah-remote: the CUPS backend of Zirah Remote's printer for the app's
// computer ("On <computer>", src/remote/CONTRACT.md "Printing and files
// back"). cupsd runs it for each job printed to that printer, as root: it's
// 0700 root:root, and cupsd runs a backend that others can't read or run as
// root (backend(7)); one anyone may run it runs as lp. DEVICE_URI is
// zirah-remote:/<uid>/<token>; the job's PDF comes on stdin (or in the file
// argv[6]), from CUPS's own filters (application/vnd.cups-pdf, pdftopdf), and
// the copies to make in argv[4].
//
// It hands the job to the shell of the person the printer was made for and
// waits for its word: the shell sends it on to the app over the sealed line,
// and the app's computer opens its own print window. It does nothing else:
//
//   - only that person's own jobs (argv[2] is the account the URI names; cupsd
//     lets nobody else print there either, requesting-user-name-allowed)
//   - only to the socket zirah-remote-printer (root) made for that printer in
//     /run/zirah-remote-print (root:lp 0710), and only when root listens there.
//     It connects as root, so the helper knows it's cupsd's backend and not lp
//     (who can't make a connection as root); it waits there, as root and
//     nothing read yet, until the helper has looked at it ('G')
//   - then it's lp for good (its groups, group and user, all three ids), not
//     dumpable, in the job's own AppArmor profile (zirah-remote-print-job,
//     which no zirah-remote-printer may read: every person's helper has the
//     same label, and another's could otherwise reopen this one's stdin, the
//     job, through /proc/<pid>/fd/0), and walled in before it reads any of
//     the job: no files at all (Landlock), no new sockets, programs or
//     anything but reading, writing and waiting (seccomp), no new rights
//     (no_new_privs). Until then its own profile, zirah-remote-print, which
//     the helper reads
//
// To the shell, one packet each (SOCK_SEQPACKET): 'J' and JSON {"job",
// "user", "title", "copies"}, then 'D' and up to 64 KiB of the PDF, then
// 'E'. From the shell: 'R' and JSON {"ok", "why"}. From the helper, once,
// before any of that: 'G'.
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/seccomp.h>

#include <cerrno>
#include <climits>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <pwd.h>
#include <string>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

#if defined(__x86_64__)
#define ZRP_AUDIT_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define ZRP_AUDIT_ARCH AUDIT_ARCH_AARCH64
#else
#error "zirah-remote's seccomp filter is written for x86_64 and aarch64"
#endif

namespace
{
// CUPS's backend exit codes (cups/backend.h)
constexpr int kOk = 0;
constexpr int kFailed = 1;   // the job is aborted (the queue's error policy)

constexpr const char *kDir = "/run/zirah-remote-print";
constexpr size_t kPiece = 64 * 1024;
constexpr uint64_t kMost = uint64_t(1) << 30;   // the line's MOST_PRINT

// One line for cupsd (it reads the backend's stderr): STATE:, INFO:, ERROR:
void tell(const char *level, const char *what) { fprintf(stderr, "%s: %s\n", level, what); }

// JSON text, escaped (the title is whatever the program that printed called it)
std::string quoted(const std::string &s)
{
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
            o += char(c);
        } else if (c < 0x20 || c == 0x7f) {
            char b[8];
            snprintf(b, sizeof b, "\\u%04x", c);
            o += b;
        } else {
            o += char(c);
        }
    }
    return o + "\"";
}

// zirah-remote:/<uid>/<token>: digits, and 16 hex digits made by the printer helper
bool parseUri(const char *uri, uid_t *uid, std::string *token)
{
    static const char kScheme[] = "zirah-remote:/";
    if (!uri || strncmp(uri, kScheme, sizeof kScheme - 1) != 0) return false;
    const char *p = uri + sizeof kScheme - 1;
    const char *slash = strchr(p, '/');
    if (!slash || slash == p || slash - p > 10) return false;
    unsigned long long u = 0;
    for (const char *c = p; c < slash; ++c) {
        if (*c < '0' || *c > '9') return false;
        u = u * 10 + unsigned(*c - '0');
    }
    if (u == 0 || u > 0xfffffffeULL) return false;   // never root
    const std::string t = slash + 1;
    if (t.size() != 16) return false;
    for (char c : t)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    *uid = uid_t(u);
    *token = t;
    return true;
}

bool sendPacket(int fd, char kind, const void *data, size_t len)
{
    std::vector<char> b(len + 1);
    b[0] = kind;
    if (len) memcpy(b.data() + 1, data, len);
    for (;;) {
        const ssize_t n = send(fd, b.data(), b.size(), MSG_NOSIGNAL);
        if (n == ssize_t(b.size())) return true;
        if (n < 0 && errno == EINTR) continue;
        return false;
    }
}

// ---- walls ---------------------------------------------------------------------

int llCreate(const landlock_ruleset_attr *attr, size_t size, __u32 flags) { return int(syscall(__NR_landlock_create_ruleset, attr, size, flags)); }

// No file opened, read, written or made from here on, nor TCP: no rule allows any
bool landlock()
{
    const int abi = llCreate(nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION);
    // (a kernel without it: no printing, rather than fewer walls)
    if (abi < 1) return false;
    // (a process without CAP_SYS_ADMIN may wall itself in only after this)
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return false;
    landlock_ruleset_attr attr{};
    __u64 fs = LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR
             | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE | LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR
             | LANDLOCK_ACCESS_FS_MAKE_REG | LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK
             | LANDLOCK_ACCESS_FS_MAKE_SYM;
    if (abi >= 2) fs |= LANDLOCK_ACCESS_FS_REFER;
    if (abi >= 3) fs |= LANDLOCK_ACCESS_FS_TRUNCATE;
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
    if (abi >= 5) fs |= LANDLOCK_ACCESS_FS_IOCTL_DEV;
#endif
    attr.handled_access_fs = fs;
    size_t size = offsetof(landlock_ruleset_attr, handled_access_fs) + sizeof(attr.handled_access_fs);
#ifdef LANDLOCK_ACCESS_NET_BIND_TCP
    if (abi >= 4) {
        attr.handled_access_net = LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;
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
    if (ruleset < 0) return false;
    const bool ok = syscall(__NR_landlock_restrict_self, ruleset, 0) == 0;
    close(ruleset);
    return ok;
}

// Reading, writing, waiting and ending; anything else is refused (EPERM)
bool seccomp()
{
    static const int allowed[] = {
        __NR_read, __NR_write, __NR_writev, __NR_close, __NR_sendto, __NR_sendmsg, __NR_recvfrom, __NR_recvmsg, __NR_ppoll,
        __NR_exit, __NR_exit_group, __NR_rt_sigreturn, __NR_rt_sigprocmask, __NR_brk, __NR_mmap, __NR_munmap, __NR_mremap,
        __NR_madvise, __NR_futex, __NR_clock_gettime, __NR_clock_nanosleep, __NR_nanosleep, __NR_fstat, __NR_newfstatat,
        __NR_getpid, __NR_gettid, __NR_shutdown, __NR_lseek,
#ifdef __NR_poll
        __NR_poll,
#endif
    };
    std::vector<sock_filter> f;
    f.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)));
    f.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, ZRP_AUDIT_ARCH, 1, 0));
    f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS));
    f.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)));
    for (int nr : allowed) {
        f.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, 1));
        f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
    }
    f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA)));
    sock_fprog prog{};
    prog.len = (unsigned short)f.size();
    prog.filter = f.data();
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return false;
    return syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER, 0, &prog) == 0;
}

// lp for good: its groups, group and user (real, effective, saved), and no way
// back (the kernel takes root's capabilities with the last uid 0)
bool becomeLp(uid_t uid, gid_t gid)
{
    if (setgroups(1, &gid) != 0 || setresgid(gid, gid, gid) != 0 || setresuid(uid, uid, uid) != 0) return false;
    uid_t r = 0, e = 0, s = 0;
    gid_t gr = 0, ge = 0, gs = 0;
    if (getresuid(&r, &e, &s) != 0 || getresgid(&gr, &ge, &gs) != 0) return false;
    if (r != uid || e != uid || s != uid || gr != gid || ge != gid || gs != gid) return false;
    // Nobody else of lp's reads its memory or steers it
    if (prctl(PR_SET_DUMPABLE, 0, 0, 0, 0) != 0) return false;
    return setresuid(0, 0, 0) != 0 && setresgid(0, 0, 0) != 0;
}

// The job's own AppArmor profile from here on (zirah-remote-print-job): one
// no zirah-remote-printer may read, as it could the backend's (to look at it
// before its go). Only from zirah-remote-print, the profile the helper saw;
// with AppArmor off (the helper then looked at no label) nothing to change.
// Before no_new_privs, which would refuse the change
bool jobProfile()
{
    const auto label = [] {
        for (const char *at : {"/proc/self/attr/apparmor/current", "/proc/self/attr/current"}) {
            const int fd = open(at, O_RDONLY | O_CLOEXEC);
            if (fd < 0) continue;
            char b[256];
            const ssize_t n = read(fd, b, sizeof b - 1);
            close(fd);
            if (n <= 0) continue;
            std::string l(b, size_t(n));
            while (!l.empty() && (l.back() == '\n' || l.back() == '\0')) l.pop_back();
            return l;
        }
        return std::string();
    };
    const std::string was = label();
    if (was.rfind("zirah-remote-print ", 0) != 0) return was.empty() || was == "unconfined";
    static const char kChange[] = "changeprofile zirah-remote-print-job";
    bool changed = false;
    for (const char *at : {"/proc/self/attr/apparmor/current", "/proc/self/attr/current"}) {
        const int fd = open(at, O_WRONLY | O_CLOEXEC);
        if (fd < 0) continue;
        changed = write(fd, kChange, sizeof kChange - 1) == ssize_t(sizeof kChange - 1);
        close(fd);
        break;
    }
    return changed && label().rfind("zirah-remote-print-job ", 0) == 0;
}

// The helper's go ('G'): it looked at this process and it's cupsd's backend
bool helperSaysGo(int sock)
{
    pollfd p{sock, POLLIN, 0};
    for (;;) {
        const int r = poll(&p, 1, 30000);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return false;
        char b[8];
        const ssize_t n = recv(sock, b, sizeof b, 0);
        if (n < 0 && errno == EINTR) continue;
        return n == 1 && b[0] == 'G';
    }
}

// The shell's word: 'R' and JSON {"ok", "why"}; "" when it never came
std::string answer(int sock, int timeoutMs)
{
    pollfd p{sock, POLLIN, 0};
    for (;;) {
        const int r = poll(&p, 1, timeoutMs);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return {};
        char buf[512];
        const ssize_t n = recv(sock, buf, sizeof buf, 0);
        if (n < 0 && errno == EINTR) continue;
        // (the shell closed it with pages of ours unread, after its word: the
        // kernel tells that once, before the word itself)
        if (n < 0 && errno == ECONNRESET) continue;
        if (n <= 1 || buf[0] != 'R') return {};
        return std::string(buf + 1, size_t(n - 1));
    }
}

bool saysOk(const std::string &json) { return json.find("\"ok\":true") != std::string::npos; }

std::string whyOf(const std::string &json)
{
    const size_t at = json.find("\"why\":\"");
    if (at == std::string::npos) return {};
    std::string w;
    for (size_t i = at + 7; i < json.size() && json[i] != '"' && w.size() < 16; ++i)
        if ((json[i] >= 'a' && json[i] <= 'z') || json[i] == '-') w += json[i];
    return w;
}

// What cupsd shows of a no (English: cupsd's own log and its job states are)
const char *saying(const std::string &why)
{
    if (why == "locked") return "The Zirah is locked";
    if (why == "gone") return "The app's computer isn't connected any more";
    if (why == "busy") return "Its print window is open already";
    if (why == "room") return "No room on the app's computer";
    if (why == "big") return "Too big to print there (1 GB at most)";
    if (why == "short") return "The pages didn't arrive whole";
    if (why == "off") return "The app's computer doesn't print from the Zirah";
    return "The pages didn't go to the app's computer";
}
}

int main(int argc, char **argv)
{
    signal(SIGPIPE, SIG_IGN);
    // (asked what it can print to: nothing to find, its printers are made for connections)
    if (argc == 1) return kOk;
    if (argc < 6 || argc > 7) {
        fprintf(stderr, "Usage: %s job-id user title copies options [file]\n", argv[0]);
        return kFailed;
    }
    // cupsd's, as root (its mode is 0700); never anyone else's
    if (getuid() != 0 || geteuid() != 0) {
        tell("ERROR", "Zirah Remote's printer starts only from cupsd, as root (its backend's mode is 0700)");
        return kFailed;
    }

    uid_t uid = 0;
    std::string token;
    if (!parseUri(getenv("DEVICE_URI"), &uid, &token)) {
        tell("ERROR", "This printer's address isn't one of Zirah Remote's");
        return kFailed;
    }
    // The job's own account is the one the printer was made for
    const passwd *pw = getpwnam(argv[2]);
    if (!pw || pw->pw_uid != uid) {
        tell("ERROR", "Only the person working from that computer prints to it");
        return kFailed;
    }
    // cupsd's own account for what it starts (its User and Group: lp)
    const passwd *lpw = getpwnam("lp");
    const group *lpg = getgrnam("lp");
    if (!lpw || !lpg || lpw->pw_uid == 0 || lpg->gr_gid == 0) {
        tell("ERROR", "This computer has no lp account");
        return kFailed;
    }
    const uid_t lpUid = lpw->pw_uid;
    const gid_t lpGid = lpg->gr_gid;
    const std::string user = argv[2];
    const std::string title = std::string(argv[3]).substr(0, 1024);
    long copies = strtol(argv[4], nullptr, 10);
    if (copies < 1) copies = 1;
    if (copies > 999) copies = 999;
    const long job = strtol(argv[1], nullptr, 10);

    // The shell's socket for this printer, which root made and listens on;
    // connected as root, which lp can never be
    const int sock = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof addr.sun_path, "%s/%u-%s.sock", kDir, unsigned(uid), token.c_str());
    if (sock < 0 || connect(sock, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0) {
        tell("ERROR", "The app's computer isn't connected any more");
        return kFailed;
    }
    ucred cred{};
    socklen_t len = sizeof cred;
    if (getsockopt(sock, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.uid != 0) {
        tell("ERROR", "This printer's socket isn't Zirah Remote's");
        return kFailed;
    }
    tell("STATE", "+connecting-to-device");
    if (!helperSaysGo(sock)) {
        tell("ERROR", "This printer's socket isn't Zirah Remote's");
        return kFailed;
    }

    // From here on lp, in the job's profile, and walled in, before anything of the job is read
    if (!becomeLp(lpUid, lpGid) || !jobProfile()) {
        tell("ERROR", "Zirah Remote's printer couldn't wall itself in");
        return kFailed;
    }
    int in = 0;
    if (argc == 7) {
        in = open(argv[6], O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (in < 0) {
            tell("ERROR", "The job's file can't be read");
            return kFailed;
        }
    }
    if (!landlock() || !seccomp()) {
        tell("ERROR", "Zirah Remote's printer couldn't wall itself in");
        return kFailed;
    }

    char head[1536];
    const int hl = snprintf(head, sizeof head, "{\"job\":%ld,\"user\":%s,\"title\":%s,\"copies\":%ld}", job, quoted(user).c_str(),
                            quoted(title).c_str(), copies);
    if (hl <= 0 || size_t(hl) >= sizeof head || !sendPacket(sock, 'J', head, size_t(hl))) {
        tell("ERROR", "The app's computer isn't connected any more");
        return kFailed;
    }
    tell("STATE", "-connecting-to-device");
    tell("INFO", "Sending the pages to the app's computer");

    // The pages, as they come from CUPS's filters; the shell may say no meanwhile
    std::vector<char> buf(kPiece);
    uint64_t total = 0;
    for (;;) {
        pollfd p{sock, POLLIN, 0};
        if (poll(&p, 1, 0) > 0) {
            const std::string a = answer(sock, 0);
            tell("ERROR", saying(whyOf(a)));
            return kFailed;
        }
        const ssize_t n = read(in, buf.data(), buf.size());
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) {
            tell("ERROR", "The job's pages couldn't be read");
            return kFailed;
        }
        if (n == 0) break;
        total += uint64_t(n);
        if (total > kMost) {
            tell("ERROR", saying("big"));
            return kFailed;
        }
        if (!sendPacket(sock, 'D', buf.data(), size_t(n))) {
            tell("ERROR", saying(whyOf(answer(sock, 1000))));
            return kFailed;
        }
    }
    if (!sendPacket(sock, 'E', nullptr, 0)) {
        tell("ERROR", saying("gone"));
        return kFailed;
    }
    // (the app's computer may take a while to have it all: a slow line)
    const std::string a = answer(sock, -1);
    if (!saysOk(a)) {
        tell("ERROR", saying(a.empty() ? "gone" : whyOf(a)));
        return kFailed;
    }
    tell("INFO", "On the app's computer: its print window opened");
    return kOk;
}
