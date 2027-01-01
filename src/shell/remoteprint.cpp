#include "remoteprint.h"
#include "remoteparts.h"
#include "notifications.h"
#include "remotechecks.h"
#include "remotefiles.h"
#include "typing.h"

#include "trust.hpp"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QDBusConnectionInterface>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPointer>
#include <QSocketNotifier>
#include <QTimer>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#include <cerrno>
#include <climits>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <unistd.h>

namespace
{
const char kHelper[] = "/run/zirah-remote-printer.sock";
const char kFiles[] = "/usr/bin/zirah-files";

// carry::back (src/remote/line/src/carry.rs)
constexpr uint8_t kStart = 0x01, kData = 0x02, kEnd = 0x03, kDrop = 0x04, kGot = 0x06;
constexpr size_t kPiece = 256 * 1024;
constexpr qint64 kMostPrint = qint64(1) << 30;   // carry::MOST_PRINT
constexpr qint64 kMostFile = qint64(16) << 30;   // carry::MOST_FILE
constexpr int kMostFiles = 1000;                  // at once, and waiting
constexpr int kMostJobs = 16;                     // print jobs waiting
// How long a file sent (Send to) may wait at the app: for the person's Accept
// before any of it is read, for room for each piece meanwhile, and for the
// word after its end. carry::back::SEND_WAIT, the same (a test there reads
// this line); pages wait 5 minutes for room for a piece, as before
constexpr qint64 kSendWaitMs = 600000;
constexpr qint64 kPrintPieceMs = 300000;

int64_t nowMs()
{
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return int64_t(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
}

QByteArray frame(uint8_t kind, uint32_t n, const char *data, size_t len)
{
    QByteArray m;
    m.reserve(int(9 + len));
    const uint32_t total = uint32_t(5 + len);   // the kind, the number, the bytes
    const char head[9] = {char(total >> 24), char(total >> 16), char(total >> 8), char(total), char(kind),
                          char(n >> 24), char(n >> 16), char(n >> 8), char(n)};
    m.append(head, 9);
    if (len) m.append(data, int(len));
    return m;
}

// The backend's word back: 'R' and JSON {"ok", "why"}
void answerBackend(int fd, bool ok, const QString &why)
{
    if (fd < 0) return;
    const QByteArray m = "R" + QJsonDocument(ok ? QJsonObject{{"ok", true}} : QJsonObject{{"ok", false}, {"why", why}}).toJson(QJsonDocument::Compact);
    ::send(fd, m.constData(), size_t(m.size()), MSG_NOSIGNAL | MSG_DONTWAIT);
}
}

// ---- the courier: one thread a connection --------------------------------------------

class Courier
{
public:
    struct Item {
        bool print = false;
        int fd = -1;            // the backend's connection (print)
        QByteArray path;        // the file (send), opened only when it's its turn
        dev_t dev = 0;          // …and the file it was when it was asked for
        ino_t ino = 0;
        QByteArray name;        // the file's name (send), UTF-8
        qint64 size = 0;        // its size (send)
        quint64 batch = 0;
    };

    Courier(const QString &id, int out, const QString &user) : m_id(id), m_out(out), m_user(user) {}
    ~Courier()
    {
        for (const Item &i : m_queue)
            if (i.fd >= 0) ::close(i.fd);
        if (m_out >= 0) ::close(m_out);
    }

    void begin(std::shared_ptr<Courier> self)
    {
        std::thread([self] { self->run(); }).detach();
    }
    bool add(Item i)
    {
        std::lock_guard<std::mutex> g(m_m);
        int jobs = 0, files = 0;
        for (const Item &q : m_queue) (q.print ? jobs : files)++;
        if (m_stop || isOff(i.print) || (i.print ? jobs >= kMostJobs : files >= kMostFiles)) return false;
        m_queue.push_back(i);
        m_cv.notify_one();
        return true;
    }
    int waiting(bool print)
    {
        std::lock_guard<std::mutex> g(m_m);
        int n = 0;
        for (const Item &q : m_queue) n += q.print == print;
        return n;
    }
    void stop()
    {
        std::lock_guard<std::mutex> g(m_m);
        m_stop = true;
        m_cv.notify_one();
    }
    // Both parts turned off by the rules, the connection still there: one
    // sent whole still waits for the app's word (and one said "off" for a
    // late one), so the company's log hears if it got there; then it ends
    void stopAfterWords()
    {
        std::lock_guard<std::mutex> g(m_m);
        m_closing = true;
        m_cv.notify_one();
    }
    // The Zirah's rules turned printing (or Send to) off: what's waiting of
    // it never goes, and the one going stops between its pieces, or while it
    // waits on the line (each "off")
    void turnOff(bool print)
    {
        std::deque<Item> gone;
        {
            std::lock_guard<std::mutex> g(m_m);
            (print ? m_noPrint : m_noSend) = true;
            for (auto i = m_queue.begin(); i != m_queue.end();) {
                if (i->print == print) {
                    gone.push_back(*i);
                    i = m_queue.erase(i);
                } else {
                    ++i;
                }
            }
        }
        for (Item &i : gone) {
            if (i.print) answerBackend(i.fd, false, QStringLiteral("off"));
            RemotePrint::Result r;
            r.print = i.print;
            r.why = QStringLiteral("off");
            r.name = QString::fromUtf8(i.name);
            r.batch = i.batch;
            post(r);
            if (i.fd >= 0) ::close(i.fd);
        }
    }
    std::atomic<bool> locked{false};
    std::atomic<bool> busy{false};

private:
    void run();
    void carry(Item &it);
    bool put(const QByteArray &m, int64_t until);
    void readWords();
    // The line's word on n, once it came; until then false
    bool word(uint32_t n, bool *ok, std::string *why)
    {
        auto f = m_words.find(n);
        if (f == m_words.end()) return false;
        *ok = f->second.first;
        *why = f->second.second;
        m_words.erase(f);
        return true;
    }
    bool stopping()
    {
        std::lock_guard<std::mutex> g(m_m);
        return m_stop;
    }
    bool isOff(bool print) const { return print ? m_noPrint.load() : m_noSend.load(); }
    // Why the one going can't go on: the connection ends, or its part was turned off
    bool cut() { return stopping() || (m_going >= 0 && isOff(m_going == 1)); }
    QString whyCut(const char *otherwise) { return QString::fromLatin1(stopping() ? "gone" : m_going >= 0 && isOff(m_going == 1) ? "off" : otherwise); }
    void post(const RemotePrint::Result &r)
    {
        const QString id = m_id;
        QMetaObject::invokeMethod(RemotePrint::instance(), [id, r] { RemotePrint::instance()->done(id, r); }, Qt::QueuedConnection);
    }

