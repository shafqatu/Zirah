#include "server.h"
#include "languages.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QSaveFile>

#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace zirah::spell
{
namespace
{
constexpr qsizetype kMaxLine = 1 << 20;      // a question's longest line
constexpr int kMaxWords = 4000;              // words in one "check"
constexpr int kMaxClients = 64;
}

Server::Server(const QString &config, const QString &home, const QString &dictDir, const QString &catalog, QObject *parent)
    : QObject(parent), m_config(config), m_home(home), m_engine(dictDir), m_words(config + QStringLiteral("/spelling"), home)
{
    // (the catalog is part of the sealed system: it changes only with an update, which restarts us)
    m_engine.setPacks(Engine::catalogPacks(catalog));
    m_words.load();
    m_words.sync();
    m_engine.setOwnWords(m_words.words());
    readOff();
    readSettings();

    // shell.json (the languages, Check spelling as I write, English's spelling)
    // and Office's and Firefox's lists. Both are written anew by renaming, so
    // their folders are watched; a moment's wait gathers a burst of changes
    m_settingsTimer.setSingleShot(true);
    m_settingsTimer.setInterval(300);
    connect(&m_settingsTimer, &QTimer::timeout, this, [this] {
        const QStringList before = m_engine.codes();
        const bool on = m_on;
        const QJsonArray langs = m_engine.describe();
        readSettings();
        if (before != m_engine.codes() || on != m_on || langs != m_engine.describe()) broadcast();
    });
    m_syncTimer.setSingleShot(true);
    m_syncTimer.setInterval(500);
    connect(&m_syncTimer, &QTimer::timeout, this, [this] {
        if (m_words.sync()) {
            m_engine.setOwnWords(m_words.words());
            broadcast();
        }
        for (const QString &p : m_words.watched())
            if (!m_watcher.files().contains(p) && !m_watcher.directories().contains(p)) m_watcher.addPath(p);
    });
    QDir().mkpath(m_config);
    m_watcher.addPath(m_config);
    for (const QString &p : m_words.watched()) m_watcher.addPath(p);
    const auto changed = [this](const QString &path) {
        if (path == m_config || path.endsWith(QLatin1String("shell.json"))) m_settingsTimer.start();
        else m_syncTimer.start();
    };
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, changed);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, changed);

    m_idle.setSingleShot(true);
    m_idle.setInterval(120000);
    connect(&m_idle, &QTimer::timeout, qApp, &QCoreApplication::quit);
    m_idle.start();
}

void Server::setIdle(int ms)
{
    m_idle.stop();
    if (ms > 0) {
        m_idle.setInterval(ms);
        if (m_clients.isEmpty()) m_idle.start();
    }
}

bool Server::listen(const QString &path)
{
    // Socket activation: systemd hands the listening socket over as fd 3
    if (qEnvironmentVariableIntValue("LISTEN_PID") == int(::getpid()) && qEnvironmentVariableIntValue("LISTEN_FDS") >= 1) {
        qunsetenv("LISTEN_PID");
        qunsetenv("LISTEN_FDS");
        qunsetenv("LISTEN_FDNAMES");
        if (!listenHandedOver(3)) return false;
    } else {
        QDir().mkpath(QFileInfo(path).path());
        QFile::setPermissions(QFileInfo(path).path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QLocalServer::removeServer(path);
        m_server->setSocketOptions(QLocalServer::UserAccessOption);
        if (!m_server->listen(path)) return false;
    }
    connect(m_server, &QLocalServer::newConnection, this, &Server::onConnection);
    return true;
}

bool Server::listenHandedOver(int fd)
{
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    if (!m_server->listen(qintptr(fd))) return false;
    m_activated = true;
    return true;
}

Server::~Server()
{
    // The clients' sockets go with m_server, after m_clients is gone: their
    // "disconnected" must not reach a server that's half taken apart
    for (QLocalSocket *s : std::as_const(m_clients)) s->disconnect(this);
    m_clients.clear();
    // Our own socket is closed (and its file removed); systemd's is left as it
    // is, for the next app to start us again (we're quitting: nothing leaks)
    if (!m_activated) delete m_server;
}

void Server::readSettings()
{
    QFile f(m_config + QStringLiteral("/shell.json"));
    QByteArray all;
    if (f.open(QIODevice::ReadOnly)) all = f.readAll();
    const QJsonObject prefs = QJsonDocument::fromJson(all).object().value(QLatin1String("prefs")).toObject();
    QStringList codes = prefs.value(QLatin1String("region.languages")).toString().split(u':', Qt::SkipEmptyParts);
    if (codes.isEmpty()) {
        // Not chosen yet: the session's own (C.UTF-8 is plain English)
        codes = qEnvironmentVariable("LANGUAGE").split(u':', Qt::SkipEmptyParts);
        if (codes.isEmpty()) codes << qEnvironmentVariable("LANG").section(u'.', 0, 0);
        for (QString &c : codes)
            if (c.isEmpty() || c == QLatin1String("C") || c == QLatin1String("POSIX")) c = QStringLiteral("en_US");
    }
    m_on = prefs.value(QLatin1String("spelling.on")).toBool(true);
    QString english = prefs.value(QLatin1String("spelling.english")).toString();
    if (english == QLatin1String("auto")) english.clear();
    m_engine.setLanguages(codes, english, m_engine.listArrived());
}

void Server::readOff()
{
    QFile f(m_config + QStringLiteral("/spelling/off.json"));
    m_off = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).array() : QJsonArray();
}

