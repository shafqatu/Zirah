// zirah-mac: see macd.h
#include "macd.h"
#include "trust.hpp"

#include <QDateTime>
#include <QElapsedTimer>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSocketNotifier>
#include <QTimer>

#include <cerrno>
#include <cmath>
#include <cstring>
#include <csignal>
#include <ctime>
#include <poll.h>
#include <sys/signalfd.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <linux/vm_sockets.h>

namespace zirahmac
{
static const char RUN[] = "/run/zirah-mac";
static constexpr unsigned PORT = 700;            // the Mac app's; this end calls from below 1024 too
static constexpr qsizetype MAX_LINE = 48 << 20;  // a 16 MB picture, as base64, and room

// ---------------------------------------------------------------- Line

Line::Line(int fd, QObject *parent) : QObject(parent), m_fd(fd)
{
    m_read = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    m_write = new QSocketNotifier(fd, QSocketNotifier::Write, this);
    m_write->setEnabled(false);
    connect(m_read, &QSocketNotifier::activated, this, &Line::readSome);
    connect(m_write, &QSocketNotifier::activated, this, &Line::writeSome);
}

Line::~Line()
{
    if (m_fd >= 0) ::close(m_fd);
}

void Line::send(const QJsonObject &o)
{
    if (m_fd < 0) return;
    m_out += QJsonDocument(o).toJson(QJsonDocument::Compact);
    m_out += '\n';
    if (m_out.size() > 4 * MAX_LINE) { close(); return; }   // nobody reads: give up
    writeSome();
}

void Line::writeSome()
{
    while (m_fd >= 0 && !m_out.isEmpty()) {
        const ssize_t n = ::send(m_fd, m_out.constData(), size_t(m_out.size()), MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n > 0) { m_out.remove(0, n); continue; }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) break;
        close();
        return;
    }
    if (m_write) m_write->setEnabled(m_fd >= 0 && !m_out.isEmpty());
}

void Line::flush(int ms)
{
    QElapsedTimer t;
    t.start();
    while (m_fd >= 0 && !m_out.isEmpty() && t.elapsed() < ms) {
        pollfd p{m_fd, POLLOUT, 0};
        ::poll(&p, 1, 20);
        writeSome();
    }
}

void Line::readSome()
{
    char buf[65536];
    for (;;) {
        const ssize_t n = ::recv(m_fd, buf, sizeof buf, MSG_DONTWAIT);
        if (n > 0) { m_in.append(buf, n); continue; }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) break;
        close();   // 0: the other end closed
        return;
    }
    qsizetype nl;
    while (m_fd >= 0 && (nl = m_in.indexOf('\n')) >= 0) {
        const QByteArray line = m_in.left(nl);
        m_in.remove(0, nl + 1);
        const QJsonDocument d = QJsonDocument::fromJson(line);
        if (d.isObject()) emit message(d.object());
    }
    if (m_in.size() > MAX_LINE) close();
}

void Line::close()
{
    if (m_fd < 0) return;
    delete m_read; m_read = nullptr;
    delete m_write; m_write = nullptr;
    ::close(m_fd);
    m_fd = -1;
    emit closed();
}

// ---------------------------------------------------------------- Service

Service::Service(QObject *parent) : QObject(parent) {}