    const QString m_id;
    int m_out;
    const QString m_user;   // this account's name (the jobs must be its own)
    std::mutex m_m;
    std::condition_variable m_cv;
    std::deque<Item> m_queue;
    bool m_stop = false;
    bool m_closing = false;   // stopAfterWords()
    std::atomic<bool> m_noPrint{false}, m_noSend{false};
    std::atomic<int> m_going{-1};   // what's going: 1 pages, 0 a file, -1 nothing
    uint32_t m_next = 0;
    QByteArray m_in;
    std::map<uint32_t, std::pair<bool, std::string>> m_words;
    remoteparts::AfterOff<RemotePrint::Result> m_afterOff;
};

void Courier::run()
{
    for (;;) {
        Item it;
        {
            std::unique_lock<std::mutex> g(m_m);
            // (meanwhile, a word on one said "off" after it all went is read as it comes)
            while (!m_stop && m_queue.empty()) {
                if (m_afterOff.empty()) {
                    if (m_closing) break;
                    m_cv.wait(g);
                } else if (m_cv.wait_for(g, std::chrono::seconds(1)) == std::cv_status::timeout) {
                    g.unlock();
                    pollfd p{m_out, POLLIN, 0};
                    if (::poll(&p, 1, 0) > 0 && (p.revents & POLLIN)) readWords();
                    m_afterOff.expire(nowMs());
                    g.lock();
                }
            }
            if (m_stop || m_queue.empty()) break;
            it = m_queue.front();
            m_queue.pop_front();
        }
        busy = true;
        m_going = it.print ? 1 : 0;
        carry(it);
        m_going = -1;
        busy = false;
        if (it.fd >= 0) ::close(it.fd);
    }
    // (what was still waiting: never went)
    std::deque<Item> left;
    {
        std::lock_guard<std::mutex> g(m_m);
        left.swap(m_queue);
    }
    for (Item &i : left) {
        if (i.print) answerBackend(i.fd, false, QStringLiteral("gone"));
        RemotePrint::Result r;
        r.print = i.print;
        r.why = QStringLiteral("gone");
        r.name = QString::fromUtf8(i.name);
        r.batch = i.batch;
        post(r);
        if (i.fd >= 0) ::close(i.fd);
        i.fd = -1;
    }
}

// The line's words (GOT n ok why), as they come
void Courier::readWords()
{
    char buf[4096];
    for (;;) {
        const ssize_t n = ::recv(m_out, buf, sizeof buf, MSG_DONTWAIT);
        if (n <= 0) break;
        m_in.append(buf, int(n));
        if (m_in.size() > 65536) m_in.clear();   // (never this much from the line)
    }
    while (m_in.size() >= 5) {
        const uint32_t len = (uint32_t(uint8_t(m_in[0])) << 24) | (uint32_t(uint8_t(m_in[1])) << 16) | (uint32_t(uint8_t(m_in[2])) << 8) | uint8_t(m_in[3]);
        if (len == 0 || len > 1024) {
            m_in.clear();
            break;
        }
        if (uint32_t(m_in.size()) < 4 + len) break;
        const uint8_t kind = uint8_t(m_in[4]);
        const QByteArray body = m_in.mid(5, int(len) - 1);
        m_in.remove(0, int(4 + len));
        if (kind != kGot || body.size() < 5) continue;
        const uint32_t n = (uint32_t(uint8_t(body[0])) << 24) | (uint32_t(uint8_t(body[1])) << 16) | (uint32_t(uint8_t(body[2])) << 8) | uint8_t(body[3]);
        // (one said "off" for after all of it went: the app had it whole after all)
        bool known = false;
        RemotePrint::Result late;
        if (m_afterOff.word(n, body[4] == 1, &late, &known)) {
            late.ok = true;
            late.why = QStringLiteral("late");
            post(late);
        }
        if (known) continue;
        if (m_words.size() < 64) m_words[n] = {body[4] == 1, body.mid(5, 16).toStdString()};
    }
}

// A whole message to the line; it may take a while (the line paces what goes
// to the app): false when it doesn't go by `until`, the line went, or the
// connection ends
bool Courier::put(const QByteArray &m, int64_t until)
{
    qsizetype at = 0;
    while (at < m.size()) {
        const ssize_t n = ::send(m_out, m.constData() + at, size_t(m.size() - at), MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n > 0) {
            at += n;
            continue;
        }
        if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) return false;
        if (cut() || nowMs() > until) return false;
        pollfd p{m_out, POLLOUT | POLLIN, 0};
        ::poll(&p, 1, 500);
        if (p.revents & POLLIN) readWords();
        if (p.revents & (POLLHUP | POLLERR)) return false;
    }
    return true;
}

