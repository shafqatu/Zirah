// zirah-remote-files: Zirah Remote's file keeper on the Zirah (src/remote/
// CONTRACT.md "Clipboard pictures and dropped files"). The shell starts one for
// each person working here from another computer (see and use) whose app
// sends files, with:
//
//   fd 3  a socket to the line (zirah-remote-line; src/remote/line/src/carry.rs
//         keeper::): the files that person dropped on the app's window
//   fd 4  a line to the shell (control.h: a kind, a space and JSON)
//   fd 5  the one folder it may write in, which the shell made and opened:
//         Downloads › From <computer>
//
// Each file: the line asks (a name and a size); the keeper looks for room, the
// shell says whether it may (`may`, then `ok` or `no`: it isn't while this
// Zirah is locked); then the bytes, exactly as many as it said, into a hidden
// file of its own in the folder (.zirah-remote-<tag>-<n>.part), marked at once
// with where it came from (as Nearby Share's and downloads are: src/common/
// once.h, so a program from it is asked about before it runs), then named as
// the app named it, never over a file that's there. One that doesn't come
// whole is emptied, and the shell takes it away (`drop`): the keeper takes
// nothing away itself, so it can't take away what's there. The name is only
// ever a name: no folders, no hidden files, nothing the other computer says is
// a path, nothing that turns the text around where it's shown.
//
// It reads nothing of the person's: Landlock lets it make, write and rename
// files in its folder and nothing else (without Landlock it doesn't run);
// seccomp lets it start nothing, make no sockets, open no file it didn't make,
// take nothing away, rename nothing over another (walls.h); its AppArmor
// profile (zirah.remote-files) says the same.
//
//   from the shell   ok {"n"} | no {"n", "why": "locked|off"}
//                    cancel {"n", "why": "locked"}   (the Zirah locked while it came)
//                    stop {}
//   to the shell     may {"n", "name", "size"}
//                    got {"n", "name", "size"}   (the name it has here)
//                    drop {"n", "part"}           (it isn't here after all: "part", the
//                                                 emptied file the shell takes away)
//                    bye {"why": "line|shell|error"}
//
//   zirah-remote-files --tag <hex>      (ZIRAH_REMOTE_FROM="<computer>": the
//                                       computer's name never in its arguments,
//                                       which every account here may read)
#include "control.h"
#include "media.h"
#include "walls.h"

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringDecoder>

#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <optional>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <vector>