static QString zirahVersion()
{
    QFile f(QStringLiteral("/etc/os-release"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    QString version;
    for (const QByteArray &l : f.readAll().split('\n')) {
        const QString s = QString::fromUtf8(l);
        if (s.startsWith(QLatin1String("IMAGE_VERSION="))) return s.mid(14).remove(QLatin1Char('"'));
        if (s.startsWith(QLatin1String("VERSION_ID="))) version = s.mid(11).remove(QLatin1Char('"'));
    }
    return version;
}

QString Service::start()
{
    ::umask(022);
    QDir().mkpath(QString::fromLatin1(RUN));
    // Shutting down or restarting: the Mac app is told which (it starts the
    // machine again after a restart: Apple's machines stop instead)
    sigset_t term;
    sigemptyset(&term);
    sigaddset(&term, SIGTERM);
    sigaddset(&term, SIGINT);
    sigprocmask(SIG_BLOCK, &term, nullptr);
    m_signals = ::signalfd(-1, &term, SFD_NONBLOCK | SFD_CLOEXEC);
    if (m_signals >= 0) {
        auto *n = new QSocketNotifier(m_signals, QSocketNotifier::Read, this);
        connect(n, &QSocketNotifier::activated, this, &Service::stopping);
    }
    mountShares();

    // The Mac app: this service calls it (it never calls in, see dialHost)
    {
        const int probe = ::socket(AF_VSOCK, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (probe < 0) return QStringLiteral("no vsock: %1").arg(QString::fromLocal8Bit(strerror(errno)));
        ::close(probe);
    }
    m_redial = new QTimer(this);
    m_redial->setSingleShot(true);
    connect(m_redial, &QTimer::timeout, this, &Service::dialHost);
    dialHost();

    // The desktop's door (the shell only)
    const QString path = QString::fromLatin1(RUN) + QStringLiteral("/session.sock");
    QLocalServer::removeServer(path);
    m_sessions = new QLocalServer(this);
    m_sessions->setSocketOptions(QLocalServer::WorldAccessOption);
    if (!m_sessions->listen(path)) return QStringLiteral("%1: %2").arg(path, m_sessions->errorString());
    connect(m_sessions, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *s = m_sessions->nextPendingConnection()) {
            if (!zirah_trust::peer_is_protected(int(s->socketDescriptor()), zirah_trust::protected_program::shell)) {
                qInfo("zirah-mac: turned away a program that isn't the shell");
                s->abort();
                s->deleteLater();
                continue;
            }
            m_trusted << s;
            connect(s, &QLocalSocket::disconnected, this, [this, s] { m_trusted.removeAll(s); s->deleteLater(); });
            connect(s, &QLocalSocket::readyRead, this, [this, s] {
                while (s->canReadLine()) {
                    const QJsonDocument d = QJsonDocument::fromJson(s->readLine(MAX_LINE));
                    if (d.isObject()) fromSession(s, d.object());
                }
                if (s->bytesAvailable() > MAX_LINE) s->abort();
            });
        }
    });

    m_state = QJsonObject{{QStringLiteral("connected"), false}};
    writeHostFile();
    qInfo("zirah-mac: calling the Mac app on vsock port %u", PORT);
    return {};
}

void Service::mountShares()
{
    struct Share { const char *tag, *dir; unsigned long flags; };
    static const Share shares[] = {
        {"mac", "/run/zirah-mac/folders", MS_NOSUID | MS_NODEV},
        {"zirah-drops", "/run/zirah-mac/drops", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC},
    };
    for (const Share &s : shares) {
        ::mkdir(s.dir, 0755);
        if (::mount(s.tag, s.dir, "virtiofs", s.flags, nullptr) < 0 && errno != EBUSY)
            qInfo("zirah-mac: no %s share (%s)", s.tag, strerror(errno));
    }
}

// The Mac app listens; this calls it, from a port below 1024 (only root may
// bind one), which is how the app knows it's this service calling. The app
// never calls in: its calls into a Zirah with nothing listening yet corrupted
// Zirah's memory (Apple's framework with Linux 6.12, 16 Dec 2026).
void Service::dialHost()
{
    if (m_host || m_dialing >= 0) return;
    const int fd = ::socket(AF_VSOCK, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) { m_redial->start(2000); return; }
    sockaddr_vm self{};
    self.svm_family = AF_VSOCK;
    self.svm_cid = VMADDR_CID_ANY;
    bool bound = false;
    for (unsigned p = PORT; p > PORT - 100 && !bound; --p) {   // the last call's port may still be held
        self.svm_port = p;
        bound = ::bind(fd, reinterpret_cast<sockaddr *>(&self), sizeof self) == 0;
    }
    if (!bound) {
        qInfo("zirah-mac: no port below 1024 to call from (%s)", strerror(errno));
        ::close(fd);
        m_redial->start(5000);
        return;
    }
    sockaddr_vm host{};
    host.svm_family = AF_VSOCK;
    host.svm_cid = VMADDR_CID_HOST;
    host.svm_port = PORT;
    if (::connect(fd, reinterpret_cast<sockaddr *>(&host), sizeof host) == 0) { hostConnected(fd); return; }
    if (errno != EINPROGRESS) { ::close(fd); m_redial->start(2000); return; }
    m_dialing = fd;
    m_dial = new QSocketNotifier(fd, QSocketNotifier::Write, this);
    connect(m_dial, &QSocketNotifier::activated, this, [this] {
        const int fd = m_dialing;
        m_dial->setEnabled(false);
        m_dial->deleteLater();
        m_dial = nullptr;
        m_dialing = -1;
        int err = 0;
        socklen_t len = sizeof err;
        if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) < 0 || err != 0) {
            ::close(fd);
            m_redial->start(2000);     // the app isn't listening yet
            return;
        }
        hostConnected(fd);
    });
}

void Service::hostConnected(int fd)
{
    m_host = new Line(fd, this);
    Line *line = m_host;
    connect(line, &Line::message, this, &Service::fromHost);
    connect(line, &Line::closed, this, [this, line] {
        if (m_host != line) return;
        m_host->deleteLater();
        m_host = nullptr;
        m_state.insert(QStringLiteral("connected"), false);
        writeHostFile();
        toSessions(QJsonObject{{QStringLiteral("t"), QStringLiteral("host")}, {QStringLiteral("connected"), false}});
        // The app quit (saving this machine), restarted, or was restored: call again
        m_redial->start(500);
    });
    qInfo("zirah-mac: the Mac app is here");
}