void Courier::carry(Item &it)
{
    RemotePrint::Result r;
    r.print = it.print;
    r.name = QString::fromUtf8(it.name);
    r.batch = it.batch;
    auto finish = [&](bool ok, const QString &why) {
        r.ok = ok;
        r.why = why;
        if (it.print) answerBackend(it.fd, ok, why);
        post(r);
    };
    if (locked) return finish(false, QStringLiteral("locked"));
    if (isOff(it.print)) return finish(false, QStringLiteral("off"));
    const uint32_t n = ++m_next;
    // (words on earlier ones are waited for no longer)
    m_words.clear();

    QJsonObject head;
    if (it.print) {
        // The backend's first word: the job ('J' and JSON), within 10 s
        pollfd p{it.fd, POLLIN, 0};
        char buf[2048];
        const ssize_t got = ::poll(&p, 1, 10000) > 0 ? ::recv(it.fd, buf, sizeof buf, 0) : -1;
        if (got <= 1 || buf[0] != 'J') return finish(false, QStringLiteral("error"));
        const QJsonObject job = QJsonDocument::fromJson(QByteArray(buf + 1, int(got - 1))).object();
        if (m_user.isEmpty() || job.value(QLatin1String("user")).toString() != m_user) return finish(false, QStringLiteral("error"));
        r.name = job.value(QLatin1String("title")).toString().left(255);
        head = QJsonObject{{"what", "print"}, {"title", r.name}, {"copies", qBound(1, job.value(QLatin1String("copies")).toInt(1), 999)}};
    } else {
        // The file asked for, and still that very one (its device and inode):
        // the person's own, regular, opened only now (never a device or a pipe
        // put in its place: O_PATH opens nothing, and it's read only after),
        // looked up as an ordinary path (never one of /proc's links to the
        // shell's own files: remotechecks.h)
        const int at = zirah::remote::openPlainly(it.path.constData());
        struct stat st{};
        if (at < 0 || zirah::remote::sendWhy(at, ::getuid(), LLONG_MAX, &st) || st.st_dev != it.dev || st.st_ino != it.ino) {
            if (at >= 0) ::close(at);
            return finish(false, QStringLiteral("unreadable"));
        }
        it.fd = ::open(QByteArray("/proc/self/fd/" + QByteArray::number(at)).constData(), O_RDONLY | O_CLOEXEC | O_NOCTTY);
        ::close(at);
        struct stat again{};
        if (it.fd < 0 || ::fstat(it.fd, &again) != 0 || again.st_dev != it.dev || again.st_ino != it.ino)
            return finish(false, QStringLiteral("unreadable"));
        if (again.st_size > kMostFile) return finish(false, QStringLiteral("big"));
        it.size = again.st_size;
        head = QJsonObject{{"what", "send"}, {"name", r.name}, {"size", it.size}};
    }
    const QByteArray start = QJsonDocument(head).toJson(QJsonDocument::Compact);
    if (!put(frame(kStart, n, start.constData(), size_t(start.size())), nowMs() + 30000)) return finish(false, whyCut("error"));

    auto dropped = [&](const QString &why) {
        put(frame(kDrop, n, nullptr, 0), nowMs() + 5000);
        finish(false, why);
    };
    // Its bytes, as they come; the line's no meanwhile ends it
    QByteArray piece(int(kPiece), Qt::Uninitialized);
    qint64 sent = 0;
    bool first = true;
    remoteparts::PageCount pages;
    for (;;) {
        if (cut()) return dropped(whyCut("gone"));
        if (locked) return dropped(QStringLiteral("locked"));
        bool ok = false;
        std::string why;
        readWords();
        if (word(n, &ok, &why)) return finish(ok, QString::fromStdString(why));
        ssize_t got = 0;
        if (it.print) {
            pollfd p[2] = {{it.fd, POLLIN, 0}, {m_out, POLLIN, 0}};
            if (::poll(p, 2, 500) <= 0) continue;
            if (p[1].revents & POLLIN) readWords();
            if (!(p[0].revents & (POLLIN | POLLHUP))) continue;
            got = ::recv(it.fd, piece.data(), size_t(piece.size()), MSG_DONTWAIT);
            if (got < 0 && (errno == EAGAIN || errno == EINTR)) continue;
            // (cupsd ended the backend: the job was cancelled)
            if (got <= 0) return dropped(QStringLiteral("cancelled"));
            if (piece[0] == 'E') break;
            if (piece[0] != 'D' || got == 1) continue;
            // A PDF, nothing else, and not too big
            if (first && (got < 6 || memcmp(piece.constData() + 1, "%PDF-", 5) != 0)) return dropped(QStringLiteral("error"));
            first = false;
            sent += got - 1;
            pages.add(piece.constData() + 1, got - 1);
            if (sent > kMostPrint) return dropped(QStringLiteral("big"));
            if (!put(frame(kData, n, piece.constData() + 1, size_t(got - 1)), nowMs() + kPrintPieceMs)) return dropped(whyCut("error"));
        } else {
            if (sent >= it.size) break;
            got = ::read(it.fd, piece.data(), size_t(qMin<qint64>(piece.size(), it.size - sent)));
            if (got < 0 && errno == EINTR) continue;
            if (got < 0) return dropped(QStringLiteral("unreadable"));
            // (it got shorter while it went)
            if (got == 0) return dropped(QStringLiteral("short"));
            sent += got;
            // (Send to: the app reads none of it until the person accepts it)
            if (!put(frame(kData, n, piece.constData(), size_t(got)), nowMs() + kSendWaitMs)) return dropped(whyCut("error"));
        }
    }
    r.bytes = sent;
    if (it.print && pages.pages > 0) r.pages = pages.pages;
    if (!put(frame(kEnd, n, nullptr, 0), nowMs() + (it.print ? kPrintPieceMs : kSendWaitMs))) return dropped(whyCut("error"));
    // The app's word (or the line's), within 10 minutes of the end
    const int64_t until = nowMs() + kSendWaitMs;
    while (nowMs() < until) {
        bool ok = false;
        std::string why;
        if (word(n, &ok, &why)) {
            // (its part turned off as it finished: the app may have had all of it)
            if (!ok && why == "off") m_afterOff.add(n, r, nowMs());
            // (…or all of it was there already, and the app's word came after the off)
            r.afterOff = ok && isOff(it.print);
            return finish(ok, QString::fromStdString(why));
        }
        // (all of it went before the part was turned off: the app's word decides)
        if (stopping()) return finish(false, QStringLiteral("gone"));
        pollfd p{m_out, POLLIN, 0};
        if (::poll(&p, 1, 500) > 0) {
            if (p.revents & (POLLHUP | POLLERR)) return finish(false, QStringLiteral("gone"));
            readWords();
        }
    }
    finish(false, QStringLiteral("error"));
}

