#include "bridge.h"
#include "../../common/protectedcaller.h"
#include "bluez.h"
#include "frames.h"
#include "obex.h"
#include "trust.hpp"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QSet>

#include <sys/socket.h>
#include <unistd.h>

namespace phone
{
namespace
{
// Zirah's own programs, which may use the phone link; the shell alone may
// read and answer the desktop's cards (its own window draws them)
const char *const kOwnPrograms[] = {"/usr/bin/zirah-phone", "/usr/bin/zirah-shell", "/usr/bin/zirah-control-panel"};
const QSet<QString> kShellOnly{QStringLiteral("Cards"), QStringLiteral("CardDone"), QStringLiteral("Clipboard"), QStringLiteral("Hotspot")};
const QSet<QString> kLock{QStringLiteral("LockCounts")};

QString enginePath()
{
#ifdef ZIRAH_PHONE_TESTING
    if (qEnvironmentVariableIsSet("ZIRAH_PHONE_ENGINE")) return qEnvironmentVariable("ZIRAH_PHONE_ENGINE");
#endif
    return QStringLiteral("/usr/libexec/zirah-phone-engine");
}

QString gateway()
{
    QFile route(QStringLiteral("/proc/net/route"));
    if (!route.open(QIODevice::ReadOnly)) return {};
    for (const QByteArray &row : route.readAll().split('\n').mid(1)) {   // readAll: /proc reports size 0
        const QList<QByteArray> w = row.simplified().split(' ');
        if (w.size() > 2 && w[1] == "00000000") {
            const quint32 g = w[2].toUInt(nullptr, 16);
            return QStringLiteral("%1.%2.%3.%4").arg(g & 0xff).arg((g >> 8) & 0xff).arg((g >> 16) & 0xff).arg((g >> 24) & 0xff);
        }
    }
    return {};
}
}

Bridge::Bridge(QObject *parent) : QObject(parent)
{
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR", QStringLiteral("/run/user/%1").arg(::getuid()));
    m_run = qEnvironmentVariable("ZIRAH_PHONE_RUN", runtime + QStringLiteral("/zirah-phone"));
    // The network now: the security service says whether the phone link's door is open
    // (its Changed signal says when that changes; this look, once a minute, is
    // for an answer that got lost, and sooner while it doesn't answer)
    m_netTimer.setInterval(60 * 1000);
    connect(&m_netTimer, &QTimer::timeout, this, &Bridge::network);
}

Bridge::~Bridge()
{
    if (m_engine) {
        m_engine->disconnect(this);
        m_engine->terminate();
        m_engine->waitForFinished(2000);
    }
}

QString Bridge::start()
{
    QDir().mkpath(m_run + QStringLiteral("/obex"));
    QDir().mkpath(m_run + QStringLiteral("/icons"));
    for (const QString &d : {m_run, m_run + QStringLiteral("/obex")})
        QFile::setPermissions(d, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    // The icons folder is read by the shell (outside the engine's walls)
    QFile::setPermissions(m_run + QStringLiteral("/icons"), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

    m_server = new QLocalServer(this);
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(m_run + QStringLiteral("/bridge.sock"));
    if (!m_server->listen(m_run + QStringLiteral("/bridge.sock"))) return QStringLiteral("can't listen in %1").arg(m_run);
    connect(m_server, &QLocalServer::newConnection, this, &Bridge::engineConnected);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return QStringLiteral("no session bus");
    if (!bus.registerObject(QStringLiteral("/org/zirah/Phone"), this, QDBusConnection::ExportScriptableContents))
        return QStringLiteral("can't register /org/zirah/Phone");
    if (!bus.registerService(QStringLiteral("org.zirah.Phone"))) return QStringLiteral("org.zirah.Phone is taken");

    m_bluez = new Bluez(this);
    m_obex = new Obex(m_run, this);
    connect(m_bluez, &Bluez::changed, this, &Bridge::tellBluetooth);
    connect(m_bluez, &Bluez::gatt, this, [this](const QString &a, const QString &ch, const QByteArray &b) {
        if (m_link) m_link->send({{"t", "gatt"}, {"dev", a}, {"ch", ch}, {"b", QString::fromLatin1(b.toBase64())}});
    });
    connect(m_bluez, &Bluez::ancs, this, [this](const QString &a, bool ready) {
        if (m_link) m_link->send({{"t", "ancs"}, {"dev", a}, {"e", ready ? "ready" : "gone"}});
    });
    connect(m_bluez, &Bluez::reach, m_obex, &Obex::reach);
    connect(m_obex, &Obex::event, this, [this](const QString &a, const QString &e, const QJsonObject &extra) {
        QJsonObject f{{"t", "map"}, {"dev", a}, {"e", e}};
        for (auto it = extra.begin(); it != extra.end(); ++it) f.insert(it.key(), it.value());
        if (m_link) m_link->send(f);
    });
    QDBusConnection::systemBus().connect(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"), QStringLiteral("org.zirah.Security1"),
                                         QStringLiteral("Changed"), this, SLOT(network()));
    startEngine();
    m_netTimer.start();
    return {};
}

// ---- The engine --------------------------------------------------------------------

void Bridge::startEngine()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    while (!m_starts.isEmpty() && now - m_starts.first() > 60 * 1000) m_starts.removeFirst();
    if (m_starts.size() >= 5) {
        qWarning("zirah-phone-bridge: the engine stopped five times in a minute; trying again in a minute");
        QTimer::singleShot(60 * 1000, this, &Bridge::startEngine);
        return;
    }
    m_starts.append(now);
    if (m_engine) m_engine->deleteLater();
    m_engine = new QProcess(this);
    m_engine->setProcessChannelMode(QProcess::ForwardedChannels);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("ZIRAH_PHONE_RUN"), m_run);
    m_engine->setProcessEnvironment(env);
    connect(m_engine, &QProcess::finished, this, [this](int code) {
        qWarning("zirah-phone-bridge: the engine stopped (%d)", code);
        if (m_link) m_link->deleteLater();
        for (auto it = m_waiting.begin(); it != m_waiting.end(); ++it)
            QDBusConnection::sessionBus().send(it->createErrorReply(QDBusError::Failed, QStringLiteral("The phone link stopped; try again.")));
        m_waiting.clear();
        QTimer::singleShot(1000, this, &Bridge::startEngine);
    });
    m_engine->start(enginePath(), {});
}

void Bridge::engineConnected()
{
    while (QLocalSocket *s = m_server->nextPendingConnection()) {
        // Only the engine this bridge started (its process, by the kernel's word)
        ucred cred{};
        socklen_t len = sizeof cred;
        const bool ours = ::getsockopt(int(s->socketDescriptor()), SOL_SOCKET, SO_PEERCRED, &cred, &len) == 0 && m_engine
                          && cred.pid == pid_t(m_engine->processId()) && cred.uid == ::getuid();
        if (!ours || m_link) {
            qWarning("zirah-phone-bridge: refused a connection that isn't its engine (pid %d)", int(cred.pid));
            s->abort();
            s->deleteLater();
            continue;
        }
        m_link = new FrameLink(s, this);
        connect(m_link, &FrameLink::frame, this, &Bridge::engineFrame);
        tellBluetooth();
        m_net = {};
        network();
        // The windows and the shell ask again (a call made while it started was refused)
        emit Changed();
    }
}

void Bridge::tellBluetooth()
{
    if (m_link) m_link->send({{"t", "bt"}, {"e", "devices"}, {"list", m_bluez->devices()}, {"adapter", m_bluez->adapter()}});
}

bool Bridge::inObexFolder(const QString &path) const
{
    const QFileInfo fi(path);
    return !fi.isSymLink() && fi.isFile() && fi.absolutePath() == QFileInfo(m_run + QStringLiteral("/obex")).absoluteFilePath() && fi.size() < 1024 * 1024;
}

// What the engine asks of the bridge: checked here, since a taken-over engine
// would ask too
void Bridge::engineFrame(const QJsonObject &f)
{
    const QString t = f.value(QLatin1String("t")).toString();
    if (t == QLatin1String("reply") || t == QLatin1String("err")) {
        const qint64 id = qint64(f.value(QLatin1String("id")).toDouble());
        const QDBusMessage call = m_waiting.take(id);
        if (call.type() != QDBusMessage::MethodCallMessage) return;
        if (t == QLatin1String("err")) QDBusConnection::sessionBus().send(call.createErrorReply(QDBusError::Failed, f.value(QLatin1String("msg")).toString().left(500)));
        else QDBusConnection::sessionBus().send(call.createReply(f.value(QLatin1String("r")).toString()));
        return;
    }
    if (t == QLatin1String("sig")) {
        const QString s = f.value(QLatin1String("s")).toString();
        if (s == QLatin1String("Changed")) emit Changed();
        else if (s == QLatin1String("Cards")) emit Cards();
        return;
    }
    if (t == QLatin1String("gatt-write")) {
        const QString dev = f.value(QLatin1String("dev")).toString();
        if (m_iphones.contains(dev.toUpper())) m_bluez->write(dev, QByteArray::fromBase64(f.value(QLatin1String("b")).toString().toLatin1()));
        return;
    }
    if (t == QLatin1String("map-push")) {
        const QString dev = f.value(QLatin1String("dev")).toString().toUpper(), file = f.value(QLatin1String("file")).toString();
        if (m_iphones.contains(dev) && inObexFolder(file)) m_obex->push(dev, file, f.value(QLatin1String("id")).toString().left(64));
        return;
    }
    if (t == QLatin1String("bt")) {
        const QString e = f.value(QLatin1String("e")).toString();
        if (e == QLatin1String("visible")) m_bluez->setVisible(f.value(QLatin1String("secs")).toInt(120));
        else if (e == QLatin1String("forget")) {
            const QString dev = f.value(QLatin1String("dev")).toString().toUpper();
            if (m_iphones.contains(dev)) m_bluez->forget(dev);
        } else if (e == QLatin1String("phones")) {
            const QJsonArray list = f.value(QLatin1String("list")).toArray();
            m_iphones.clear();
            for (const QJsonValue &v : list) m_iphones.insert(v.toObject().value(QLatin1String("address")).toString().toUpper());
            m_bluez->setPhones(list);
            m_obex->setPhones(list);
        }
        return;
    }
    if (t == QLatin1String("door")) {
        // The phone link's door in the firewall: the security service checks
        // that the program asking is this bridge and keeps the rules
        const QString e = f.value(QLatin1String("e")).toString();
        QDBusMessage m;
        if (e == QLatin1String("hotspot")) {
            m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"), QStringLiteral("org.zirah.Security1"), QStringLiteral("PhoneHotspot"));
            m.setArguments({f.value(QLatin1String("network")).toString().left(200), f.value(QLatin1String("on")).toBool()});
        } else if (e == QLatin1String("here")) {
            m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"), QStringLiteral("org.zirah.Security1"), QStringLiteral("PhoneHere"));
            m.setArguments({qBound(60, f.value(QLatin1String("secs")).toInt(), 3600)});
        } else {
            return;
        }
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) { w->deleteLater(); network(); });
    }
}