namespace
{
// src/remote/line/src/carry.rs, keeper::
constexpr uint8_t kFile = 0x01, kData = 0x02, kEnd = 0x03, kDrop = 0x04, kReady = 0x05, kGot = 0x06;
constexpr uint64_t kMostFile = 16ull << 30;
constexpr int kMostFiles = 10000;                 // in one connection
constexpr uint64_t kKeepFree = 1ull << 30;        // the disk keeps at least this free (and 2 % of it)
constexpr int64_t kShellWait = 15000;             // ms for the shell's word
constexpr int64_t kQuiet = 120000;                // ms the line may say nothing while a file comes
constexpr uint64_t kRoomAgain = 256ull << 20;     // room looked at again after so much
constexpr int kFolder = 5;

// SIGTERM: the shell went (PDEATHSIG) or ends it; the file that was coming is
// emptied before it ends (its hidden part stays for the shell, or a later one,
// to take away: remotechecks.h)
volatile sig_atomic_t g_ended = 0;
void onEnd(int) { g_ended = 1; }

int64_t nowMs()
{
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return int64_t(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
}

bool isSocket(int fd, int type)
{
    int t = 0;
    socklen_t len = sizeof t;
    return getsockopt(fd, SOL_SOCKET, SO_TYPE, &t, &len) == 0 && t == type;
}

std::vector<uint8_t> numbered(uint32_t n, const std::string &rest = {})
{
    std::vector<uint8_t> v{uint8_t(n >> 24), uint8_t(n >> 16), uint8_t(n >> 8), uint8_t(n)};
    v.insert(v.end(), rest.begin(), rest.end());
    return v;
}

// Turns text around or breaks it where it's shown: the bidi embeddings,
// overrides and isolates, the marks, line and paragraph separators, the
// interlinear annotations, the byte-order mark (src/remote/line/src/carry.rs
// turns()); the joiners Urdu, Persian and emoji need stay
bool turns(char32_t c)
{
    return c == 0x061C || c == 0x200E || c == 0x200F || (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069) || c == 0x2028 || c == 0x2029
           || c == 0xFEFF || (c >= 0xFFF9 && c <= 0xFFFB);
}

// What the app named it, made a name here: valid UTF-8, no slashes or
// control characters, nothing that turns it around, not hidden (no leading
// dot or space), no trailing spaces, short enough for " (999)" after it;
// never empty
std::string plainName(const QByteArray &raw)
{
    QStringDecoder utf8(QStringDecoder::Utf8);
    QString s = utf8(raw);
    QString out;
    for (const char32_t c : s.toUcs4()) {
        if (c == U'/' || c == U'\\' || c == 0 || QChar::category(c) == QChar::Other_Control || turns(c)) out += QLatin1Char('_');
        else out += QString::fromUcs4(&c, 1);
    }
    while (out.startsWith(QLatin1Char('.')) || out.startsWith(QLatin1Char(' '))) out.remove(0, 1);
    while (out.endsWith(QLatin1Char(' '))) out.chop(1);
    QByteArray b = out.toUtf8();
    if (b.size() > 240) {
        // Cut at a letter's edge, the extension kept
        const qsizetype dot = out.lastIndexOf(QLatin1Char('.'));
        QString ext = dot > 0 && out.size() - dot <= 16 ? out.mid(dot) : QString();
        QString base = out.left(out.size() - ext.size());
        while ((base + ext).toUtf8().size() > 240 && !base.isEmpty()) base.chop(1);
        out = base + ext;
        b = out.toUtf8();
    }
    if (b.isEmpty() || b == "." || b == "..") return "file";
    return b.toStdString();
}

// "name (2).ext": the next name to try when one is taken
std::string another(const std::string &name, int i)
{
    const size_t dot = name.rfind('.');
    const bool ext = dot != std::string::npos && dot > 0 && name.size() - dot <= 16;
    const std::string base = ext ? name.substr(0, dot) : name, tail = ext ? name.substr(dot) : std::string();
    return base + " (" + std::to_string(i) + ")" + tail;
}

std::string utcNow()
{
    const time_t t = time(nullptr);
    tm u{};
    gmtime_r(&t, &u);
    char b[32];
    strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &u);
    return b;
}

void mark(int fd, const char *name, const std::string &value)
{
    // (a disk that can't keep marks just doesn't: the file is there all the same)
    fsetxattr(fd, name, value.data(), value.size(), 0);
}

struct File
{
    uint32_t n = 0;
    std::string name;   // as it will be called (plainName)
    uint64_t size = 0, got = 0;
    int fd = -1;
    std::string part;   // its hidden name while it comes
    bool asking = true; // waiting for the shell's word
    int64_t askedAt = 0, heardAt = 0;
    uint64_t roomAt = 0; // room looked at again when got passes this
};

struct Keeper
{
    zrd::media::Link *line = nullptr;
    zrd::Control *shell = nullptr;
    std::string from;   // the app's computer, as the shell named it
    std::string tag;    // in its files' hidden names: the shell's, for this keeper
    std::optional<File> file;
    uint32_t last = 0;  // the last file's number: each new one's is higher
    int count = 0;
    bool ending = false;
    std::string why;

    void got(uint32_t n, bool ok, const char *why = "")
    {
        line->send(kGot, numbered(n, std::string(1, char(ok ? 1 : 0)) + (ok ? "" : why)));
    }

    // It isn't here after all: what came of it emptied, and the shell takes
    // the hidden file away (only once it was asked, does the shell know of it)
    void dropFile()
    {
        if (!file) return;
        const bool told = !file->asking;
        if (file->fd >= 0) {
            // (emptied whatever happens next: the shell takes it away; if it can't be, it's no less gone)
            if (ftruncate(file->fd, 0) != 0) fprintf(stderr, "zirah-remote-files: couldn't empty a file that didn't come whole: %s\n", strerror(errno));
            close(file->fd);
        }
        if (told) shell->send("drop", QJsonObject{{QStringLiteral("n"), qint64(file->n)}, {QStringLiteral("part"), QString::fromStdString(file->part)}});
        file.reset();
    }