// ---- Files' door: org.zirah.Shell.Remote ------------------------------------------------

namespace
{
// The bus's word on a connection: its user and process (and a pidfd for it,
// so a number used again meanwhile doesn't pass)
bool callerIsFiles(const QDBusMessage &call, QString *why)
{
    if (call.service().isEmpty()) return false;
    QDBusMessage ask = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                      QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetConnectionCredentials"));
    ask << call.service();
    const QDBusMessage reply = QDBusConnection::sessionBus().call(ask, QDBus::Block, 3000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return false;
    const QVariantMap creds = qdbus_cast<QVariantMap>(reply.arguments().constFirst());
    bool okUid = false, okPid = false;
    const uint uid = creds.value(QStringLiteral("UnixUserID")).toUInt(&okUid);
    const pid_t pid = pid_t(creds.value(QStringLiteral("ProcessID")).toUInt(&okPid));
    if (!okUid || !okPid || pid <= 0 || uid != ::getuid()) return false;
    QDBusUnixFileDescriptor busFd;
    const QVariant fd = creds.value(QStringLiteral("ProcessFD"));
    if (fd.isValid()) busFd = qdbus_cast<QDBusUnixFileDescriptor>(fd);
    const int pidfd = busFd.isValid() ? ::fcntl(busFd.fileDescriptor(), F_DUPFD_CLOEXEC, 0) : int(::syscall(SYS_pidfd_open, pid, 0));
    if (pidfd < 0) return false;
    bool ok = zirah_trust::runs(pid, kFiles);
    if (ok) {
        const std::string steered = zirah_trust::distrust(pid, kFiles);
        if (!steered.empty()) {
            *why = QString::fromStdString(steered);
            ok = false;
        }
    }
    // (still that process: it didn't end and leave its number to another)
    pollfd p{pidfd, POLLIN, 0};
    ok = ok && ::poll(&p, 1, 0) == 0;
    ::close(pidfd);
    return ok;
}
}

class RemoteBus : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Shell.Remote")
public:
    explicit RemoteBus(RemotePrint *p) : QObject(p), m_p(p) { connect(p, &RemotePrint::computersChanged, this, &RemoteBus::ComputersChanged); }
public slots:
    /** [{"id", "name"}]: the computers working at this Zirah whose app takes files (Zirah Files only) */
    QString Computers()
    {
        QString why;
        if (!callerIsFiles(message(), &why)) return QStringLiteral("[]");
        return QString::fromUtf8(QJsonDocument(m_p->computers()).toJson(QJsonDocument::Compact));
    }
    /** Those files to that computer's Downloads (Zirah Files only): {"sent", "skipped": [{"name", "why"}]} or {"error"} */
    QString SendTo(const QString &id, const QStringList &paths)
    {
        QString why;
        if (!callerIsFiles(message(), &why)) {
            qWarning("zirah-shell: remote desktop: a Send to that isn't from Zirah Files, refused%s%s", why.isEmpty() ? "" : ": ", qPrintable(why));
            return QStringLiteral("{\"error\":\"files\"}");
        }
        const QString now = m_p->sendTo(id, paths, message());
        if (!now.isEmpty()) return now;
        // (the answer once the files were looked at)
        setDelayedReply(true);
        return {};
    }
signals:
    void ComputersChanged();

private:
    RemotePrint *m_p;
};

