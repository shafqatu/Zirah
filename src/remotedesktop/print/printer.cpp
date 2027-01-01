// zirah-remote-printer: Zirah Remote's printer for the app's computer, made
// and taken away (src/remote/CONTRACT.md "Printing and files back"). Root,
// one process a connection (zirah-remote-printer.socket, Accept=yes), and
// only for the protected shell (src/capture/trust.hpp: its saved group).
//
// The shell connects when someone working here from another computer is let
// in and their app prints ("print"), and keeps the connection while they're
// connected. Its one ask, "on" {"name", "computer"}: a CUPS printer for that
// person alone, named after the computer ("On-Alexs-MacBook-Air", shown as
// "On Alex's MacBook Air", which the shell words in the person's language),
// not shared, printing through the zirah-remote backend (backend.cpp) to a
// socket made here for it (/run/zirah-remote-print/<uid>-<token>.sock,
// root:lp 0660, in a folder lp can't list). Only that person may print to it,
// and cupsd knows who prints: the printer's policy is Debian's "authenticated"
// one (a job needs its account, by the socket's peer or a password), not a
// name anyone may give. Each job the backend brings to the socket is checked
// (root's, that very backend file, not traced, its own AppArmor profile, and a
// job cupsd is printing on this printer for that person, once) and handed to
// the shell with SCM_RIGHTS: "job". When the shell's connection closes (the
// person left, the shell ended) the printer goes, with its socket. Each one
// holds a lock (<uid>-<token>.lock) while it's there.
//
// The backend is cupsd's own because it connects as root (0700, cupsd runs it
// as root: lp, whose programs parse what anyone prints, can never connect as
// root) and runs that very file, in its own profile; it waits, as root and
// nothing of the job read, until this has looked, then becomes lp and walls
// itself in. (Looking at a root process's /proc takes CAP_SYS_PTRACE all the
// same: the kernel lets one process read another's only with all of that
// one's capabilities, or that one; this one's AppArmor profile lets it read
// the backend's alone, and only before its go: then it's in the job's
// profile, which nobody reads. The computer's namespaces it knows without
// reading any other process's /proc but the backend's: PID 1's root mount,
// which the backend's mount table must have (anyone may read those), and
// its own user namespace, zirah_trust::runs_plainly_by_mounts.) Before each job the
// printer is looked at again (zrp::queueChanged: still printing to its own
// socket, for this person alone, the "authenticated" policy, not shared): an
// administrator's program could change it over IPP without a password. A
// printer changed so takes no more jobs, and goes.
//
//   zirah-remote-printer           (from systemd: the shell's connection on stdin)
//   zirah-remote-printer --tidy    printers of connections that are over
//                                  (at start, and after each connection)
//
// It runs nothing and opens nothing of anyone's; libcups speaks to cupsd on
// its own socket, as root.
#include "queuecheck.h"
#include "trust.hpp"

#include <cups/cups.h>

#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <grp.h>
#include <poll.h>
#include <pwd.h>
#include <set>
#include <string>
#include <strings.h>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

namespace
{
constexpr const char *kDir = "/run/zirah-remote-print";
constexpr const char *kBackend = "/usr/lib/cups/backend/zirah-remote";
constexpr const char *kLabel = "zirah-remote-print";
constexpr const char *kPpd = "/usr/share/zirah/remote/zirah-remote.ppd";
constexpr const char *kScheme = "zirah-remote:/";

volatile sig_atomic_t g_stop = 0;
void onSignal(int) { g_stop = 1; }

void say(const char *what) { fprintf(stderr, "zirah-remote-printer: %s\n", what); }

// The JSON the shell sends is small and flat: one string field's value
std::string field(const std::string &json, const char *name)
{
    const std::string key = std::string("\"") + name + "\":\"";
    const size_t at = json.find(key);
    if (at == std::string::npos) return {};
    std::string out;
    for (size_t i = at + key.size(); i < json.size(); ++i) {
        const char c = json[i];
        if (c == '"') return out;
        if (c == '\\' && i + 1 < json.size()) {
            const char e = json[++i];
            if (e == 'u' && i + 4 < json.size()) {
                const unsigned v = unsigned(strtoul(json.substr(i + 1, 4).c_str(), nullptr, 16));
                i += 4;
                // (UTF-16 from the shell's QJsonDocument only for control characters: dropped)
                if (v >= 0x20 && v < 0x80) out += char(v);
                continue;
            }
            out += e == 'n' || e == 't' || e == 'r' ? ' ' : e;
            continue;
        }
        out += c;
    }
    return {};
}

std::string quoted(const std::string &s)
{
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += char(c); }
        else if (c >= 0x20) o += char(c);
    }
    return o + "\"";
}