// The network, for the engine: is the phone link's door open here, and where's the router
void Bridge::network()
{
    if (!m_link) return;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"), QStringLiteral("org.zirah.Security1"), QStringLiteral("Status"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 3000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        const QString door = gateway();
        QJsonObject net{{"t", "net"}, {"gateway", door}};
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
            const QJsonObject s = QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).object();
            const QJsonObject link = s.value(QLatin1String("phoneLink")).toObject();
            net.insert(QStringLiteral("id"), link.value(QLatin1String("networkId")).toString());
            net.insert(QStringLiteral("name"), s.value(QLatin1String("network")).toString());
            net.insert(QStringLiteral("trusted"), link.value(QLatin1String("trusted")).toBool());
            net.insert(QStringLiteral("open"), link.value(QLatin1String("open")).toBool());
            net.insert(QStringLiteral("why"), link.value(QLatin1String("why")).toString());
            net.insert(QStringLiteral("until"), link.value(QLatin1String("until")).toDouble());
        } else {
#ifdef ZIRAH_PHONE_TESTING
            // Tests without the security service: as on a network you trust
            net.insert(QStringLiteral("id"), QStringLiteral("test"));
            net.insert(QStringLiteral("name"), QStringLiteral("Test network"));
            net.insert(QStringLiteral("trusted"), true);
            net.insert(QStringLiteral("open"), true);
#endif
        }
        // A network that's still getting its address, or no answer: again soon
        const bool settled = r.type() == QDBusMessage::ReplyMessage && (net.value(QLatin1String("id")).toString().isEmpty() || !door.isEmpty());
        if (const int every = settled ? 60 * 1000 : 5000; every != m_netTimer.interval()) m_netTimer.setInterval(every);
        if (net != m_net) {
            m_net = net;
            if (m_link) m_link->send(net);
        }
    });
}