// ---- the shell's side ---------------------------------------------------------------------

RemotePrint *RemotePrint::instance()
{
    static RemotePrint *s = new RemotePrint(QCoreApplication::instance());
    return s;
}

RemotePrint::RemotePrint(QObject *parent) : QObject(parent)
{
    QDBusConnection::sessionBus().registerObject(QStringLiteral("/org/zirah/Shell/Remote"), new RemoteBus(this),
                                                 QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
}

QString RemotePrint::printerName(const QString &computer)
{
    const QString c = RemoteFiles::plainComputer(computer);
    return c.isEmpty() ? tr("On the other computer", "a printer: what's printed to it goes to the computer working at this Zirah with Zirah Remote")
                       : tr("On %1", "a printer: what's printed to it goes to that computer (Zirah Remote)").arg(c);
}

void RemotePrint::start(const QString &id, int fd, const QString &computer, bool print, bool send)
{
    if (fd < 0) return;
    if (m_conns.contains(id) || (!print && !send)) {
        ::close(fd);
        return;
    }
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
    Conn c;
    c.computer = computer;
    c.print = print;
    c.send = send;
    // (this account's name, read here once: the courier's thread doesn't ask)
    const passwd *pw = getpwuid(::getuid());
    c.courier = std::make_shared<Courier>(id, fd, pw ? QString::fromLocal8Bit(pw->pw_name) : QString());
    c.courier->locked = Typing::locked();
    c.courier->begin(c.courier);
    // Its printer, from root's helper (it checks it's this shell)
    if (print) {
        const int h = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        memcpy(addr.sun_path, kHelper, sizeof kHelper);
        ucred cred{};
        socklen_t len = sizeof cred;
        if (h >= 0 && ::connect(h, reinterpret_cast<sockaddr *>(&addr), sizeof addr) == 0
            && ::getsockopt(h, SOL_SOCKET, SO_PEERCRED, &cred, &len) == 0 && cred.uid == 0) {
            const QByteArray ask = "on " + QJsonDocument(QJsonObject{{"name", printerName(computer)}, {"computer", RemoteFiles::plainComputer(computer)}})
                                               .toJson(QJsonDocument::Compact);
            ::send(h, ask.constData(), size_t(ask.size()), MSG_NOSIGNAL);
            ::fcntl(h, F_SETFL, ::fcntl(h, F_GETFL) | O_NONBLOCK);
            c.helper = h;
            c.helperRead = new QSocketNotifier(qintptr(h), QSocketNotifier::Read, this);
            connect(c.helperRead, &QSocketNotifier::activated, this, [this, id] { fromHelper(id); });
        } else {
            qWarning("zirah-shell: remote desktop: no printer for the other computer (its helper isn't there)");
            if (h >= 0) ::close(h);
        }
    }
    m_conns.insert(id, c);
    watchLock();
    if (send) emit computersChanged();
}

void RemotePrint::fromHelper(const QString &id)
{
    for (;;) {
        auto it = m_conns.find(id);
        if (it == m_conns.end() || it->helper < 0) return;
        char buf[512];
        iovec io{buf, sizeof buf - 1};
        msghdr msg{};
        msg.msg_iov = &io;
        msg.msg_iovlen = 1;
        alignas(cmsghdr) char ctl[CMSG_SPACE(sizeof(int))];
        msg.msg_control = ctl;
        msg.msg_controllen = sizeof ctl;
        const ssize_t n = ::recvmsg(it->helper, &msg, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        int passed = -1;
        for (cmsghdr *c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS && c->cmsg_len >= CMSG_LEN(sizeof(int))) memcpy(&passed, CMSG_DATA(c), sizeof(int));
        if (n <= 0) {
            // (the helper went: so did the printer)
            if (passed >= 0) ::close(passed);
            it->helperRead->setEnabled(false);
            it->helperRead->deleteLater();
            it->helperRead = nullptr;
            ::close(it->helper);
            it->helper = -1;
            if (!it->queue.isEmpty()) qWarning("zirah-shell: remote desktop: the printer for the other computer went");
            it->queue.clear();
            return;
        }
        const QByteArray m(buf, int(n));
        if (m.startsWith("ready ")) {
            it->queue = QJsonDocument::fromJson(m.mid(6)).object().value(QLatin1String("queue")).toString().left(128);
            qInfo("zirah-shell: remote desktop: printer %s for the other computer", qPrintable(it->queue));
        } else if (m.startsWith("no ")) {
            qWarning("zirah-shell: remote desktop: no printer for the other computer (%s)", m.mid(3, 64).constData());
        } else if (m.startsWith("job ") && passed >= 0) {
            // A job printed to it: not while this Zirah is locked
            if (Typing::locked()) {
                answerBackend(passed, false, QStringLiteral("locked"));
                ::close(passed);
                continue;
            }
            Courier::Item i;
            i.print = true;
            i.fd = passed;
            passed = -1;
            if (!it->courier->add(i)) {
                answerBackend(i.fd, false, QStringLiteral("busy"));
                ::close(i.fd);
            }
        }
        if (passed >= 0) ::close(passed);
    }
}

QJsonArray RemotePrint::computers() const
{
    QJsonArray out;
    for (auto it = m_conns.constBegin(); it != m_conns.constEnd(); ++it) {
        if (!it->send) continue;
        const QString name = RemoteFiles::plainComputer(it->computer);
        out.append(QJsonObject{{"id", it.key()}, {"name", name.isEmpty() ? tr("The other computer", "the computer working at this Zirah with Zirah Remote, which gave no name") : name}});
    }
    return out;
}

// ---- Send to's look at the files, off the shell's thread ------------------------------
//
// Looking at a file on a drive whose server went away (sshfs, SMB, a cloud
// drive) stands still until that server answers, for minutes or for good:
// never in the shell's thread, which draws the top bar and asks the security
// questions. Each SendTo looks at its files in a thread of its own; Files has
// its answer once that's done, or once one file takes over 3 s (that one and
// the rest: "unreadable"), 10 s at most in all (Files waits 15). A thread
// stuck on such a drive ends when the drive answers; while 4 are, SendTo
// says "slow".

namespace
{
constexpr qint64 kLookOne = 3000, kLookAll = 10000;
constexpr int kMostLooking = 4;
std::atomic<int> g_looking{0};   // threads looking, stuck ones too
}

struct RemotePrint::Look {
    struct Seen {
        QByteArray why;   // "" when it may go
        dev_t dev = 0;
        ino_t ino = 0;
        qint64 size = 0;
    };
    QList<QByteArray> paths;            // as Files named them ("" for one that's no path)
    std::mutex m;
    std::vector<Seen> seen;             // one for each looked at, in order
    std::atomic<int64_t> since{0};      // when it began the one it looks at now
    std::atomic<bool> finished{false};
    bool over = false;                  // answered: nothing more is kept

    static void run(std::shared_ptr<Look> look, quint64 key)
    {
        const uid_t me = ::getuid();
        for (const QByteArray &path : std::as_const(look->paths)) {
            look->since = nowMs();
            Seen seen;
            const int fd = path.isEmpty() ? -1 : zirah::remote::openPlainly(path.constData());
            struct stat st{};
            const char *why = zirah::remote::sendWhy(fd, me, kMostFile, &st);
            if (fd >= 0) ::close(fd);
            seen.why = why ? QByteArray(why) : QByteArray();
            seen.dev = st.st_dev;
            seen.ino = st.st_ino;
            seen.size = st.st_size;
            std::lock_guard<std::mutex> g(look->m);
            if (look->over) break;
            look->seen.push_back(seen);
        }
        look->finished = true;
        --g_looking;
        QMetaObject::invokeMethod(RemotePrint::instance(), [key] { RemotePrint::instance()->looked(key); }, Qt::QueuedConnection);
    }
};

QString RemotePrint::sendTo(const QString &id, const QStringList &paths, const QDBusMessage &call)
{
    auto it = m_conns.find(id);
    auto error = [](const char *why) { return QStringLiteral("{\"error\":\"%1\"}").arg(QLatin1String(why)); };
    if (it == m_conns.end() || !it->send) return error("gone");
    if (Typing::locked()) return error("locked");
    if (paths.isEmpty()) return error("none");
    int asked = 0;
    for (const Asked &a : std::as_const(m_asked)) asked += a.id == id ? int(a.paths.size()) : 0;
    if (paths.size() > kMostFiles || it->courier->waiting(false) + asked + paths.size() > kMostFiles) return error("many");
    if (g_looking >= kMostLooking) return error("slow");
    auto look = std::make_shared<Look>();
    for (const QString &path : paths)
        look->paths.append(path.startsWith(u'/') && !QFileInfo(path).fileName().isEmpty() ? QFile::encodeName(path) : QByteArray());
    const quint64 key = ++m_nextLook;
    m_asked.insert(key, Asked{look, id, paths, call, nowMs()});
    if (!m_looking) {
        m_looking = new QTimer(this);
        m_looking->setInterval(250);
        connect(m_looking, &QTimer::timeout, this, [this] {
            const int64_t now = nowMs();
            QList<quint64> late;
            for (auto a = m_asked.constBegin(); a != m_asked.constEnd(); ++a)
                if (!a->look->finished && (now - a->look->since > kLookOne || now - a->started > kLookAll)) late.append(a.key());
            for (quint64 k : std::as_const(late)) {
                qWarning("zirah-shell: remote desktop: Send to: a file took too long to look at (a drive that doesn't answer?)");
                looked(k);
            }
        });
    }
    if (!m_looking->isActive()) m_looking->start();
    ++g_looking;
    look->since = nowMs();
    std::thread([look, key] { Look::run(look, key); }).detach();
    return {};
}

void RemotePrint::looked(quint64 key)
{
    auto a = m_asked.find(key);
    if (a == m_asked.end()) return;   // (answered already)
    const Asked asked = *a;
    m_asked.erase(a);
    if (m_asked.isEmpty() && m_looking) m_looking->stop();
    {
        std::lock_guard<std::mutex> g(asked.look->m);
        asked.look->over = true;
    }
    QDBusConnection::sessionBus().send(asked.call.createReply(queueLooked(asked.id, asked.paths, *asked.look)));
}

QString RemotePrint::queueLooked(const QString &id, const QStringList &paths, const Look &look)
{
    auto it = m_conns.find(id);
    auto error = [](const char *why) { return QStringLiteral("{\"error\":\"%1\"}").arg(QLatin1String(why)); };
    if (it == m_conns.end() || !it->send) return error("gone");
    if (Typing::locked()) return error("locked");
    const quint64 batch = ++m_nextBatch;
    Batch &b = it->batches[batch];
    QJsonArray skipped;
    auto skip = [&](const QString &name, const char *why) {
        if (skipped.size() < 50) skipped.append(QJsonObject{{"name", name}, {"why", QLatin1String(why)}});
        ++b.failed;
    };
    // The person's own regular files (a link chosen in Files is the file it
    // points to; never a device or a pipe, never through /proc's links): looked
    // at in the thread, opened by the courier when it's its turn (so a
    // thousand of them hold no files open meanwhile), and only if it's still
    // that file. (look.over is set: its seen list doesn't change any more)
    for (int i = 0; i < paths.size(); ++i) {
        const QString &path = paths.at(i);
        const QString name = QFileInfo(path).fileName();
        if (look.paths.at(i).isEmpty()) {
            skip(path.left(255), "unreadable");
            continue;
        }
        // (one it didn't get to in time)
        if (i >= int(look.seen.size())) {
            skip(name, "unreadable");
            continue;
        }
        const Look::Seen &seen = look.seen.at(size_t(i));
        if (!seen.why.isEmpty()) {
            skip(name, seen.why.constData());
            continue;
        }
        Courier::Item item;
        item.path = look.paths.at(i);
        item.dev = seen.dev;
        item.ino = seen.ino;
        item.name = name.toUtf8();
        item.size = seen.size;
        item.batch = batch;
        if (!it->courier->add(item)) {
            skip(name, "many");
            continue;
        }
        ++b.total;
    }
    const int sent = b.total;
    b.total += b.failed;
    if (sent == 0) {
        it->batches.remove(batch);
    } else {
        // "Sending…" once it takes more than a moment
        b.slow = new QTimer(this);
        b.slow->setSingleShot(true);
        connect(b.slow, &QTimer::timeout, this, [this, id, batch] { notifyBatch(id, batch, false); });
        b.slow->start(2000);
    }
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"sent", sent}, {"skipped", skipped}}).toJson(QJsonDocument::Compact));
}