void Service::toHost(const QJsonObject &o)
{
    if (m_host) m_host->send(o);
}

void Service::toSessions(const QJsonObject &o)
{
    const QByteArray line = QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
    for (QLocalSocket *s : std::as_const(m_trusted)) s->write(line);
}

void Service::fromHost(const QJsonObject &o)
{
    const QString t = o.value(QLatin1String("t")).toString();
    if (t == QLatin1String("hello")) {
        hostSettings(o);
        toHost(QJsonObject{{QStringLiteral("t"), QStringLiteral("hello")},
                           {QStringLiteral("zirah"), zirahVersion()},
                           {QStringLiteral("desktop"), !m_trusted.isEmpty()}});
    } else if (t == QLatin1String("settings")) {
        hostSettings(o);
    } else if (t == QLatin1String("time")) {
        setClock(qint64(o.value(QLatin1String("ms")).toDouble()));
    } else if (t == QLatin1String("shutdown") || t == QLatin1String("restart")) {
        qInfo("zirah-mac: the Mac asked to %s", qPrintable(t));
        QProcess::startDetached(QStringLiteral("/usr/bin/systemctl"),
                                {t == QLatin1String("shutdown") ? QStringLiteral("poweroff") : QStringLiteral("reboot")});
    } else if (t == QLatin1String("window")) {
        m_window = o;
        toSessions(o);
    } else if (t == QLatin1String("clip")) {
        if (m_state.value(QLatin1String("clipboard")).toBool(true)) toSessions(o);
    } else if (t == QLatin1String("drop")) {
        if (m_state.value(QLatin1String("drops")).toBool(true)) toSessions(o);
    } else if (t == QLatin1String("sync")) {
        // Before the Mac app saves the machine (Quit): what's written is on the disk file
        ::sync();
        toHost(QJsonObject{{QStringLiteral("t"), QStringLiteral("synced")}});
    } else if (t == QLatin1String("ping")) {
        toHost(QJsonObject{{QStringLiteral("t"), QStringLiteral("pong")}});
    }
}

void Service::fromSession(QLocalSocket *s, const QJsonObject &o)
{
    const QString t = o.value(QLatin1String("t")).toString();
    if (t == QLatin1String("hello")) {
        QJsonObject settings = m_state;
        settings.insert(QStringLiteral("t"), QStringLiteral("settings"));
        s->write(QJsonDocument(settings).toJson(QJsonDocument::Compact) + '\n');
        if (!m_window.isEmpty()) s->write(QJsonDocument(m_window).toJson(QJsonDocument::Compact) + '\n');
        toHost(QJsonObject{{QStringLiteral("t"), QStringLiteral("desktop")}, {QStringLiteral("here"), true}});
        return;
    }
    static const QStringList toMac{QStringLiteral("clip"), QStringLiteral("pause"), QStringLiteral("leaveFullScreen"),
                                   QStringLiteral("look"), QStringLiteral("dropped")};
    if (!toMac.contains(t)) return;
    if (t == QLatin1String("clip") && !m_state.value(QLatin1String("clipboard")).toBool(true)) return;
    toHost(o);
}