// ---- D-Bus ------------------------------------------------------------------------

QString Bridge::who()
{
#ifdef ZIRAH_PHONE_TESTING
    // Tests play each caller by owning org.zirah.TestAs.<shell|own|lock|none>
    if (calledFromDBus() && connection().interface()) {
        for (const char *w : {"shell", "own", "lock", "none"}) {
            const QDBusReply<QString> o = connection().interface()->serviceOwner(QStringLiteral("org.zirah.TestAs.") + QLatin1String(w));
            if (o.isValid() && o.value() == message().service()) return qstrcmp(w, "none") == 0 ? QString() : QString::fromLatin1(w);
        }
    }
    return qEnvironmentVariable("ZIRAH_PHONE_TEST_CALLER", QStringLiteral("shell"));
#else
    if (!calledFromDBus()) return {};
    QDBusConnectionInterface *bus = connection().interface();
    // One answer from the bus for every check below (nobody when it can't say)
    const zirah::BusCaller caller = bus ? zirah::busCaller(connection(), message()) : zirah::BusCaller();
    if (!caller.known()) return {};
    const pid_t p = pid_t(caller.pid);
    // The shell: its own connection (the owner of org.zirah.Shell), and the
    // kernel-protected shell (src/capture/capture.h: not dumpable, so known
    // by the group it keeps, never by its file)
    const QDBusReply<QString> owner = bus->serviceOwner(QStringLiteral("org.zirah.Shell"));
    const bool protectedShell = zirah::callerIsProtected(caller, zirah_trust::protected_program::shell);
    if (owner.isValid() && owner.value() == message().service() && protectedShell) return QStringLiteral("shell");
    if (protectedShell) return QStringLiteral("own");
    for (const char *program : kOwnPrograms) {
        if (!zirah_trust::runs(p, program)) continue;
        const std::string why = zirah_trust::distrust(p, program);
        if (why.empty()) return QStringLiteral("own");
        qWarning("zirah-phone-bridge: not trusting %s (pid %d): it %s", program, int(p), why.c_str());
        return {};
    }
    // The lock screen (src/lock, zirah-lock, kernel-protected like the shell): counts only
    if (zirah::callerIsProtected(caller, zirah_trust::protected_program::lock)) return QStringLiteral("lock");
    return {};
#endif
}