void RemotePrint::done(const QString &id, const Result &r)
{
    if (r.why == QLatin1String("late")) {
        // ("off" said before, then the app said it had it whole: the log says
        // so; the person was told before, and its batch is counted)
        qInfo("zirah-shell: remote desktop: %s the other computer after all as its part was turned off (%lld bytes)",
              r.print ? "pages reached" : "a file reached", r.bytes);
        emit arrivedAfterOff(id, r.print, r.bytes, r.pages);
        return;
    }
    if (r.afterOff) {
        qInfo("zirah-shell: remote desktop: %s the other computer whole before its part was turned off (%lld bytes)",
              r.print ? "pages reached" : "a file reached", r.bytes);
        emit arrivedAfterOff(id, r.print, r.bytes, r.pages);
    } else if (r.why != QLatin1String("cancelled") && r.why != QLatin1String("gone")) {
        emit went(id, r.print, r.ok, r.bytes, r.pages);
    }
    auto it = m_conns.find(id);
    const QString computer = RemoteFiles::plainComputer(it == m_conns.end() ? QString() : it->computer);
    NotificationServer *n = NotificationServer::instance();
    if (r.print) {
        if (r.ok) {
            qInfo("zirah-shell: remote desktop: pages printed to the other computer (%lld bytes)", r.bytes);
            return;
        }
        qInfo("zirah-shell: remote desktop: pages didn't go to the other computer (%s)", qPrintable(r.why));
        // (cancelled here, or the connection's over: nothing to tell)
        if (!n || r.why == QLatin1String("cancelled") || r.why == QLatin1String("gone")) return;
        const QString why = r.why == QLatin1String("locked") ? tr("This Zirah was locked.")
                          : r.why == QLatin1String("busy") ? tr("Its print window is open already: print again once it’s closed.")
                          : r.why == QLatin1String("room") ? tr("There’s no room on that computer.")
                          : r.why == QLatin1String("big") ? tr("It’s too big to go (1 GB at most).")
                          : r.why == QLatin1String("short") ? tr("The pages didn’t arrive whole.")
                          // (that computer takes no pages from this Zirah now: its person chose so)
                          : r.why == QLatin1String("stopped") ? tr("They were stopped on that computer.")
                          : tr("The pages didn’t get there.");
        const QString to = computer.isEmpty() ? tr("the other computer") : computer;
        const QString title = r.name.isEmpty() ? tr("Didn’t print on %1", "a printer of Zirah Remote's: on that computer").arg(to)
                                               : tr("“%1” didn’t print on %2", "a printer of Zirah Remote's: on that computer").arg(r.name.left(80), to);
        n->notify(tr("Remote desktop"), 0, QStringLiteral("printer"), title, why, {}, {{QStringLiteral("category"), QStringLiteral("device.error")}}, -1);
        return;
    }
    if (it == m_conns.end()) return;
    auto b = it->batches.find(r.batch);
    if (b == it->batches.end()) return;
    if (r.ok) {
        ++b->done;
        b->bytes += r.bytes;
        if (b->names.size() < 3) b->names.append(r.name);
        qInfo("zirah-shell: remote desktop: a file went to the other computer (%lld bytes)", r.bytes);
    } else {
        ++b->failed;
        if (b->firstWhy.isEmpty()) b->firstWhy = r.why;
        qInfo("zirah-shell: remote desktop: a file didn't go to the other computer (%s)", qPrintable(r.why));
    }
    if (b->done + b->failed >= b->total) notifyBatch(id, r.batch, true);
}