// What the Mac said, checked one by one: nothing else gets into host.json
void Service::hostSettings(const QJsonObject &o)
{
    const QString oldZone = m_state.value(QLatin1String("timeZone")).toString();
    const auto boolean = [&](const char *key) {
        const QJsonValue v = o.value(QLatin1String(key));
        if (v.isBool()) m_state.insert(QLatin1String(key), v);
    };
    const auto text = [&](const char *key, const QRegularExpression &re) {
        const QJsonValue v = o.value(QLatin1String(key));
        if (v.isString() && re.match(v.toString()).hasMatch()) m_state.insert(QLatin1String(key), v);
    };
    if (const double s = o.value(QLatin1String("scale")).toDouble(); s >= 1 && s <= 3)
        m_state.insert(QStringLiteral("scale"), std::round(s * 4) / 4);
    static const QRegularExpression zone(QStringLiteral("^[A-Za-z0-9_+-]+(/[A-Za-z0-9_+-]+){0,2}$"));
    if (const QString z = o.value(QLatin1String("timeZone")).toString();
        zone.match(z).hasMatch() && QFile::exists(QStringLiteral("/usr/share/zoneinfo/") + z))
        m_state.insert(QStringLiteral("timeZone"), z);
    text("language", QRegularExpression(QStringLiteral("^[a-z]{2,3}(_[A-Z]{2})?$")));
    text("region", QRegularExpression(QStringLiteral("^[A-Z]{2}$")));
    text("look", QRegularExpression(QStringLiteral("^[A-Za-z ]{1,24}$")));
    text("app", QRegularExpression(QStringLiteral("^[0-9][0-9A-Za-z.+-]{0,23}$")));
    const QJsonObject kb = o.value(QLatin1String("keyboard")).toObject();
    static const QRegularExpression word(QStringLiteral("^[a-z0-9_-]{0,32}$"));
    if (word.match(kb.value(QLatin1String("layout")).toString()).hasMatch() && !kb.value(QLatin1String("layout")).toString().isEmpty()
        && word.match(kb.value(QLatin1String("variant")).toString()).hasMatch())
        m_state.insert(QStringLiteral("keyboard"), QJsonObject{{QStringLiteral("layout"), kb.value(QLatin1String("layout"))},
                                                               {QStringLiteral("variant"), kb.value(QLatin1String("variant")).toString()}});
    for (const char *key : {"followTimeZone", "dark", "followDark", "fileVault", "clipboard", "drops", "fullScreenKeys"}) boolean(key);
    if (const QJsonValue mem = o.value(QLatin1String("memoryGB")); mem.isDouble()) m_state.insert(QStringLiteral("memoryGB"), mem.toInt());
    if (o.value(QLatin1String("folders")).isArray()) {
        QJsonArray folders;
        static const QRegularExpression bad(QStringLiteral("[/\\x00-\\x1f]"));
        for (const QJsonValue &v : o.value(QLatin1String("folders")).toArray()) {
            const QString name = v.toObject().value(QLatin1String("name")).toString();
            if (name.isEmpty() || name.size() > 255 || name == QLatin1String(".") || name == QLatin1String("..") || bad.match(name).hasMatch()) continue;
            folders.append(QJsonObject{{QStringLiteral("name"), name},
                                       {QStringLiteral("readOnly"), v.toObject().value(QLatin1String("readOnly")).toBool(true)},
                                       {QStringLiteral("path"), QString::fromLatin1(RUN) + QStringLiteral("/folders/") + name}});
        }
        m_state.insert(QStringLiteral("folders"), folders);
    }
    m_state.insert(QStringLiteral("connected"), true);
    writeHostFile();

    // Following the Mac's time zone
    const QString zoneNow = m_state.value(QLatin1String("timeZone")).toString();
    if (m_state.value(QLatin1String("followTimeZone")).toBool(true) && !zoneNow.isEmpty() && zoneNow != oldZone) {
        const QString current = QFile::symLinkTarget(QStringLiteral("/etc/localtime"));
        if (!current.endsWith(QLatin1Char('/') + zoneNow))
            QProcess::startDetached(QStringLiteral("/usr/bin/timedatectl"), {QStringLiteral("set-timezone"), zoneNow});
    }
    QJsonObject settings = m_state;
    settings.insert(QStringLiteral("t"), QStringLiteral("settings"));
    toSessions(settings);
}

void Service::stopping()
{
    signalfd_siginfo info;
    while (::read(m_signals, &info, sizeof info) == sizeof info) {}
    // What systemd is on the way to: a restart, or off
    QProcess jobs;
    jobs.start(QStringLiteral("/usr/bin/systemctl"), {QStringLiteral("list-jobs"), QStringLiteral("--no-legend"), QStringLiteral("--plain")});
    jobs.waitForFinished(1500);
    const QByteArray out = jobs.readAllStandardOutput();
    const bool restart = out.contains("reboot.target") || out.contains("kexec.target") || out.contains("soft-reboot.target");
    if (m_host) {
        m_host->send(QJsonObject{{QStringLiteral("t"), QStringLiteral("stopping")}, {QStringLiteral("restart"), restart}});
        m_host->flush(1000);
    }
    qInfo("zirah-mac: Zirah is %s", restart ? "restarting" : "shutting down");
    QCoreApplication::quit();
}

void Service::writeHostFile()
{
    QSaveFile f(QString::fromLatin1(RUN) + QStringLiteral("/host.json"));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(m_state).toJson(QJsonDocument::Indented));
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    f.commit();
}

// After the Mac slept, or the machine was paused or put back from a saved
// state, Zirah's clock is behind by that long: the app sends the time
void Service::setClock(qint64 msecs)
{
    if (msecs <= 1700000000000LL) return;   // before 2023: not a real time
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (std::llabs(msecs - now) < 1500) return;
    timespec ts{time_t(msecs / 1000), long((msecs % 1000) * 1000000)};
    if (::clock_settime(CLOCK_REALTIME, &ts) == 0)
        qInfo("zirah-mac: clock set from the Mac (it was %.1f s off)", double(msecs - now) / 1000);
}
}
