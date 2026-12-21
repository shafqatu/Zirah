// SPDX-License-Identifier: GPL-3.0-or-later
#include "viruscheck.h"

#include "once.h"
#include "passwordwait.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/un.h>
#include <unistd.h>

namespace zirah::viruses
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("zirah::Viruses", s); }

constexpr int kMostSkipped = 500, kMostKnown = 500;
constexpr qsizetype kMostFiles = 2'000'000;

struct Fd
{
    int fd = -1;
    Fd() = default;
    explicit Fd(int f) : fd(f) {}
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    ~Fd() { reset(); }
    void reset(int f = -1)
    {
        if (fd >= 0) ::close(fd);
        fd = f;
    }
};

QJsonDocument readJson(const QString &path, qint64 most)
{
    const QFileInfo info(path);
    if (!info.isFile() || info.size() > most) return {};
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(most)) : QJsonDocument();
}

bool writeJson(const QString &path, const QJsonDocument &doc)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(doc.toJson(QJsonDocument::Indented));
    return f.commit();
}

// Names from the list, and from sticks: one plain line
QString plain(const QString &text, qsizetype most)
{
    QString s = text.left(most);
    for (QChar &c : s)
        if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format || c.category() == QChar::Separator_Line
            || c.category() == QChar::Separator_Paragraph)
            c = u' ';
    return s.trimmed();
}

qint64 changedAt(const struct stat &st) { return qint64(st.st_mtim.tv_sec) * 1'000'000'000 + st.st_mtim.tv_nsec; }

qint64 memoryLeft()
{
    QFile f(QStringLiteral("/proc/meminfo"));
    if (!f.open(QIODevice::ReadOnly)) return -1;
    for (const QByteArray &line : f.readAll().split('\n'))
        if (line.startsWith("MemAvailable:")) return line.simplified().split(' ').value(1).toLongLong() * 1024;
    return -1;
}
}   // namespace

bool engineHere()
{
    return QFileInfo(QString::fromLatin1(kEngine)).isExecutable() || qEnvironmentVariableIsSet("ZIRAH_VIRUS_SOCKET");
}

// ---- settings ---------------------------------------------------------------------------------

QString Settings::path() { return QDir::homePath() + QStringLiteral("/.config/zirah/viruscheck.json"); }

Settings Settings::load()
{
    Settings s;
    const QJsonObject o = readJson(path(), 64 * 1024).object();
    s.programs = o.value(QLatin1String("programs")).toBool(s.programs);
    s.sticks = o.value(QLatin1String("sticks")).toBool(s.sticks);
    return s;
}

bool Settings::save() const { return writeJson(path(), QJsonDocument(QJsonObject{{"programs", programs}, {"sticks", sticks}})); }

// ---- names ------------------------------------------------------------------------------------

Threat threat(const QString &name)
{
    Threat t;
    const QStringList parts = name.toLower().split(u'.');
    const QString first = parts.value(0), second = parts.value(1);
    if (name.contains(QLatin1String("eicar"), Qt::CaseInsensitive) || second == QLatin1String("test")) {
        t.test = true;
        t.does = tr("A test file, harmless");
        return t;
    }
    if (first == QLatin1String("win") || first == QLatin1String("dos") || first == QLatin1String("win32")) t.system = tr("For Windows");
    else if (first == QLatin1String("unix") || first == QLatin1String("linux") || first == QLatin1String("multios")) t.system = tr("For Linux too");
    else if (first == QLatin1String("osx") || first == QLatin1String("macos")) t.system = tr("For macOS");
    else if (first == QLatin1String("andr") || first == QLatin1String("android")) t.system = tr("For Android");
    else if (QStringList{"doc", "xls", "ppt", "rtf", "pdf", "ole2", "office", "onenote", "lnk", "vbs"}.contains(first)) t.system = tr("Inside a document");
    else if (QStringList{"html", "js", "php", "email", "swf", "java", "asp", "svg"}.contains(first)) t.system = tr("From web pages and mail");

    static const QList<QPair<QString, const char *>> kinds{
        {QStringLiteral("trojan"), QT_TRANSLATE_NOOP("zirah::Viruses", "Pretends to be something else")},
        {QStringLiteral("ransomware"), QT_TRANSLATE_NOOP("zirah::Viruses", "Locks your files and asks for money")},
        {QStringLiteral("worm"), QT_TRANSLATE_NOOP("zirah::Viruses", "Copies itself to other computers")},
        {QStringLiteral("virus"), QT_TRANSLATE_NOOP("zirah::Viruses", "Hides inside other programs")},
        {QStringLiteral("keylogger"), QT_TRANSLATE_NOOP("zirah::Viruses", "Writes down what you type")},
        {QStringLiteral("spyware"), QT_TRANSLATE_NOOP("zirah::Viruses", "Watches what you do")},
        {QStringLiteral("infostealer"), QT_TRANSLATE_NOOP("zirah::Viruses", "Steals passwords")},
        {QStringLiteral("downloader"), QT_TRANSLATE_NOOP("zirah::Viruses", "Fetches other viruses")},
        {QStringLiteral("dropper"), QT_TRANSLATE_NOOP("zirah::Viruses", "Fetches other viruses")},
        {QStringLiteral("loader"), QT_TRANSLATE_NOOP("zirah::Viruses", "Fetches other viruses")},
        {QStringLiteral("backdoor"), QT_TRANSLATE_NOOP("zirah::Viruses", "Lets strangers in")},
        {QStringLiteral("rootkit"), QT_TRANSLATE_NOOP("zirah::Viruses", "Hides itself deep in the system")},
        {QStringLiteral("coinminer"), QT_TRANSLATE_NOOP("zirah::Viruses", "Uses your computer to make money")},
        {QStringLiteral("adware"), QT_TRANSLATE_NOOP("zirah::Viruses", "Shows you advertisements")},
        {QStringLiteral("phishing"), QT_TRANSLATE_NOOP("zirah::Viruses", "Tries to get your passwords")},
        {QStringLiteral("exploit"), QT_TRANSLATE_NOOP("zirah::Viruses", "Uses a mistake in another program")},
        {QStringLiteral("macro"), QT_TRANSLATE_NOOP("zirah::Viruses", "A small program inside a document")},
        {QStringLiteral("malware"), QT_TRANSLATE_NOOP("zirah::Viruses", "Made to do harm")}};
    for (const auto &k : kinds)
        if (second == k.first || (second.isEmpty() && first == k.first)) t.does = tr(k.second);
    return t;
}