void Server::saveOff() const
{
    QDir().mkpath(m_config + QStringLiteral("/spelling"));
    QSaveFile f(m_config + QStringLiteral("/spelling/off.json"));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(m_off).toJson(QJsonDocument::Indented));
    f.commit();
}

void Server::onConnection()
{
    while (QLocalSocket *s = m_server->nextPendingConnection()) {
        if (m_clients.size() >= kMaxClients) {
            s->abort();
            s->deleteLater();
            continue;
        }
        m_idle.stop();
        m_clients << s;
        connect(s, &QLocalSocket::readyRead, this, [this, s] { onReadable(s); });
        connect(s, &QLocalSocket::disconnected, this, [this, s] {
            m_clients.removeAll(s);
            m_buffers.remove(s);
            s->deleteLater();
            if (m_clients.isEmpty() && m_idle.interval() > 0) m_idle.start();
        });
    }
}

bool Server::isControlPanel(QLocalSocket *s) const
{
    // Who's at the other end: Control Panel alone sees and removes the words
    // (a walled app such as Mail only adds them). Run from a build folder,
    // anyone may (tests).
    if (!QCoreApplication::applicationFilePath().startsWith(QLatin1String("/usr/"))) return true;
    ucred cred{};
    socklen_t len = sizeof cred;
    if (::getsockopt(int(s->socketDescriptor()), SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.uid != ::getuid()) return false;
    const QString exe = QFileInfo(QStringLiteral("/proc/%1/exe").arg(cred.pid)).symLinkTarget();
    return exe == QLatin1String("/usr/bin/zirah-control-panel");
}

void Server::onReadable(QLocalSocket *s)
{
    QByteArray &buf = m_buffers[s];
    buf += s->readAll();
    if (buf.size() > kMaxLine) {
        s->abort();
        return;
    }
    qsizetype nl;
    while ((nl = buf.indexOf('\n')) >= 0) {
        const QByteArray line = buf.left(nl);
        buf.remove(0, nl + 1);
        const QJsonObject q = QJsonDocument::fromJson(line).object();
        if (q.isEmpty()) continue;
        QJsonObject a = handle(q, q.value(QLatin1String("op")).toString() == QLatin1String("words") || q.value(QLatin1String("op")).toString() == QLatin1String("remove")
                                      ? isControlPanel(s) : false);
        if (q.contains(QLatin1String("id"))) a.insert(QStringLiteral("id"), q.value(QLatin1String("id")));
        s->write(QJsonDocument(a).toJson(QJsonDocument::Compact) + '\n');
    }
}

void Server::broadcast()
{
    // After the answer to the question that changed things (and once for several)
    if (m_broadcastSoon) return;
    m_broadcastSoon = true;
    QTimer::singleShot(0, this, [this] {
        m_broadcastSoon = false;
        const QByteArray line = QJsonDocument(QJsonObject{{"op", "changed"}}).toJson(QJsonDocument::Compact) + '\n';
        for (QLocalSocket *s : std::as_const(m_clients)) s->write(line);
    });
}

QJsonObject Server::handle(const QJsonObject &q, bool controlPanel)
{
    const QString op = q.value(QLatin1String("op")).toString();
    if (op == QLatin1String("hello")) {
        // A language's pack may have come since (it joins /usr while Zirah runs)
        if (m_engine.listArrived()) readSettings();
        QJsonArray off;
        for (const QJsonValue &v : std::as_const(m_off))
            off.append(QJsonObject{{"field", v.toObject().value(QLatin1String("field"))}, {"place", v.toObject().value(QLatin1String("place"))}});
        return QJsonObject{{"on", m_on}, {"langs", m_engine.describe()}, {"off", off}};
    }
    if (op == QLatin1String("check")) {
        QJsonArray bad, unchecked;
        const QJsonArray words = q.value(QLatin1String("words")).toArray();
        if (m_on) {
            for (int i = 0; i < words.size() && i < kMaxWords; ++i) {
                const QString w = words.at(i).toString();
                if (!m_engine.right(w)) bad.append(i);
                else if (const QString as = m_engine.looksLike(w); !as.isEmpty()) unchecked.append(QJsonArray{i, as});
            }
        }
        return QJsonObject{{"bad", bad}, {"unchecked", unchecked}};
    }
    if (op == QLatin1String("suggest")) {
        const QString w = q.value(QLatin1String("word")).toString().left(100);
        return QJsonObject{{"words", QJsonArray::fromStringList(m_engine.suggest(w))}, {"in", QJsonArray::fromStringList(m_engine.checkedIn(w))}};
    }
    if (op == QLatin1String("add")) {
        const bool ok = m_words.add(q.value(QLatin1String("word")).toString(), q.value(QLatin1String("app")).toString().left(40));
        if (ok) {
            m_engine.setOwnWords(m_words.words());
            broadcast();
        }
        return QJsonObject{{"ok", ok}};
    }
    if (op == QLatin1String("off")) {
        const QString field = q.value(QLatin1String("field")).toString().left(100);
        if (field.isEmpty()) return QJsonObject{{"ok", false}};
        QJsonArray kept;
        for (const QJsonValue &v : std::as_const(m_off))
            if (v.toObject().value(QLatin1String("field")).toString() != field) kept.append(v);
        if (q.value(QLatin1String("off")).toBool())
            kept.append(QJsonObject{{"field", field}, {"place", q.value(QLatin1String("place")).toString().left(120)},
                                    {"since", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}});
        m_off = kept;
        saveOff();
        broadcast();
        return QJsonObject{{"ok", true}};
    }
    if (op == QLatin1String("words")) {
        if (!controlPanel) return QJsonObject{{"error", "Only Control Panel"}};
        QJsonArray out;
        for (const OwnWords::Entry &e : m_words.entries())
            out.append(QJsonObject{{"word", e.word}, {"app", e.app}, {"when", e.when.toUTC().toString(Qt::ISODate)}});
        return QJsonObject{{"words", out}};
    }
    if (op == QLatin1String("remove")) {
        if (!controlPanel) return QJsonObject{{"error", "Only Control Panel"}};
        const bool ok = m_words.remove(q.value(QLatin1String("word")).toString());
        m_engine.setOwnWords(m_words.words());
        broadcast();
        return QJsonObject{{"ok", ok}};
    }
    if (op == QLatin1String("kinds")) {
        // Control Panel's "Add a language": what spelling a language would have
        // (ok: everywhere; apps: in Zirah's apps only; none: no free list;
        // unneeded: nothing to check), and the pack its list comes in
        QJsonArray out;
        const QJsonArray codes = q.value(QLatin1String("codes")).toArray();
        for (int i = 0; i < codes.size() && i < 1000; ++i) {
            const QString code = codes.at(i).toString().left(20);
            const Language *l = languageFor(code);
            const QString kind = !l || l->kind == Kind::None ? QStringLiteral("none")
                               : l->kind == Kind::Unneeded ? QStringLiteral("unneeded")
                               : l->kind == Kind::Voikko ? QStringLiteral("apps") : QStringLiteral("ok");
            out.append(QJsonObject{{"code", code}, {"kind", kind}, {"pack", l ? QString::fromLatin1(l->pack) : QString()}});
        }
        return QJsonObject{{"kinds", out}};
    }
    return QJsonObject{{"error", "Unknown"}};
}

}   // namespace zirah::spell