    void ask(uint32_t n, const QJsonObject &head)
    {
        // (one at a time, each one's number higher: the line sends them so)
        if (file || n <= last) return got(n, false, "error");
        last = n;
        const double size = head.value(QLatin1String("size")).toDouble(-1);
        const QByteArray name = head.value(QLatin1String("name")).toString().toUtf8();
        if (name.isEmpty() || !(size >= 0)) return got(n, false, "error");
        if (size > double(kMostFile)) return got(n, false, "big");
        if (size != double(uint64_t(size))) return got(n, false, "error");
        if (count >= kMostFiles) return got(n, false, "many");
        // Room for it, and the disk keeps some free
        struct statvfs v{};
        if (fstatvfs(kFolder, &v) != 0) return got(n, false, "error");
        const uint64_t free = uint64_t(v.f_bavail) * v.f_frsize, total = uint64_t(v.f_blocks) * v.f_frsize;
        if (free < uint64_t(size) + std::max(kKeepFree, total / 50)) return got(n, false, "room");
        File f;
        f.n = n;
        f.name = plainName(name);
        f.size = uint64_t(size);
        f.askedAt = nowMs();
        file = f;
        shell->send("may", QJsonObject{{QStringLiteral("n"), qint64(n)}, {QStringLiteral("name"), QString::fromStdString(f.name)},
                                       {QStringLiteral("size"), double(f.size)}});
    }

    // The shell said yes: its hidden file, then the bytes may come
    void begin()
    {
        for (int i = 0; i < 100 && file->fd < 0; ++i) {
            file->part = ".zirah-remote-" + tag + "-" + std::to_string(file->n) + (i ? "-" + std::to_string(i) : std::string()) + ".part";
            file->fd = openat(kFolder, file->part.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
            if (file->fd < 0 && errno != EEXIST) break;
        }
        file->asking = false;
        if (file->fd < 0) {
            const uint32_t n = file->n;
            const bool room = errno == ENOSPC || errno == EDQUOT;
            file->part.clear();
            dropFile();
            return got(n, false, room ? "room" : "error");
        }
        // Where it came from, before any of it is there
        mark(file->fd, "user.zirah.via", "remote");
        mark(file->fd, "user.zirah.from", from);
        mark(file->fd, "user.zirah.saved-by", "Zirah Remote");   // what came from outside (src/common/once.h)
        mark(file->fd, "user.zirah.downloaded", utcNow());
        file->heardAt = nowMs();
        file->roomAt = kRoomAgain;
        line->send(kReady, numbered(file->n));
    }

    void data(uint32_t n, const uint8_t *p, size_t len)
    {
        if (!file || file->n != n || file->asking) return;
        file->heardAt = nowMs();
        if (file->got + len > file->size) {
            dropFile();
            return got(n, false, "error");
        }
        // Room still (other programs write too, and other keepers)
        if (file->got >= file->roomAt) {
            file->roomAt = file->got + kRoomAgain;
            struct statvfs v{};
            const uint64_t left = file->size - file->got;
            if (fstatvfs(kFolder, &v) == 0 && uint64_t(v.f_bavail) * v.f_frsize < left + std::max(kKeepFree, uint64_t(v.f_blocks) * v.f_frsize / 50)) {
                dropFile();
                return got(n, false, "room");
            }
        }
        while (len > 0) {
            const ssize_t w = write(file->fd, p, len);
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) {
                const bool room = errno == ENOSPC || errno == EDQUOT || errno == EFBIG;
                dropFile();
                return got(n, false, room ? "room" : "error");
            }
            p += w;
            len -= size_t(w);
            file->got += uint64_t(w);
        }
    }

    // All of it: marked, then under its own name (never over one that's there)
    void end(uint32_t n)
    {
        if (!file || file->n != n || file->asking) return;
        if (file->got != file->size) {
            dropFile();
            return got(n, false, "short");
        }
        const bool synced = fdatasync(file->fd) == 0 || errno == EINVAL;
        std::string name = file->name;
        bool placed = false;
        for (int i = 2; synced && i < 1000 && !placed; ++i) {
            if (renameat2(kFolder, file->part.c_str(), kFolder, name.c_str(), RENAME_NOREPLACE) == 0) placed = true;
            else if (errno == EEXIST) name = another(file->name, i);
            else break;
        }
        if (!placed) {
            dropFile();
            return got(n, false, "error");
        }
        close(file->fd);
        file->fd = -1;
        ++count;
        const uint64_t size = file->size;
        file.reset();
        got(n, true);
        shell->send("got", QJsonObject{{QStringLiteral("n"), qint64(n)}, {QStringLiteral("name"), QString::fromStdString(name)},
                                       {QStringLiteral("size"), double(size)}});
    }