// ---- the last checks ------------------------------------------------------------------------------

namespace
{
QString checksPath() { return QDir::homePath() + QStringLiteral("/.local/share/zirah/viruscheck/checks.json"); }
}

QList<Check> lastChecks()
{
    QList<Check> out;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    for (const QJsonValue &v : readJson(checksPath(), 1 << 20).array()) {
        const QJsonObject o = v.toObject();
        const auto number = [&o](const char *k) { return qint64(std::clamp(o.value(QLatin1String(k)).toDouble(), 0.0, 1e15)); };
        Check c;
        c.what = o.value(QLatin1String("what")).toString();
        c.name = plain(o.value(QLatin1String("name")).toString(), 255);
        c.path = o.value(QLatin1String("path")).toString().left(4096);
        c.when = number("when");
        c.files = number("files");
        c.bytes = number("bytes");
        c.seconds = number("seconds");
        c.known = int(std::min<qint64>(number("known"), 1'000'000));
        c.away = int(std::min<qint64>(number("away"), 1'000'000));
        c.skipped = int(std::min<qint64>(number("skipped"), 10'000'000));
        c.through = int(std::min<qint64>(number("through"), 1'000'000));
        c.stopped = o.value(QLatin1String("stopped")).toBool();
        if (c.name.isEmpty() || c.when < now - 90 * 86400LL || out.size() >= 40) continue;
        out << c;
    }
    return out;
}

void remember(const Check &check)
{
    QList<Check> all = lastChecks();
    all.removeIf([&](const Check &c) { return c.when == check.when && c.path == check.path; });
    all.append(check);
    std::sort(all.begin(), all.end(), [](const Check &a, const Check &b) { return a.when > b.when; });
    QJsonArray list;
    for (const Check &c : all.mid(0, 40))
        list << QJsonObject{{"what", c.what}, {"name", c.name}, {"path", c.path}, {"when", double(c.when)}, {"files", double(c.files)}, {"bytes", double(c.bytes)},
                            {"seconds", double(c.seconds)}, {"known", c.known}, {"away", c.away}, {"skipped", c.skipped}, {"through", c.through}, {"stopped", c.stopped}};
    writeJson(checksPath(), QJsonDocument(list));
}

void forgetChecks() { QFile::remove(checksPath()); }

QString lasted(qint64 seconds)
{
    return seconds < 60 ? tr("%1 s").arg(std::max<qint64>(1, seconds)) : seconds < 3600 ? tr("%1 min").arg((seconds + 30) / 60)
                        : tr("%1 h %2 min").arg(seconds / 3600).arg((seconds % 3600) / 60);
}

// ---- one check ------------------------------------------------------------------------------------

struct Checker::Work
{
    struct Todo
    {
        QString path;
        qint64 bytes = 0;
        bool asked = false;                   // named by the person, not found in a folder
    };

    QStringList paths;
    bool mindMemory = true;
    QString password;                         // an archive's, for this check only
    std::atomic<bool> stopping{false};

    mutable QMutex mutex;
    Progress p;
    quint64 version = 0;

    void change(const std::function<void(Progress &)> &how)
    {
        QMutexLocker lock(&mutex);
        how(p);
        ++version;
    }

    Fd socket, wake[2];
    int atOnce = 1;

    void run();
    void walk(const QString &path, quint64 device, int depth, QList<Todo> *todo);
    QString connect();                        // "" when the engine is ready, else why not
    bool send(int id, int fd);
    QString receive(int timeout);             // one message; "" when there's none; null when it's gone
    void verdict(const Todo &t, const struct stat &st, const QString &word, const QString &name);
    void skip(const QString &path, const QString &why, qint64 bytes);
};