void RemotePrint::notifyBatch(const QString &id, quint64 batch, bool final)
{
    auto it = m_conns.find(id);
    if (it == m_conns.end()) return;
    auto b = it->batches.find(batch);
    if (b == it->batches.end()) return;
    NotificationServer *n = NotificationServer::instance();
    const QString computer = RemoteFiles::plainComputer(it->computer);
    const QString to = computer.isEmpty() ? tr("the other computer") : computer;
    if (!final) {
        if (!n || b->note) return;
        b->note = n->notify(tr("Remote desktop"), 0, QStringLiteral("org.zirah.Files"), tr("Sending %n file(s) to %1…", "", b->total).arg(to),
                            tr("Into its Downloads, one after another. Your work here goes on meanwhile."), {},
                            {{QStringLiteral("category"), QStringLiteral("transfer")}}, 0);   // (it stays while they go)
        return;
    }
    const Batch done = *b;
    it->batches.erase(b);
    if (done.slow) done.slow->deleteLater();
    if (!n) return;
    QString summary, body;
    if (done.done > 0) {
        QStringList shown = done.names;
        if (done.done > shown.size()) shown.append(tr("%n more", "", int(done.done - shown.size())));
        summary = tr("%n file(s) sent to %1", "", done.done).arg(to);
        body = tr("%1 (%2), in its Downloads").arg(shown.join(QStringLiteral(", ")), RemoteFiles::sizeText(done.bytes));
        if (done.failed) body += u'\n' + tr("%n didn’t go.", "", done.failed);
    } else {
        summary = tr("%n file(s) didn’t go to %1", "", done.failed).arg(to);
        const QString &w = done.firstWhy;
        body = w == QLatin1String("locked") ? tr("This Zirah was locked.")
             : w == QLatin1String("room") ? tr("There’s no room on that computer.")
             : w == QLatin1String("gone") ? tr("The connection ended.")
             : w == QLatin1String("short") ? tr("A file changed while it went: send it again.")
             : w == QLatin1String("busy") ? tr("That computer was busy: send them again.")
             : w == QLatin1String("stopped") ? tr("They were stopped on that computer.")
             : tr("They didn’t get there.");
    }
    n->notify(tr("Remote desktop"), done.note, QStringLiteral("org.zirah.Files"), summary, body, {},
              {{QStringLiteral("category"), done.done ? QStringLiteral("transfer.complete") : QStringLiteral("transfer.error")}}, -1);   // a banner for a moment, then in the list
}