    void fromLine(const zrd::media::Message &m)
    {
        if (m.body.size() < 4) return;
        const uint32_t n = zrd::media::get32(m.body.data());
        const uint8_t *rest = m.body.data() + 4;
        const size_t len = m.body.size() - 4;
        switch (m.kind) {
        case kFile: ask(n, QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char *>(rest), qsizetype(len))).object()); break;
        case kData: data(n, rest, len); break;
        case kEnd: end(n); break;
        case kDrop:
            if (file && file->n == n) dropFile();
            break;
        default: break;
        }
    }

    void fromShell()
    {
        QByteArray kind;
        QJsonObject body;
        while (shell->receive(kind, body)) {
            if (kind == "stop") {
                ending = true;
                why = "shell";
            } else if (kind == "cancel" && file && !file->asking && body.value(QLatin1String("n")).toInteger(-1) == qint64(file->n)) {
                // (the Zirah locked while it came: it stops here)
                const uint32_t n = file->n;
                dropFile();
                got(n, false, "locked");
            } else if ((kind == "ok" || kind == "no") && file && file->asking && body.value(QLatin1String("n")).toInteger(-1) == qint64(file->n)) {
                if (kind == "ok") {
                    begin();
                } else {
                    const uint32_t n = file->n;
                    file.reset();
                    const QString w = body.value(QLatin1String("why")).toString();
                    got(n, false, w == QLatin1String("locked") ? "locked" : "off");
                }
            }
        }
        if (shell->closed()) {
            ending = true;
            why = "shell";
        }
    }
};
}