// Everything in it, on the same disk: what's mounted further in (cloud drives,
// other sticks) has its own check. Links aren't followed, so nothing is looked
// at twice and nothing leads out
void Checker::Work::walk(const QString &path, quint64 device, int depth, QList<Todo> *todo)
{
    if (stopping || todo->size() >= kMostFiles || depth > 200) return;
    const QByteArray name = QFile::encodeName(path);
    const int fd = ::open(name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    DIR *d = fd >= 0 ? ::fdopendir(fd) : nullptr;
    if (!d) {
        if (fd >= 0) ::close(fd);
        skip(path, QStringLiteral("unread"), 0);
        return;
    }
    QStringList folders;
    while (const dirent *e = ::readdir(d)) {
        if (!std::strcmp(e->d_name, ".") || !std::strcmp(e->d_name, "..")) continue;
        struct stat st{};
        if (::fstatat(fd, e->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0) continue;
        const QString child = (path.endsWith(u'/') ? path : path + u'/') + QFile::decodeName(e->d_name);
        if (S_ISDIR(st.st_mode)) {
            if (quint64(st.st_dev) == device) folders << child;
        } else if (S_ISREG(st.st_mode) && st.st_size > 0) {
            todo->append({child, qint64(st.st_size)});
            if (todo->size() % 500 == 0)
                change([&](Progress &q) { q.files = todo->size(); });
        }
    }
    ::closedir(d);
    folders.sort();
    for (const QString &f : std::as_const(folders)) walk(f, device, depth + 1, todo);
}

void Checker::Work::skip(const QString &path, const QString &why, qint64 bytes)
{
    change([&](Progress &q) {
        ++q.skippedCount;
        if (q.skipped.size() >= kMostSkipped) return;
        Item i;
        i.path = path;
        i.why = why;
        i.bytes = bytes;
        q.skipped << i;
    });
}

QString Checker::Work::connect()
{
    const QByteArray path = qEnvironmentVariableIsSet("ZIRAH_VIRUS_SOCKET") ? qgetenv("ZIRAH_VIRUS_SOCKET") : QByteArray("/run/zirah-virus-engine.sock");
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    if (path.size() >= qsizetype(sizeof a.sun_path)) return QStringLiteral("engine");
    std::memcpy(a.sun_path, path.constData(), size_t(path.size()));
    socket.reset(::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0));
    if (socket.fd < 0 || ::connect(socket.fd, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0) return QStringLiteral("engine");
    bool greeted = false;
    QElapsedTimer since;
    since.start();
    while (!stopping) {
        const QString m = receive(500);
        if (m.isNull()) return greeted ? QStringLiteral("engine") : QStringLiteral("busy");   // (systemd turns a third one away)
        if (m.isEmpty()) {
            if (since.elapsed() > 240'000) return QStringLiteral("engine");   // a very slow disk takes a minute
            continue;
        }
        const QStringList w = m.section(u'\n', 0, 0).split(u' ');
        if (w.at(0) == QLatin1String("hello")) {
            if (w.value(1) != QLatin1String("1")) return QStringLiteral("engine");
            greeted = true;
        } else if (w.at(0) == QLatin1String("loading")) {
            change([&](Progress &q) { q.loading = std::clamp(w.value(1).toInt() / 1000.0, 0.0, 1.0); });
        } else if (w.at(0) == QLatin1String("failed")) {
            return w.value(1) == QLatin1String("memory") ? QStringLiteral("memory") : QStringLiteral("list");
        } else if (w.at(0) == QLatin1String("ready")) {
            atOnce = std::clamp(w.value(3).toInt(), 1, 8);
            change([&](Progress &q) {
                q.loading = 1;
                q.signatures = std::clamp<qint64>(w.value(1).toLongLong(), 0, 1'000'000'000);
                q.listed = std::clamp<qint64>(w.value(2).toLongLong(), 0, 100'000'000'000);
            });
            return {};
        }
    }
    return {};
}

// "" (not null): nothing came in time
QString Checker::Work::receive(int timeout)
{
    pollfd p[2] = {{socket.fd, POLLIN, 0}, {wake[0].fd, POLLIN, 0}};
    const int r = ::poll(p, 2, timeout);
    if (r < 0 || !(p[0].revents & (POLLIN | POLLHUP | POLLERR))) return QString::fromLatin1("");
    char buffer[4096];
    const ssize_t n = ::recv(socket.fd, buffer, sizeof buffer, 0);
    if (n < 0 && errno == EINTR) return QString::fromLatin1("");
    if (n <= 0) return {};
    return QString::fromUtf8(buffer, n);
}

bool Checker::Work::send(int id, int fd)
{
    QByteArray m = (password.isNull() ? QByteArrayLiteral("file ") : QByteArrayLiteral("unlock ")) + QByteArray::number(id);
    if (!password.isNull()) m += '\n' + password.toUtf8();
    iovec part{m.data(), size_t(m.size())};
    char control[CMSG_SPACE(sizeof(int))] = {};
    msghdr h{};
    h.msg_iov = &part;
    h.msg_iovlen = 1;
    h.msg_control = control;
    h.msg_controllen = sizeof control;
    cmsghdr *c = CMSG_FIRSTHDR(&h);
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(sizeof(int));
    std::memcpy(CMSG_DATA(c), &fd, sizeof fd);
    ssize_t r;
    do r = ::sendmsg(socket.fd, &h, MSG_NOSIGNAL);
    while (r < 0 && errno == EINTR);
    if (!password.isNull()) m.fill('\0');
    return r > 0;
}

void Checker::Work::verdict(const Todo &t, const struct stat &st, const QString &word, const QString &name)
{
    if (word == QLatin1String("known")) {
        Item i;
        i.path = t.path;
        i.virus = plain(name, 120);
        i.bytes = t.bytes;
        i.device = quint64(st.st_dev);
        i.changed = changedAt(st);
        // Put back by this person before: the list may still be wrong about it
        QFile f(t.path);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        bool through = false;
        if (f.open(QIODevice::ReadOnly) && hash.addData(&f)) {
            i.sha256 = QString::fromLatin1(hash.result().toHex());
            QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Viruses"), QStringLiteral("/org/zirah/Viruses"), QStringLiteral("org.zirah.Viruses1"), QStringLiteral("LetThrough"));
            m << i.sha256;
            const QDBusReply<bool> r = QDBusConnection::systemBus().call(m, QDBus::Block, 10000);
            through = r.isValid() && r.value();
        }
        change([&](Progress &q) {
            if (through) ++q.letThrough;
            else if (q.known.size() < kMostKnown) q.known << i;
        });
    } else if (word != QLatin1String("clean")) {
        static const QStringList words{QStringLiteral("locked"), QStringLiteral("cant"), QStringLiteral("password"), QStringLiteral("big"), QStringLiteral("damaged")};
        skip(t.path, words.contains(word) ? word : QStringLiteral("damaged"), t.bytes);
    }
}

void Checker::Work::run()
{
    QElapsedTimer clock;
    clock.start();
    const auto end = [&](const QString &phase, const QString &error = {}) {
        change([&](Progress &q) {
            q.phase = phase;
            q.error = error;
            q.seconds = (clock.elapsed() + 500) / 1000;
            q.left = -1;
            q.now.clear();
        });
    };

    change([](Progress &q) { q.phase = QStringLiteral("counting"); });
    QList<Todo> todo;
    for (const QString &path : std::as_const(paths)) {
        // (a link someone chose by itself is followed, once)
        const QString real = QFileInfo(path).canonicalFilePath();
        struct stat st{};
        if (real.isEmpty() || ::stat(QFile::encodeName(real).constData(), &st) != 0) skip(path, QStringLiteral("unread"), 0);
        else if (S_ISDIR(st.st_mode)) walk(real, quint64(st.st_dev), 0, &todo);
        else if (S_ISREG(st.st_mode)) todo.append({real, qint64(st.st_size), true});
        else skip(path, QStringLiteral("unread"), 0);
    }
    qint64 total = 0;
    for (const Todo &t : std::as_const(todo)) total += t.bytes;
    change([&](Progress &q) {
        q.files = todo.size();
        q.bytes = total;
        q.phase = QStringLiteral("starting");
    });
    if (stopping) return end(QStringLiteral("stopped"));
    if (mindMemory) {
        const qint64 left = memoryLeft();
        if (left >= 0 && left < kMemory) return end(QStringLiteral("failed"), QStringLiteral("memory"));
    }
    if (const QString why = connect(); !why.isEmpty()) return end(stopping ? QStringLiteral("stopped") : QStringLiteral("failed"), why);
    if (stopping) return end(QStringLiteral("stopped"));
    change([](Progress &q) { q.phase = QStringLiteral("checking"); });

    struct Out
    {
        qsizetype at = 0;
        struct stat st{};
    };
    QHash<int, Out> out;                      // at the engine now
    QList<qsizetype> again;                   // were there when it ended: one by one
    QElapsedTimer looking;
    looking.start();
    qsizetype next = 0;
    int id = 0, ends = 0;
    qint64 done = 0;
    const auto finished = [&](qsizetype at) {
        done += todo.at(at).bytes;
        change([&](Progress &q) {
            ++q.filesDone;
            q.bytesDone = done;
            const double s = looking.elapsed() / 1000.0;
            // (only once there's something to go by)
            q.left = s > 4 && done > 0 ? qint64((total - done) * s / double(done)) : -1;
        });
    };
    while (!stopping) {
        const bool careful = !again.isEmpty();
        while (!stopping && out.size() < (careful ? 1 : atOnce) && (!again.isEmpty() || (!careful && next < todo.size()))) {
            const qsizetype at = !again.isEmpty() ? again.takeFirst() : next++;
            const Todo &t = todo.at(at);
            Out o;
            o.at = at;
            // Read only, and never waiting for someone at the other end of a pipe
            const Fd f(::open(QFile::encodeName(t.path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY));
            if (f.fd < 0 && errno == ENOENT && !t.asked) {   // deleted since it was counted: one file less, not one looked into
                total -= t.bytes;
                change([&](Progress &q) {
                    --q.files;
                    q.bytes = total;
                });
                continue;
            }
            if (f.fd < 0 || ::fstat(f.fd, &o.st) != 0 || !S_ISREG(o.st.st_mode)) {
                skip(t.path, QStringLiteral("unread"), t.bytes);
                finished(at);
                continue;
            }
            out.insert(++id, o);
            change([&](Progress &q) {
                q.now = t.path;
                q.inside = 0;
            });
            if (!send(id, f.fd)) break;       // (it ended: the answer below says so)
        }
        if (out.isEmpty()) {
            if (next >= todo.size() && again.isEmpty()) break;
            continue;
        }
        const QString m = receive(1000);
        if (m.isNull()) {
            // The engine ended at one of these: each goes to a new one by itself, so it's clear which
            if (stopping) break;
            if (out.size() == 1) {
                const qsizetype at = out.begin()->at;
                skip(todo.at(at).path, QStringLiteral("broke"), todo.at(at).bytes);
                finished(at);
            } else {
                for (const Out &o : std::as_const(out)) again << o.at;
            }
            out.clear();
            if (++ends > 20) return end(QStringLiteral("failed"), QStringLiteral("engine"));
            if (next >= todo.size() && again.isEmpty()) break;
            if (const QString why = connect(); !why.isEmpty()) return end(stopping ? QStringLiteral("stopped") : QStringLiteral("failed"), why);
            continue;
        }
        if (m.isEmpty()) continue;
        const QStringList w = m.section(u'\n', 0, 0).split(u' ');
        const int which = w.value(1).toInt();
        if (!out.contains(which)) continue;
        if (w.at(0) == QLatin1String("inside")) {
            change([&](Progress &q) {
                q.now = todo.at(out.value(which).at).path;
                q.inside = std::clamp<qint64>(w.value(2).toLongLong(), 0, 100'000'000);
            });
        } else if (w.at(0) == QLatin1String("done")) {
            const Out o = out.take(which);
            verdict(todo.at(o.at), o.st, w.value(2), m.section(u'\n', 1));
            finished(o.at);
        }
    }
    socket.reset();
    end(stopping ? QStringLiteral("stopped") : QStringLiteral("done"));
}

Checker::Checker(QObject *parent) : QObject(parent)
{
    m_poll.setInterval(150);
    connect(&m_poll, &QTimer::timeout, this, &Checker::poll);
}

Checker::~Checker()
{
    stop();
    if (m_thread) m_thread->wait(5000);
}

Progress Checker::progress() const
{
    if (!m_work) return {};
    QMutexLocker lock(&m_work->mutex);
    return m_work->p;
}

void Checker::poll()
{
    if (!m_work) return;
    quint64 v;
    {
        QMutexLocker lock(&m_work->mutex);
        v = m_work->version;
    }
    if (v == m_seen) return;
    m_seen = v;
    emit changed();
}

void Checker::start(const QStringList &paths, bool mindMemory)
{
    if (m_thread) return;
    m_work = std::make_shared<Work>();
    m_work->paths = paths;
    m_work->mindMemory = mindMemory;
    int ends[2];
    if (::pipe2(ends, O_CLOEXEC | O_NONBLOCK) == 0) {
        m_work->wake[0].reset(ends[0]);
        m_work->wake[1].reset(ends[1]);
    }
    m_seen = 0;
    m_thread = QThread::create([work = m_work] { work->run(); });
    m_thread->setObjectName(QStringLiteral("virus-check"));
    connect(m_thread, &QThread::finished, this, [this, thread = m_thread] {
        thread->deleteLater();
        m_thread = nullptr;
        m_poll.stop();
        emit changed();
        emit finished();
    });
    m_poll.start();
    m_thread->start(QThread::LowPriority);
}

void Checker::stop()
{
    if (!m_work || !m_thread) return;
    m_work->stopping = true;
    const char c = 1;
    if (m_work->wake[1].fd >= 0) (void)!::write(m_work->wake[1].fd, &c, 1);
}

void Checker::unlock(const QString &path, const QString &password)
{
    // A check of its own, of one file; what it finds joins what was found
    auto work = std::make_shared<Work>();
    work->paths = {path};
    work->password = password.isNull() ? QString::fromLatin1("") : password;
    QThread *thread = QThread::create([work] { work->run(); });
    connect(thread, &QThread::finished, this, [this, thread, work, path] {
        thread->deleteLater();
        Progress got;
        {
            QMutexLocker lock(&work->mutex);
            got = work->p;
        }
        QString word = got.phase == QLatin1String("failed") ? got.error : got.known.isEmpty() && got.letThrough == 0 ? got.skipped.value(0).why : QStringLiteral("known");
        if (word.isEmpty()) word = QStringLiteral("clean");
        if (m_work && (word == QLatin1String("clean") || word == QLatin1String("known") || word == QLatin1String("cant") || word == QLatin1String("big") || word == QLatin1String("damaged")))
            m_work->change([&](Progress &q) {
                for (qsizetype i = 0; i < q.skipped.size(); ++i) {
                    if (q.skipped.at(i).path != path) continue;
                    if (word == QLatin1String("clean") || word == QLatin1String("known")) {
                        q.skipped.removeAt(i);
                        --q.skippedCount;
                    } else {
                        q.skipped[i].why = word;
                    }
                    break;
                }
                q.known << got.known;
            });
        emit changed();
        emit unlocked(path, word);
    });
    thread->start(QThread::LowPriority);
}

// ---- the service -----------------------------------------------------------------------------------

namespace
{
QDBusMessage call(const char *method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Viruses"), QStringLiteral("/org/zirah/Viruses"), QStringLiteral("org.zirah.Viruses1"), QString::fromLatin1(method));
}
QDBusMessage updates(const char *method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Updates"), QStringLiteral("/org/zirah/Updates"), QStringLiteral("org.zirah.Updates1"), QString::fromLatin1(method));
}
bool wantedPassword(const QDBusError &e)
{
    return e.type() == QDBusError::AccessDenied || e.name().startsWith(QLatin1String("org.freedesktop.PolicyKit1.Error"));
}

// Still the file that was looked at. (Not by its number on the disk: a FAT stick
// makes those up as it goes, and gives the same file another one later.)
bool sameFile(const Item &i, const struct stat &st)
{
    return S_ISREG(st.st_mode) && quint64(st.st_dev) == i.device && qint64(st.st_size) == i.bytes && changedAt(st) == i.changed;
}
// Its folder lets it go, or why not
QString cantGo(const Item &i)
{
    const QByteArray folder = QFile::encodeName(i.folder().isEmpty() ? QStringLiteral("/") : i.folder());
    struct statvfs v{};
    if (::statvfs(folder.constData(), &v) == 0 && (v.f_flag & ST_RDONLY)) return tr("The place “%1” is on can’t be written to, so it can’t be taken away from there.").arg(i.name());
    if (::access(folder.constData(), W_OK) != 0) return tr("“%1” is in a folder that isn’t yours, so it can’t be taken away from there.").arg(i.name());
    return {};
}
// Deletes the file that's open as fd, if its name still means it
QString removeFile(const Item &i, int fd)
{
    const QByteArray path = QFile::encodeName(i.path);
    struct stat st{}, open{};
    if (::fstat(fd, &open) != 0 || ::lstat(path.constData(), &st) != 0 || st.st_dev != open.st_dev || st.st_ino != open.st_ino)
        return tr("“%1” has changed since it was checked. Check it again.").arg(i.name());
    if (::unlink(path.constData()) != 0) return tr("“%1” couldn’t be deleted.").arg(i.name());
    return {};
}
// The file, open to read, when it can be taken away and is still the one that was looked at
int openToTake(const Item &i, QString *why)
{
    *why = cantGo(i);
    if (!why->isEmpty()) return -1;
    const int fd = ::open(QFile::encodeName(i.path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    struct stat st{};
    if (fd < 0 || ::fstat(fd, &st) != 0) *why = tr("“%1” can’t be reached any more.").arg(i.name());
    else if (!sameFile(i, st)) *why = tr("“%1” has changed since it was checked. Check it again.").arg(i.name());
    if (why->isEmpty()) return fd;
    if (fd >= 0) ::close(fd);
    return -1;
}

QJsonObject marksOf(const QString &path)
{
    QJsonObject o;
    for (const char *m : {zirah::once::kMarkUrl, zirah::once::kMarkPage, zirah::once::kMarkSavedBy, zirah::once::kMarkMailFrom, zirah::once::kMarkNewSender, zirah::once::kMarkWhen})
        if (const QString v = zirah::once::readMark(path, m); !v.isEmpty()) o.insert(QString::fromLatin1(m), v.left(2000));
    return o;
}

// A thread for what takes a while, then the answer where it was asked
template<typename Result>
void aside(QObject *here, const std::function<Result()> &work, const std::function<void(const Result &)> &then)
{
    auto result = std::make_shared<Result>();
    QThread *thread = QThread::create([work, result] { *result = work(); });
    QObject::connect(thread, &QThread::finished, here, [thread, result, then] {
        thread->deleteLater();
        then(*result);
    });
    thread->start();
}
}   // namespace

Service::Service(QObject *parent) : QObject(parent)
{
    QDBusConnection::systemBus().connect(QStringLiteral("org.zirah.Viruses"), QStringLiteral("/org/zirah/Viruses"), QStringLiteral("org.zirah.Viruses1"), QStringLiteral("Changed"), this,
                                         SLOT(serviceChanged()));
    QDBusConnection::systemBus().connect(QStringLiteral("org.zirah.Updates"), QStringLiteral("/org/zirah/Updates"), QStringLiteral("org.zirah.Updates1"), QStringLiteral("Changed"), this,
                                         SLOT(serviceChanged()));
    m_soon.setSingleShot(true);
    m_soon.setInterval(120);
    connect(&m_soon, &QTimer::timeout, this, &Service::refresh);
    m_addonPoll.setInterval(1000);
    connect(&m_addonPoll, &QTimer::timeout, this, &Service::askAddon);
}

void Service::serviceChanged() { if (!m_soon.isActive()) m_soon.start(); }

void Service::refresh()
{
    askInfo();
    askAddon();
}

void Service::askInfo()
{
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call("Info"), 20000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        m_known = true;
        if (!r.isError()) m_info = QJsonDocument::fromJson(r.value().toUtf8()).object().toVariantMap();
        emit changed();
    });
    auto *a = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call("Away"), 20000), this);
    connect(a, &QDBusPendingCallWatcher::finished, this, [this, a] {
        a->deleteLater();
        const QDBusPendingReply<QString> r = *a;
        if (!r.isError()) m_away = QJsonDocument::fromJson(r.value().toUtf8()).array().toVariantList();
        emit changed();
    });
}

void Service::askAddon()
{
    // Only sealed Zirah has add-ons (src/updated)
    if (!QFileInfo::exists(QStringLiteral("/usr/lib/sysupdate.d"))) {
        m_addon = {{"system", false}};
        return;
    }
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(updates("Addons"), 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        QVariantMap out{{"system", true}, {"offered", false}, {"error", m_addon.value(QStringLiteral("error"))}};
        if (!r.isError()) {
            for (const QJsonValue &v : QJsonDocument::fromJson(r.value().toUtf8()).array()) {
                const QJsonObject o = v.toObject();
                if (o.value(QLatin1String("name")).toString() != QLatin1String(kAddon)) continue;
                const QString state = o.value(QLatin1String("state")).toString(), error = o.value(QLatin1String("error")).toString();
                const int progress = o.contains(QLatin1String("progress")) ? o.value(QLatin1String("progress")).toInt()
                                                                           : o.value(QLatin1String("job")).toObject().value(QLatin1String("progress")).toInt();
                out.insert("offered", o.value(QLatin1String("published")).toBool() || o.value(QLatin1String("installed")).toBool() || o.value(QLatin1String("merged")).toBool());
                out.insert("state", state);
                out.insert("progress", progress);
                out.insert("size", o.value(QLatin1String("downloadSize")).toDouble());
                if (!error.isEmpty()) out.insert("error", error);
                else if (state == QLatin1String("on")) out.remove("error");
            }
        }
        const QString state = out.value("state").toString();
        const qint64 since = QDateTime::currentMSecsSinceEpoch() - m_gettingSince;
        if (m_getting && (state == QLatin1String("on") || !out.value("error").toString().isEmpty())) m_getting = false;
        else if (m_getting && since > 20000 && (state == QLatin1String("waiting") || state == QLatin1String("ready"))) {
            m_getting = false;
            out.insert("state", "restart");
        } else if (m_getting && since > 60000 && state != QLatin1String("installing") && state != QLatin1String("waiting") && state != QLatin1String("ready")) {
            m_getting = false;
            out.insert("error", tr("The checker couldn’t be fetched."));
        }
        out.insert("getting", m_getting);
        if (m_getting) { if (!m_addonPoll.isActive()) m_addonPoll.start(); }
        else m_addonPoll.stop();
        const bool was = m_info.value(QStringLiteral("engine")).toBool();
        m_addon = out;
        emit changed();
        if (state == QLatin1String("on") && !was) askInfo();
    });
}

void Service::getAddon()
{
    QDBusMessage m = updates("InstallAddon");
    m << QString::fromLatin1(kAddon);
    m.setInteractiveAuthorizationAllowed(true);
    m_addon.insert("error", QString());
    m_addon.insert("getting", true);
    emit changed();
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        if (w->isError()) {
            m_addon.insert("getting", false);
            m_addon.insert("error", wantedPassword(w->error()) ? tr("Not fetched: an administrator’s password is needed for add-ons.")
                                                               : tr("Not fetched: Zirah’s updates didn’t answer."));
            emit changed();
            return;
        }
        m_getting = true;
        m_gettingSince = QDateTime::currentMSecsSinceEpoch();
        askAddon();
    });
}

void Service::removeAddon(const std::function<void(const QString &)> &then)
{
    QDBusMessage m = updates("RemoveAddon");
    m << QString::fromLatin1(kAddon);
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, then] {
        w->deleteLater();
        if (w->isError()) {
            then(wantedPassword(w->error()) ? tr("Not removed: an administrator’s password is needed.") : tr("Not removed: Zirah’s updates didn’t answer."));
            return;
        }
        // Its list goes at once; the checker itself when the computer restarts
        QDBusConnection::systemBus().asyncCall(call("RemoveList"), 20000);
        then({});
        refresh();
    });
}