void RemotePrint::watchLock()
{
    // The courier hears of the lock at once while something goes (as typing stops)
    if (m_conns.isEmpty()) {
        if (m_lock) m_lock->stop();
        return;
    }
    if (!m_lock) {
        m_lock = new QTimer(this);
        m_lock->setInterval(1000);
        connect(m_lock, &QTimer::timeout, this, [this] {
            const bool locked = Typing::locked();
            for (const Conn &c : std::as_const(m_conns)) c.courier->locked = locked;
        });
    }
    if (!m_lock->isActive()) m_lock->start();
}

void RemotePrint::limit(const QString &id, bool print, bool send)
{
    auto it = m_conns.find(id);
    if (it == m_conns.end()) return;
    if ((!print || !it->print) && (!send || !it->send)) {
        // (what's waiting never goes; one sent whole waits on for the app's word)
        if (it->print) it->courier->turnOff(true);
        if (it->send) it->courier->turnOff(false);
        ended(id, false);
        return;
    }
    if (it->print && !print) {
        it->print = false;
        it->courier->turnOff(true);
        // (its printer goes with the helper's connection)
        if (it->helperRead) {
            it->helperRead->setEnabled(false);
            it->helperRead->deleteLater();
            it->helperRead = nullptr;
        }
        if (it->helper >= 0) {
            ::send(it->helper, "off {}", 6, MSG_NOSIGNAL | MSG_DONTWAIT);
            ::close(it->helper);
            it->helper = -1;
        }
    }
    if (it->send && !send) {
        it->send = false;
        it->courier->turnOff(false);
        emit computersChanged();
    }
}

void RemotePrint::ended(const QString &id)
{
    ended(id, true);
}

void RemotePrint::ended(const QString &id, bool now)
{
    auto it = m_conns.find(id);
    if (it == m_conns.end()) return;
    Conn c = *it;
    m_conns.erase(it);
    if (now)
        c.courier->stop();
    else
        c.courier->stopAfterWords();
    // (its printer goes with the helper's connection)
    if (c.helperRead) {
        c.helperRead->setEnabled(false);
        c.helperRead->deleteLater();
    }
    if (c.helper >= 0) {
        ::send(c.helper, "off {}", 6, MSG_NOSIGNAL | MSG_DONTWAIT);
        ::close(c.helper);
    }
    for (const Batch &b : std::as_const(c.batches))
        if (b.slow) b.slow->deleteLater();
    watchLock();
    if (c.send) emit computersChanged();
}

#include "remoteprint.moc"