// Text for printer-info: UTF-8 as the shell gave it, without control characters, cut short
std::string plainText(const std::string &s, size_t most)
{
    std::string o;
    for (unsigned char c : s)
        if (c >= 0x20 && c != 0x7f) o += char(c);
    if (o.size() > most) {
        o.resize(most);
        while (!o.empty() && (static_cast<unsigned char>(o.back()) & 0xc0) == 0x80) o.pop_back();   // (a letter's edge)
        if (!o.empty() && static_cast<unsigned char>(o.back()) >= 0xc0) o.pop_back();
    }
    return o;
}

// A queue's name from the computer's: "On-" and its ASCII letters and digits,
// the rest one "-" (CUPS takes no spaces, slashes, quotes or #)
std::string queueName(const std::string &computer)
{
    std::string q = "On-";
    bool dash = false;
    for (unsigned char c : computer) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            if (dash && q.size() > 3) q += '-';
            dash = false;
            q += char(c);
        } else if (c == ' ' || c == '-' || c == '_' || c == '.') {
            dash = true;
        }
        if (q.size() >= 100) break;
    }
    return q.size() > 3 ? q : "On-another-computer";
}

http_t *cups()
{
    // (cupsd's own socket, /run/cups/cups.sock; it starts when asked: cups.socket)
    http_t *h = httpConnect2(cupsServer(), ippPort(), nullptr, AF_UNSPEC, HTTP_ENCRYPTION_NEVER, 1, 30000, nullptr);
    if (!h) {
        say("can't reach cupsd");
        return nullptr;
    }
    // Every request as root by the socket's own word (cupsd checks the peer's
    // uid): a request that needs no password would otherwise go as nobody's,
    // and cupsd hides a job's owner from those (JobPrivateValues)
    httpSetAuthString(h, "PeerCred", "root");
    return h;
}

std::string printerUri(const std::string &name)
{
    char uri[HTTP_MAX_URI];
    httpAssembleURIf(HTTP_URI_CODING_ALL, uri, sizeof uri, "ipp", nullptr, "localhost", 0, "/printers/%s", name.c_str());
    return uri;
}

bool simple(http_t *h, ipp_op_t op, const std::string &name)
{
    ipp_t *req = ippNewRequest(op);
    ippAddString(req, IPP_TAG_OPERATION, IPP_TAG_URI, "printer-uri", nullptr, printerUri(name).c_str());
    ippAddString(req, IPP_TAG_OPERATION, IPP_TAG_NAME, "requesting-user-name", nullptr, "root");
    ippDelete(cupsDoRequest(h, req, "/admin/"));
    return cupsLastError() <= IPP_STATUS_OK_CONFLICTING;
}

struct Queue {
    std::string name, uri;
};

// Every printer's name and address
std::vector<Queue> queues(http_t *h)
{
    std::vector<Queue> out;
    ipp_t *req = ippNewRequest(IPP_OP_CUPS_GET_PRINTERS);
    static const char *const want[] = {"printer-name", "device-uri"};
    ippAddStrings(req, IPP_TAG_OPERATION, IPP_TAG_KEYWORD, "requested-attributes", 2, nullptr, want);
    ippAddString(req, IPP_TAG_OPERATION, IPP_TAG_NAME, "requesting-user-name", nullptr, "root");
    ipp_t *resp = cupsDoRequest(h, req, "/");
    if (!resp) return out;
    Queue q;
    for (ipp_attribute_t *a = ippFirstAttribute(resp); a; a = ippNextAttribute(resp)) {
        if (!ippGetName(a)) {
            if (!q.name.empty()) out.push_back(q);
            q = {};
            continue;
        }
        if (!strcmp(ippGetName(a), "printer-name")) q.name = ippGetString(a, 0, nullptr) ? ippGetString(a, 0, nullptr) : "";
        else if (!strcmp(ippGetName(a), "device-uri")) q.uri = ippGetString(a, 0, nullptr) ? ippGetString(a, 0, nullptr) : "";
    }
    if (!q.name.empty()) out.push_back(q);
    ippDelete(resp);
    return out;
}