void Service::fetch(bool force, const std::function<void(const QString &)> &then)
{
    QDBusMessage m = call("FetchList");
    m << force;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 30000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, then] {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        const QString answer = r.isError() ? QStringLiteral("failed") : r.value();
        // (so "fetching" is known before anyone asks how far it is)
        if (answer == QLatin1String("started")) m_info.insert("fetching", true);
        if (then) then(answer);
        askInfo();
    });
}

void Service::stopFetch() { QDBusConnection::systemBus().asyncCall(call("StopFetch"), 20000); }

namespace
{
struct Outcome
{
    int done = 0;
    QString why, where;
};
}

void Service::lockAway(const QList<Item> &items, const std::function<void(int, const QString &)> &then)
{
    aside<Outcome>(this, [items] {
        Outcome out;
        for (const Item &i : items) {
            QString why;
            const Fd f(openToTake(i, &why));
            if (f.fd >= 0) {
                QDBusMessage m = call("LockAway");
                m << QVariant::fromValue(QDBusUnixFileDescriptor(f.fd))
                  << QString::fromUtf8(QJsonDocument(QJsonObject{{"name", i.name()}, {"place", i.folder()}, {"virus", i.virus}, {"marks", marksOf(i.path)}}).toJson(QJsonDocument::Compact));
                const QDBusReply<QString> r = QDBusConnection::systemBus().call(m, QDBus::Block, 20 * 60 * 1000);
                if (!r.isValid()) {
                    why = r.error().type() == QDBusError::Failed || r.error().type() == QDBusError::LimitsExceeded ? r.error().message() : tr("“%1” couldn’t be locked away.").arg(i.name());
                } else if (why = removeFile(i, f.fd); !why.isEmpty()) {
                    // It's still there, so the copy says nothing true
                    QDBusMessage d = call("DeleteNow");
                    d << r.value();
                    QDBusConnection::systemBus().call(d, QDBus::Block, 20000);
                }
            }
            if (why.isEmpty()) ++out.done;
            else if (out.why.isEmpty()) out.why = why;
        }
        return out;
    }, [this, then](const Outcome &o) {
        then(o.done, o.why);
        refresh();
    });
}