QString Bridge::Call(const QString &method, const QString &args)
{
    const QString caller = who();
    if (caller.isEmpty()) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only Zirah’s own apps can use the phone link."));
        return {};
    }
    if (kShellOnly.contains(method) && caller != QLatin1String("shell")) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the desktop’s own cards can do that."));
        return {};
    }
    if (caller == QLatin1String("lock") && !kLock.contains(method)) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("The lock screen sees counts only."));
        return {};
    }
    if (method.size() > 40 || args.size() > 8 * 1024 * 1024) { sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Too long.")); return {}; }
    if (!m_link || !m_link->connected()) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("The phone link is starting; try again in a moment."));
        return {};
    }
    const QJsonArray a = QJsonDocument::fromJson(args.toUtf8()).array();
    const qint64 id = ++m_nextId;
    setDelayedReply(true);
    m_waiting.insert(id, message());
    m_link->send({{"t", "call"}, {"id", id}, {"m", method}, {"a", a}, {"who", caller}});
    // A call the engine never answers is answered here
    QTimer::singleShot(30000, this, [this, id] {
        const QDBusMessage call = m_waiting.take(id);
        if (call.type() == QDBusMessage::MethodCallMessage)
            QDBusConnection::sessionBus().send(call.createErrorReply(QDBusError::Timeout, QStringLiteral("The phone link didn't answer.")));
    });
    return {};
}
}