// A printer's lock: its helper holds it while the printer is there (a lock,
// not a look at listening sockets: each helper has a network of its own,
// PrivateNetwork, so no other sees its socket in /proc/net/unix)
std::string lockOf(const std::string &sock)
{
    return sock.size() > 5 ? sock.substr(0, sock.size() - 5) + ".lock" : std::string();
}

// Its helper is still there (its lock is held)
bool held(const std::string &lock)
{
    const int fd = open(lock.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return false;
    const bool busy = flock(fd, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK;
    close(fd);
    return busy;
}

// Names are chosen and printers made one helper at a time
int namesLock()
{
    const int fd = open((std::string(kDir) + "/names.lock").c_str(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd >= 0 && flock(fd, LOCK_EX) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

std::string socketOf(const std::string &uri)
{
    // zirah-remote:/<uid>/<token> → /run/zirah-remote-print/<uid>-<token>.sock
    if (uri.rfind(kScheme, 0) != 0) return {};
    std::string rest = uri.substr(strlen(kScheme));
    const size_t slash = rest.find('/');
    if (slash == std::string::npos || rest.find_first_not_of("0123456789abcdef/") != std::string::npos) return {};
    return std::string(kDir) + "/" + rest.substr(0, slash) + "-" + rest.substr(slash + 1) + ".sock";
}

// Printers of connections that are over: nobody holds their lock
int tidy()
{
    // (only when there's one: otherwise cupsd isn't started for nothing)
    std::ifstream conf("/etc/cups/printers.conf");
    std::string all((std::istreambuf_iterator<char>(conf)), std::istreambuf_iterator<char>());
    if (all.find(std::string("DeviceURI ") + kScheme) == std::string::npos) return 0;
    http_t *h = cups();
    if (!h) return 1;
    // (the printers first: one made after this has its lock held already)
    for (const Queue &q : queues(h)) {
        if (q.uri.rfind(kScheme, 0) != 0) continue;
        const std::string sock = socketOf(q.uri);
        if (!sock.empty() && held(lockOf(sock))) continue;
        if (simple(h, IPP_OP_CUPS_DELETE_PRINTER, q.name)) fprintf(stderr, "zirah-remote-printer: took away %s (its connection is over)\n", q.name.c_str());
        if (!sock.empty()) {
            struct stat st{};
            if (lstat(sock.c_str(), &st) == 0 && S_ISSOCK(st.st_mode)) unlink(sock.c_str());
            const std::string lock = lockOf(sock);
            if (lstat(lock.c_str(), &st) == 0 && S_ISREG(st.st_mode) && !held(lock)) unlink(lock.c_str());
        }
    }
    httpClose(h);
    return 0;
}

bool sendTo(int fd, const std::string &m, int passFd = -1)
{
    iovec io{const_cast<char *>(m.data()), m.size()};
    msghdr msg{};
    msg.msg_iov = &io;
    msg.msg_iovlen = 1;
    alignas(cmsghdr) char ctl[CMSG_SPACE(sizeof(int))];
    if (passFd >= 0) {
        memset(ctl, 0, sizeof ctl);
        msg.msg_control = ctl;
        msg.msg_controllen = sizeof ctl;
        cmsghdr *c = CMSG_FIRSTHDR(&msg);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(c), &passFd, sizeof(int));
    }
    return sendmsg(fd, &msg, MSG_NOSIGNAL) == ssize_t(m.size());
}

bool appArmorOn()
{
    std::ifstream f("/sys/module/apparmor/parameters/enabled");
    std::string v;
    return f >> v && v == "Y";
}

std::string labelOf(pid_t pid)
{
    for (const char *where : {"/proc/%d/attr/apparmor/current", "/proc/%d/attr/current"}) {
        char path[64];
        snprintf(path, sizeof path, where, int(pid));
        std::ifstream f(path);
        std::string l;
        if (std::getline(f, l)) {
            while (!l.empty() && (l.back() == '\n' || l.back() == '\0')) l.pop_back();
            return l;
        }
    }
    return {};
}

// A job's connection: from cupsd's zirah-remote backend itself, which
// connected as root (lp, or anyone else but root, can't), runs that very file,
// in the computer's own namespaces (PID 1's mounts, this helper's user
// namespace: nothing but the backend's /proc read), not traced, in its own
// AppArmor profile. It waits for this to look before it becomes lp ('G')
bool fromBackend(int fd)
{
    ucred cred{};
    socklen_t len = sizeof cred;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.uid != 0 || cred.pid <= 0) return false;
#ifndef SO_PEERPIDFD
#define SO_PEERPIDFD 77
#endif
    int pidfd = -1;
    len = sizeof pidfd;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERPIDFD, &pidfd, &len) != 0 || pidfd < 0) return false;
    bool ok = zirah_trust::runs_plainly_by_mounts(cred.pid, kBackend) && !zirah_trust::traced(cred.pid)
              && (!appArmorOn() || labelOf(cred.pid) == std::string(kLabel) + " (enforce)");
    // (still that process once it was looked at: it didn't end and leave its number to another)
    pollfd p{pidfd, POLLIN, 0};
    ok = ok && poll(&p, 1, 0) == 0;
    close(pidfd);
    return ok && send(fd, "G", 1, MSG_NOSIGNAL) == 1;
}

// The printer's address as cupsd says it (Get-Printer-Attributes): to take away only our own
std::string deviceOf(http_t *h, const std::string &name)
{
    ipp_t *req = ippNewRequest(IPP_OP_GET_PRINTER_ATTRIBUTES);
    ippAddString(req, IPP_TAG_OPERATION, IPP_TAG_URI, "printer-uri", nullptr, printerUri(name).c_str());
    ippAddString(req, IPP_TAG_OPERATION, IPP_TAG_NAME, "requesting-user-name", nullptr, "root");
    static const char *const want[] = {"device-uri"};
    ippAddStrings(req, IPP_TAG_OPERATION, IPP_TAG_KEYWORD, "requested-attributes", 1, nullptr, want);
    ipp_t *resp = cupsDoRequest(h, req, "/");
    std::string uri;
    if (ipp_attribute_t *a = resp ? ippFindAttribute(resp, "device-uri", IPP_TAG_URI) : nullptr)
        if (const char *v = ippGetString(a, 0, nullptr)) uri = v;
    ippDelete(resp);
    return uri;
}

// The printer as cupsd says it is now: to see that it's still the one made
zrp::QueueSeen queueNow(http_t *h, const std::string &name)
{
    zrp::QueueSeen q;
    ipp_t *req = ippNewRequest(IPP_OP_GET_PRINTER_ATTRIBUTES);
    ippAddString(req, IPP_TAG_OPERATION, IPP_TAG_URI, "printer-uri", nullptr, printerUri(name).c_str());
    ippAddString(req, IPP_TAG_OPERATION, IPP_TAG_NAME, "requesting-user-name", nullptr, "root");
    static const char *const want[] = {"device-uri", "printer-op-policy", "requesting-user-name-allowed", "printer-is-shared"};
    ippAddStrings(req, IPP_TAG_OPERATION, IPP_TAG_KEYWORD, "requested-attributes", 4, nullptr, want);
    ipp_t *resp = cupsDoRequest(h, req, "/");
    if (!resp) return q;
    const auto text = [&](const char *attr, int i) -> std::string {
        ipp_attribute_t *a = ippFindAttribute(resp, attr, IPP_TAG_ZERO);
        const char *v = a && i < ippGetCount(a) ? ippGetString(a, i, nullptr) : nullptr;
        return v ? v : "";
    };
    q.uri = text("device-uri", 0);
    q.policy = text("printer-op-policy", 0);
    if (ipp_attribute_t *a = ippFindAttribute(resp, "requesting-user-name-allowed", IPP_TAG_ZERO))
        for (int i = 0; i < ippGetCount(a) && i < 64; ++i) q.allowed.push_back(text("requesting-user-name-allowed", i));
    if (ipp_attribute_t *a = ippFindAttribute(resp, "printer-is-shared", IPP_TAG_BOOLEAN)) q.shared = ippGetBoolean(a, 0) ? 1 : 0;
    ippDelete(resp);
    return q;
}

enum class Job { Real, Refused, Changed };

// The job the backend says it brings ('J' {"job": n, …}, its first packet,
// read without taking it): one cupsd is printing now, on this printer, for
// this person, and not one brought before; and the printer still the one made
// (Changed: it isn't, and takes no more)
Job realJob(int job, const std::string &queue, const std::string &uri, const std::string &user, std::set<int> &seen)
{
    pollfd p{job, POLLIN, 0};
    if (poll(&p, 1, 5000) <= 0) return Job::Refused;
    char b[2048];
    const ssize_t n = recv(job, b, sizeof b - 1, MSG_PEEK | MSG_DONTWAIT);
    if (n < 2 || b[0] != 'J') return Job::Refused;
    b[n] = 0;
    const char *at = strstr(b + 1, "\"job\":");
    if (!at) return Job::Refused;
    char *end = nullptr;
    const long id = strtol(at + 6, &end, 10);
    if (id <= 0 || id > INT_MAX || end == at + 6 || seen.count(int(id))) return Job::Refused;
    http_t *h = cups();
    if (!h) return Job::Refused;
    ipp_t *req = ippNewRequest(IPP_OP_GET_JOB_ATTRIBUTES);
    ippAddString(req, IPP_TAG_OPERATION, IPP_TAG_URI, "printer-uri", nullptr, printerUri(queue).c_str());
    ippAddInteger(req, IPP_TAG_OPERATION, IPP_TAG_INTEGER, "job-id", int(id));
    ippAddString(req, IPP_TAG_OPERATION, IPP_TAG_NAME, "requesting-user-name", nullptr, "root");
    static const char *const want[] = {"job-printer-uri", "job-state", "job-originating-user-name"};
    ippAddStrings(req, IPP_TAG_OPERATION, IPP_TAG_KEYWORD, "requested-attributes", 3, nullptr, want);
    ipp_t *resp = cupsDoRequest(h, req, "/");
    if (!resp) {
        httpClose(h);
        return Job::Refused;
    }
    ipp_attribute_t *printer = ippFindAttribute(resp, "job-printer-uri", IPP_TAG_URI);
    ipp_attribute_t *state = ippFindAttribute(resp, "job-state", IPP_TAG_ENUM);
    ipp_attribute_t *owner = ippFindAttribute(resp, "job-originating-user-name", IPP_TAG_NAME);
    const char *puri = printer ? ippGetString(printer, 0, nullptr) : nullptr;
    const char *who = owner ? ippGetString(owner, 0, nullptr) : nullptr;
    const std::string tail = "/printers/" + queue;
    const size_t pl = puri ? strlen(puri) : 0;
    const bool ok = puri && pl >= tail.size() && !strcasecmp(puri + pl - tail.size(), tail.c_str()) && state
                    && ippGetInteger(state, 0) == IPP_JSTATE_PROCESSING && who && user == who;
    ippDelete(resp);
    if (!ok) {
        httpClose(h);
        return Job::Refused;
    }
    // The printer as it was made, still
    const char *changed = zrp::queueChanged(queueNow(h, queue), uri, user);
    httpClose(h);
    if (changed) {
        fprintf(stderr, "zirah-remote-printer: refused job %ld: %s's %s isn't as it was made (changed over IPP); the printer goes\n", id,
                queue.c_str(), changed);
        return Job::Changed;
    }
    if (seen.size() >= 4096) seen.erase(seen.begin());
    seen.insert(int(id));
    return Job::Real;
}

// One connection from the shell, on fd 0
int serve()
{
    const int shell = 0;
    if (!zirah_trust::peer_is_protected(shell, zirah_trust::protected_program::shell)) {
        say("refused: not the protected shell");
        return 1;
    }
    ucred cred{};
    socklen_t clen = sizeof cred;
    if (getsockopt(shell, SOL_SOCKET, SO_PEERCRED, &cred, &clen) != 0 || cred.uid == 0) return 1;
    const passwd *pw = getpwuid(cred.uid);
    const group *lpg = getgrnam("lp");
    if (!pw || !lpg) {
        say("no such account");
        return 1;
    }
    const std::string user = pw->pw_name;

    // Its ask
    pollfd p{shell, POLLIN, 0};
    if (poll(&p, 1, 30000) <= 0) return 1;
    char buf[2048];
    const ssize_t n = recv(shell, buf, sizeof buf - 1, 0);
    if (n <= 3 || strncmp(buf, "on ", 3) != 0) return 1;
    const std::string ask(buf + 3, size_t(n - 3));
    const std::string info = plainText(field(ask, "name"), 127);
    const std::string computer = plainText(field(ask, "computer"), 127);
    if (info.empty()) return 1;

    // Its socket, new, named with a token of its own (lp knows it: it's the
    // printer's address; what keeps lp out is that a job's backend connects
    // as root)
    unsigned char raw[8];
    if (getrandom(raw, sizeof raw, 0) != ssize_t(sizeof raw)) return 1;
    char token[17];
    for (int i = 0; i < 8; ++i) snprintf(token + 2 * i, 3, "%02x", raw[i]);
    const std::string uri = std::string(kScheme) + std::to_string(cred.uid) + "/" + token;
    const std::string path = socketOf(uri);
    // (held while the printer's there: --tidy leaves it alone)
    const int lockFd = open(lockOf(path).c_str(), O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (lockFd < 0 || flock(lockFd, LOCK_EX | LOCK_NB) != 0) {
        say("can't make its lock");
        sendTo(shell, "no {\"why\":\"socket\"}");
        return 1;
    }
    const auto unlock = [&] {
        unlink(lockOf(path).c_str());
        close(lockFd);
    };
    const int lsock = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof addr.sun_path, "%s", path.c_str());
    if (lsock < 0 || bind(lsock, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0 || chown(path.c_str(), 0, lpg->gr_gid) != 0
        || chmod(path.c_str(), 0660) != 0 || listen(lsock, 8) != 0) {
        say("can't make its socket");
        unlink(path.c_str());
        unlock();
        sendTo(shell, "no {\"why\":\"socket\"}");
        return 1;
    }

    // The printer: a name no other printer has (CUPS's names are the same
    // whatever their case), for this person only; one helper at a time, so
    // two don't pick the same, and never one that's there (Add-Modify would
    // change it)
    http_t *h = cups();
    const int names = h ? namesLock() : -1;
    std::set<std::string> taken;
    if (h)
        for (const Queue &q : queues(h)) {
            std::string low = q.name;
            for (char &c : low) c = char(tolower(static_cast<unsigned char>(c)));
            taken.insert(low);
        }
    const auto isTaken = [&](const std::string &n) {
        std::string low = n;
        for (char &c : low) c = char(tolower(static_cast<unsigned char>(c)));
        return taken.count(low) > 0;
    };
    const std::string base = queueName(computer.empty() ? info : computer);
    std::string name = base;
    for (int i = 2; isTaken(name) && i <= 99; ++i) name = base + "-" + std::to_string(i);
    if (!h || names < 0 || isTaken(name)) {
        if (h) httpClose(h);
        if (names >= 0) close(names);
        close(lsock);
        unlink(path.c_str());
        unlock();
        sendTo(shell, h ? "no {\"why\":\"name\"}" : "no {\"why\":\"cups\"}");
        return 1;
    }
    ipp_t *req = ippNewRequest(IPP_OP_CUPS_ADD_MODIFY_PRINTER);
    ippAddString(req, IPP_TAG_OPERATION, IPP_TAG_URI, "printer-uri", nullptr, printerUri(name).c_str());
    ippAddString(req, IPP_TAG_OPERATION, IPP_TAG_NAME, "requesting-user-name", nullptr, "root");
    ippAddString(req, IPP_TAG_PRINTER, IPP_TAG_URI, "device-uri", nullptr, uri.c_str());
    ippAddString(req, IPP_TAG_PRINTER, IPP_TAG_TEXT, "printer-info", nullptr, info.c_str());
    ippAddString(req, IPP_TAG_PRINTER, IPP_TAG_TEXT, "printer-location", nullptr, "Zirah Remote");
    ippAddBoolean(req, IPP_TAG_PRINTER, "printer-is-shared", 0);
    ippAddString(req, IPP_TAG_PRINTER, IPP_TAG_NAME, "printer-error-policy", nullptr, "abort-job");
    ippAddString(req, IPP_TAG_PRINTER, IPP_TAG_NAME, "requesting-user-name-allowed", nullptr, user.c_str());
    // (a job's owner is the account cupsd authenticated, never a name the job gives;
    // a cupsd without this policy refuses the printer)
    ippAddString(req, IPP_TAG_PRINTER, IPP_TAG_NAME, "printer-op-policy", nullptr, "authenticated");
    ippDelete(cupsDoFileRequest(h, req, "/admin/", kPpd));
    close(names);
    if (cupsLastError() > IPP_STATUS_OK_CONFLICTING) {
        fprintf(stderr, "zirah-remote-printer: cupsd refused the printer: %s\n", cupsLastErrorString());
        // (half made: taken away again, if it's ours)
        if (deviceOf(h, name) == uri) simple(h, IPP_OP_CUPS_DELETE_PRINTER, name);
        httpClose(h);
        close(lsock);
        unlink(path.c_str());
        unlock();
        sendTo(shell, "no {\"why\":\"cups\"}");
        return 1;
    }
    simple(h, IPP_OP_CUPS_ACCEPT_JOBS, name);
    simple(h, IPP_OP_RESUME_PRINTER, name);
    httpClose(h);
    fprintf(stderr, "zirah-remote-printer: %s for uid %u\n", name.c_str(), unsigned(cred.uid));
    sendTo(shell, "ready {\"queue\":" + quoted(name) + "}");

    // Jobs to the shell, until it goes
    std::set<int> seen;
    while (!g_stop) {
        pollfd fds[2] = {{shell, POLLIN, 0}, {lsock, POLLIN, 0}};
        const int r = poll(fds, 2, -1);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) break;
        if (fds[0].revents) {
            char b[64];
            const ssize_t got = recv(shell, b, sizeof b, MSG_DONTWAIT);
            if (got < 0 && (errno == EAGAIN || errno == EINTR)) continue;
            if (got <= 0 || (got >= 3 && !strncmp(b, "off", 3))) break;
        }
        if (fds[1].revents & (POLLERR | POLLHUP | POLLNVAL)) break;
        if (fds[1].revents & POLLIN) {
            const int job = accept4(lsock, nullptr, nullptr, SOCK_CLOEXEC);
            if (job < 0) continue;
            if (!fromBackend(job)) {
                say("refused a connection to the printer's socket: not its backend");
                close(job);
                continue;
            }
            const Job j = realJob(job, name, uri, user, seen);
            if (j == Job::Real && !sendTo(shell, "job {}", job)) {
                close(job);
                break;
            }
            if (j == Job::Refused) say("refused a job on the printer's socket: not one cupsd is printing there for this person");
            close(job);
            if (j == Job::Changed) break;
        }
    }

    // The printer goes with the connection (and the jobs still waiting); only
    // if it's still ours
    close(lsock);
    unlink(path.c_str());
    if (http_t *h2 = cups()) {
        if (deviceOf(h2, name) == uri) simple(h2, IPP_OP_CUPS_DELETE_PRINTER, name);
        httpClose(h2);
    }
    unlock();
    fprintf(stderr, "zirah-remote-printer: %s taken away\n", name.c_str());
    return 0;
}
}

int main(int argc, char **argv)
{
    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa{};
    sa.sa_handler = onSignal;
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGHUP, &sa, nullptr);
    umask(0077);
    if (argc == 2 && !strcmp(argv[1], "--tidy")) return tidy();
    if (argc != 1) {
        fprintf(stderr, "Usage: %s [--tidy]\n", argv[0]);
        return 2;
    }
    return serve();
}