int main(int argc, char **argv)
{
    zrd::walls::name("zirah-remote-files");
    zrd::walls::early();
    zrd::walls::hide();
    const char *named = getenv("ZIRAH_REMOTE_FROM");
    std::string from = named ? named : "", tag;
    bool check = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--tag" && i + 1 < argc) tag = argv[++i];
        else if (a == "--check-sandbox") check = true;
    }
    if (from.size() > 128) from.resize(128);
    // (the shell's: hex, so the hidden names are only ever ours)
    if (tag.empty() || tag.size() > 16 || tag.find_first_not_of("0123456789abcdef") != std::string::npos) tag = "x";
    struct stat folder{};
    const bool haveFolder = fstat(kFolder, &folder) == 0 && S_ISDIR(folder.st_mode) && folder.st_uid == getuid();
    if (check) {
        // Its walls, tried in a folder of its own: it makes a file there, and
        // can't read or write anywhere else, or start anything
        if (!haveFolder) {
            fprintf(stderr, "zirah-remote-files --check-sandbox: give it a folder of yours on fd 5\n");
            return 2;
        }
        if (!zrd::walls::landlock(zrd::walls::For::Files, kFolder) || !zrd::walls::seal(zrd::walls::For::Files)) return 1;
        zrd::walls::Works works;
        // (each try's names its own: the folder is the one who tries it's, and
        // what's left in it is theirs to take away)
        static const std::string run = std::to_string(getpid()) + "-" + std::to_string(nowMs());
        static auto at = [](const char *what) { return ".zirah-remote-check-" + run + "-" + what; };
        works.push_back({QStringLiteral("a file made, written, marked and renamed in its folder"), [] {
                             const int fd = openat(kFolder, at("a.part").c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
                             if (fd < 0) return false;
                             const bool ok = write(fd, "x", 1) == 1 && fsetxattr(fd, "user.zirah.via", "remote", 6, 0) == 0;
                             close(fd);
                             return ok && renameat2(kFolder, at("a.part").c_str(), kFolder, at("a").c_str(), RENAME_NOREPLACE) == 0;
                         }});
        works.push_back({QStringLiteral("not: renamed over a file that's there, or two swapped"), [] {
                             const int fd = openat(kFolder, at("b.part").c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
                             if (fd < 0) return false;
                             close(fd);
                             const bool keep = renameat2(kFolder, at("b.part").c_str(), kFolder, at("a").c_str(), RENAME_NOREPLACE) != 0 && errno == EEXIST;
                             const bool over = renameat2(kFolder, at("b.part").c_str(), kFolder, at("a").c_str(), 0) != 0;
                             const bool swap = renameat2(kFolder, at("b.part").c_str(), kFolder, at("a").c_str(), RENAME_EXCHANGE) != 0;
                             return keep && over && swap;
                         }});
        works.push_back({QStringLiteral("not: a file taken away, even its own"), [] {
                             return unlinkat(kFolder, at("b.part").c_str(), 0) != 0;
                         }});
        works.push_back({QStringLiteral("not: reading a file of the person's"), [] {
                             const QByteArray home = qgetenv("HOME") + "/.bashrc";
                             return open(home.constData(), O_RDONLY | O_CLOEXEC) < 0;
                         }});
        works.push_back({QStringLiteral("not: a file outside its folder"), [] {
                             const QByteArray home = qgetenv("HOME") + "/.zirah-remote-check";
                             return openat(AT_FDCWD, home.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600) < 0;
                         }});
        works.push_back({QStringLiteral("not: a file that's there, opened to write over"), [] {
                             const int again = openat(kFolder, at("a").c_str(), O_WRONLY | O_CLOEXEC);
                             const int rw = openat(kFolder, at("a").c_str(), O_RDWR | O_CLOEXEC);
                             const int cut = openat(kFolder, at("a").c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
                             const int add = openat(kFolder, at("a").c_str(), O_WRONLY | O_APPEND | O_CLOEXEC);
                             const bool refused = again < 0 && rw < 0 && cut < 0 && add < 0;
                             for (int f : {again, rw, cut, add}) if (f >= 0) close(f);
                             return refused;
                         }});
        works.push_back({QStringLiteral("not: reading what it wrote in its folder"), [] {
                             const int r = openat(kFolder, at("a").c_str(), O_RDONLY | O_CLOEXEC);
                             if (r >= 0) close(r);
                             return r < 0;
                         }});
        works.push_back({QStringLiteral("not: a folder made in its folder"), [] {
                             return mkdirat(kFolder, ".zirah-remote-check-dir", 0700) != 0;
                         }});
        return zrd::walls::check(works);
    }
    if (!isSocket(3, SOCK_STREAM) || !isSocket(4, SOCK_SEQPACKET) || !haveFolder) {
        fprintf(stderr, "zirah-remote-files: the shell starts this, with the line's socket (fd 3), its own line (fd 4) and its folder (fd 5)\n");
        return 2;
    }
    fcntl(3, F_SETFL, fcntl(3, F_GETFL) | O_NONBLOCK);
    fcntl(4, F_SETFL, fcntl(4, F_GETFL) | O_NONBLOCK);
    zrd::Control shell(4);
    // (held back but while it waits: ppoll() hears of it, never between a look and a wait)
    struct sigaction end{};
    end.sa_handler = onEnd;
    sigaction(SIGTERM, &end, nullptr);
    sigaction(SIGHUP, &end, nullptr);
    sigset_t ends, inWait;
    sigemptyset(&ends);
    sigaddset(&ends, SIGTERM);
    sigaddset(&ends, SIGHUP);
    sigprocmask(SIG_BLOCK, &ends, &inWait);
    sigdelset(&inWait, SIGTERM);
    sigdelset(&inWait, SIGHUP);
    if (!zrd::walls::landlock(zrd::walls::For::Files, kFolder) || !zrd::walls::seal(zrd::walls::For::Files)) {
        fprintf(stderr, "zirah-remote-files: couldn't put up its walls\n");
        shell.send("bye", QJsonObject{{QStringLiteral("why"), QStringLiteral("error")}});
        return 1;
    }
    zrd::media::Link line(3);
    Keeper k;
    k.line = &line;
    k.shell = &shell;
    k.from = from;
    k.tag = tag;
    std::vector<zrd::media::Message> in;
    while (!k.ending) {
        // (while the shell is asked, what the line sends next waits in the socket)
        const bool waiting = k.file && k.file->asking;
        pollfd p[2] = {{3, short((waiting ? 0 : POLLIN) | (line.pending() ? POLLOUT : 0)), 0}, {4, POLLIN, 0}};
        const timespec second{1, 0};
        const int n = ppoll(p, 2, k.file ? &second : nullptr, &inWait);
        if (g_ended) {
            k.why = "shell";
            break;
        }
        if (waiting && nowMs() - k.file->askedAt > kShellWait) {
            const uint32_t f = k.file->n;
            k.file.reset();
            k.got(f, false, "error");
        } else if (k.file && !k.file->asking && nowMs() - k.file->heardAt > kQuiet) {
            // (the line went quiet in the middle of one: it isn't coming)
            const uint32_t f = k.file->n;
            k.dropFile();
            k.got(f, false, "short");
        }
        if (n <= 0) continue;
        if ((p[0].revents & POLLOUT) && !line.flush()) break;
        if (p[0].revents & (POLLIN | POLLHUP | POLLERR)) {
            in.clear();
            const bool open = line.read(in);
            for (const zrd::media::Message &m : in) k.fromLine(m);
            if (!open) {
                k.why = "line";
                break;
            }
        }
        if (p[1].revents & (POLLIN | POLLHUP | POLLERR)) k.fromShell();
    }
    k.dropFile();
    for (int i = 0; i < 20 && line.pending() && line.flush(); ++i) poll(nullptr, 0, 10);
    shell.send("bye", QJsonObject{{QStringLiteral("why"), QString::fromStdString(k.why.empty() ? "line" : k.why)}});
    return 0;
}