void Service::deleteFiles(const QList<Item> &items, const std::function<void(int, const QString &)> &then)
{
    aside<Outcome>(this, [items] {
        Outcome out;
        for (const Item &i : items) {
            QString why;
            const Fd f(openToTake(i, &why));
            if (f.fd >= 0) why = removeFile(i, f.fd);
            if (why.isEmpty()) ++out.done;
            else if (out.why.isEmpty()) out.why = why;
        }
        return out;
    }, [then](const Outcome &o) { then(o.done, o.why); });
}

void Service::putBack(const QString &id, const std::function<void(const QString &, const QString &)> &then)
{
    QVariantMap about;
    for (const QVariant &v : std::as_const(m_away))
        if (v.toMap().value(QStringLiteral("id")).toString() == id) about = v.toMap();
    QDBusMessage m = call("PutBack");
    m << id;
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, then, about, id] {
        w->deleteLater();
        const QDBusPendingReply<QDBusUnixFileDescriptor> r = *w;
        if (r.isError()) {
            then({}, wantedPassword(r.error()) ? tr("Not put back: it needs your password.") : r.error().type() == QDBusError::Failed ? r.error().message() : tr("It couldn’t be put back."));
            return;
        }
        const QDBusUnixFileDescriptor file = r.value();
        aside<Outcome>(this, [file, about, id] {
            Outcome out;
            const QString name = plain(about.value(QStringLiteral("name")).toString().section(u'/', -1), 255);
            QString place = about.value(QStringLiteral("place")).toString();
            if (!place.startsWith(u'/') || !QFileInfo(place).isDir() || ::access(QFile::encodeName(place).constData(), W_OK) != 0)
                place = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
            QDir().mkpath(place);
            // Never over another file
            const QString base = name.isEmpty() || name.startsWith(u'.') ? QStringLiteral("file") + name : name;
            const qsizetype dot = base.lastIndexOf(u'.');
            Fd to;
            for (int n = 1; n < 1000 && to.fd < 0; ++n) {
                out.where = place + u'/' + (n == 1 ? base : dot > 0 ? base.left(dot) + QStringLiteral(" (%1)").arg(n) + base.mid(dot) : base + QStringLiteral(" (%1)").arg(n));
                to.reset(::open(QFile::encodeName(out.where).constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600));
                if (to.fd < 0 && errno != EEXIST) break;
            }
            bool ok = to.fd >= 0;
            QByteArray part(1 << 18, Qt::Uninitialized);
            while (ok) {
                const ssize_t n = ::read(file.fileDescriptor(), part.data(), size_t(part.size()));
                if (n < 0 && errno == EINTR) continue;
                if (n <= 0) {
                    ok = n == 0;
                    break;
                }
                for (ssize_t at = 0; ok && at < n;) {
                    const ssize_t wrote = ::write(to.fd, part.constData() + at, size_t(n - at));
                    if (wrote < 0 && errno == EINTR) continue;
                    ok = wrote > 0;
                    at += wrote;
                }
            }
            if (ok) ok = ::fsync(to.fd) == 0;
            if (!ok) {
                if (to.fd >= 0) ::unlink(QFile::encodeName(out.where).constData());
                out.where.clear();
                out.why = tr("It couldn’t be written back. It’s still locked away.");
                return out;
            }
            // As it was: who may read it (never "run it"), and where it came from
            ::fchmod(to.fd, mode_t(about.value(QStringLiteral("mode")).toInt()) & 0666);
            const QVariantMap marks = about.value(QStringLiteral("marks")).toMap();
            for (const char *mark : {zirah::once::kMarkUrl, zirah::once::kMarkPage, zirah::once::kMarkSavedBy, zirah::once::kMarkMailFrom, zirah::once::kMarkNewSender, zirah::once::kMarkWhen})
                if (const QString v = marks.value(QString::fromLatin1(mark)).toString(); !v.isEmpty()) zirah::once::setMark(out.where, mark, v);
            QDBusMessage d = call("DeleteNow");
            d << id;
            QDBusConnection::systemBus().call(d, QDBus::Block, 20000);
            return out;
        }, [this, then](const Outcome &o) {
            then(o.where, o.why);
            refresh();
        });
    });
}

void Service::deleteNow(const QString &id, const std::function<void(const QString &)> &then)
{
    QDBusMessage m = call("DeleteNow");
    m << id;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 20000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, then] {
        w->deleteLater();
        then(w->isError() ? tr("It couldn’t be deleted.") : QString());
        refresh();
    });
}
}   // namespace zirah::viruses
