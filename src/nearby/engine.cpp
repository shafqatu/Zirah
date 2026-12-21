// Nearby Share's engine: the network, finding each other, and receiving.
// Sending is in engine-send.cpp.
#include "engine.h"

#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMimeDatabase>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QUdpSocket>
#include <QUuid>

#include <sys/xattr.h>

namespace
{
qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

QByteArray errorBody(const QString &message) { return json(QJsonObject{{"message", message}}); }

// A file that hashes what is written to it (SHA-256, checked against what the sender said)
class HashingFile : public QFile
{
public:
    using QFile::QFile;
    QCryptographicHash hash{QCryptographicHash::Sha256};
protected:
    qint64 writeData(const char *data, qint64 len) override
    {
        const qint64 n = QFile::writeData(data, len);
        if (n > 0) hash.addData(QByteArrayView(data, n));
        return n;
    }
};

// Programs and scripts: the card calls them out, and Decline becomes the main button
bool looksLikeProgram(const QString &name, const QString &mime)
{
    static const QStringList ends{".exe", ".msi", ".bat", ".cmd", ".com", ".scr", ".ps1", ".vbs", ".js", ".jar", ".apk", ".aab",
                                  ".sh", ".bash", ".zsh", ".run", ".appimage", ".deb", ".rpm", ".flatpak", ".flatpakref",
                                  ".desktop", ".py", ".pl", ".rb", ".dmg", ".pkg", ".app", ".elf", ".so", ".ko", ".service"};
    const QString n = name.toLower();
    for (const QString &e : ends) if (n.endsWith(e)) return true;
    return mime.contains(QLatin1String("executable")) || mime.contains(QLatin1String("x-sh")) || mime.contains(QLatin1String("msdownload"))
           || mime.contains(QLatin1String("android.package"));
}

// Phones send photos under random names ("3ccce05c-5683-….jpg", iOS):
// those get a dated one, "Photo 2026-12-01 01.52.18.jpg", from the photo's own
// time when it comes with one. Names people chose are kept.
QString plainName(const QString &relPath, const localsend::FileOffer &f)
{
    static const QRegularExpression random(QStringLiteral("^(?:[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}|[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12})(\\.[A-Za-z0-9]{1,5})?$"));
    if (relPath.contains(u'/')) return relPath;
    const auto m = random.match(relPath);
    if (!m.hasMatch()) return relPath;
    QDateTime when = QDateTime::fromString(f.modified, Qt::ISODate);
    if (!when.isValid()) when = QDateTime::currentDateTime();
    const QString kind = f.fileType.startsWith(QLatin1String("video/")) ? QStringLiteral("Video")
                       : f.fileType.startsWith(QLatin1String("image/")) ? QStringLiteral("Photo") : QStringLiteral("File");
    return kind + u' ' + when.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH.mm.ss")) + m.captured(1).toLower();
}

// A name the sender gave, made safe: folders kept ("Trip/day 1.jpg"), but no
// way out of the folder files go to, nothing hidden, nothing odd
QString safeRelative(const QString &name)
{
    QStringList parts;
    for (QString p : name.normalized(QString::NormalizationForm_C).split(QRegularExpression(QStringLiteral("[/\\\\]")), Qt::SkipEmptyParts)) {
        p = p.trimmed();
        if (p == QLatin1String(".") || p.isEmpty()) continue;
        if (p == QLatin1String("..")) return {};
        for (QChar &c : p) if (c.category() == QChar::Other_Control || c == u':' || c == u'\0') c = u'_';
        while (p.startsWith(u'.')) p.remove(0, 1);
        if (p.isEmpty()) p = QStringLiteral("file");
        while (p.toUtf8().size() > 200) p.chop(1);
        parts << p;
    }
    if (parts.size() > 16) return {};
    return parts.join(u'/');
}

// "Beach.jpg", or "Beach (2).jpg" when that's taken
QString unusedPath(const QString &path)
{
    if (!QFileInfo::exists(path)) return path;
    const QFileInfo fi(path);
    const QString base = fi.completeBaseName(), suffix = fi.suffix(), dir = fi.absolutePath();
    for (int i = 2; i < 10000; ++i) {
        const QString p = dir + u'/' + base + QStringLiteral(" (%1)").arg(i) + (suffix.isEmpty() ? QString() : u'.' + suffix);
        if (!QFileInfo::exists(p)) return p;
    }
    return path + u'~';
}

void setAttr(const QString &path, const char *name, const QString &value)
{
    const QByteArray v = value.toUtf8();
    ::setxattr(QFile::encodeName(path).constData(), name, v.constData(), size_t(v.size()), 0);
}

// For tests without the security service: this computer's first IPv4 address
QHostAddress anyAddress()
{
    for (const QHostAddress &a : QNetworkInterface::allAddresses())
        if (a.protocol() == QAbstractSocket::IPv4Protocol && !a.isLoopback()) return a;
    return {};
}

constexpr int kAskSeconds = 60;          // a card nobody answers declines
constexpr int kEveryoneSeconds = 600;    // "everyone" lasts 10 minutes
constexpr qint64 kMaxPrepareBody = 4 << 20;
constexpr int kMaxFiles = 2000;
}

Engine::Engine(QObject *parent) : QObject(parent)
{
    m_server.onRequest = [this](HttpRequest *r) { onRequest(r); };
    // The security service says when the network changes (start()); this look is
    // for a word that got lost, and comes sooner while an answer or this
    // computer's address is missing (applyNetwork, followNetwork)
    m_netPoll.setInterval(5000);
    connect(&m_netPoll, &QTimer::timeout, this, &Engine::followNetwork);
    // Ticks only while something can run out (tickWhenNeeded)
    connect(&m_ticker, &QTimer::timeout, this, &Engine::tick);
    connect(this, &Engine::changed, this, &Engine::tickWhenNeeded);
    m_announceTimer.setInterval(10000);
    connect(&m_announceTimer, &QTimer::timeout, this, &Engine::announce);
    connect(&m_store, &Store::changed, this, &Engine::changed);
    connect(&m_store, &Store::historyChanged, this, &Engine::changed);
    connect(&m_link, &LinkDoor::changed, this, &Engine::changed);
}

Engine::~Engine()
{
    closeDoor();
    qDeleteAll(m_sessions);
    qDeleteAll(m_jobs);
}

QString Engine::start()
{
    m_store.load();
    const QString why = m_id.load(QDir::homePath() + QStringLiteral("/.local/share/zirah/nearby"));
    if (!why.isEmpty()) return why;
    if (m_store.mode() == QLatin1String("everyone")) newCode();
    QDBusConnection::systemBus().connect(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"), QStringLiteral("org.zirah.Security1"),
                                         QStringLiteral("Changed"), this, SLOT(followNetwork()));
    followNetwork();
    m_netPoll.start();
    tickWhenNeeded();
    return {};
}

// ---- The network, and the door -----------------------------------------

void Engine::followNetwork()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        // No security service (a test outside Zirah): every network counts as trusted
        applyNetwork(QStringLiteral("test"), QStringLiteral("this network"), true, anyAddress());
        return;
    }
    const QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"),
                                                             QStringLiteral("org.zirah.Security1"), QStringLiteral("Network"));
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(call, 8000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> reply = *w;
        if (reply.isError()) {
            // Tests: any network is trusted, or (=untrusted) none is
            if (const QByteArray any = qgetenv("ZIRAH_NEARBY_ANY_NETWORK"); !any.isEmpty()) {
                applyNetwork(QStringLiteral("test"), QStringLiteral("this network"), any != "untrusted", anyAddress());
                return;
            }
            // One slow answer (the security service is busy just after login) isn't
            // leaving the network: keep the network, a door opened for a while and
            // what's coming in. Shut only when it stays silent (about 15 s).
            if (qEnvironmentVariableIsSet("ZIRAH_NEARBY_DEBUG"))
                qWarning("zirah-nearby: no answer about the network (%d): %s", m_netFailures + 1, qPrintable(reply.error().message()));
            m_netPoll.setInterval(5000);
            if (++m_netFailures < 3) return;
            m_why = QStringLiteral("Zirah’s security service isn’t answering, so Nearby Share stays shut.");
            if (m_listening) closeDoor();
            emit changed();
            return;
        }
        m_netFailures = 0;
        const QJsonObject net = QJsonDocument::fromJson(reply.value().toUtf8()).object();
        const QString id = net.value(QLatin1String("id")).toString();
        QHostAddress address;
        if (!id.isEmpty() && id != QLatin1String("none")) {
            for (const QNetworkAddressEntry &e : QNetworkInterface::interfaceFromName(id.section(u'/', 0, 0)).addressEntries())
                if (e.ip().protocol() == QAbstractSocket::IPv4Protocol && !e.ip().isLoopback()) { address = e.ip(); break; }
        }
        const QString netId = id == QLatin1String("none") ? QString() : id, netName = net.value(QLatin1String("name")).toString();
        const bool trusted = net.value(QLatin1String("trusted")).toBool();
        // Settled: once a minute is enough. Still getting its address: again soon
        if (const int every = !netId.isEmpty() && address.isNull() ? 5000 : 60 * 1000; every != m_netPoll.interval()) m_netPoll.setInterval(every);
        // Asked often: the same answer changes nothing (and isn't news for
        // the shell, which reads the status again at each "changed")
        if (m_why.isEmpty() && netId == m_netId && netName == m_netName && trusted == m_trusted && address == m_address) return;
        m_why.clear();
        applyNetwork(netId, netName, trusted, address);
    });
}

void Engine::applyNetwork(const QString &id, const QString &name, bool trusted, const QHostAddress &address)
{
    const bool moved = id != m_netId;
    // A link shared on one network ends when the computer leaves it, or it isn't trusted any more
    if (m_link.isOpen() && (moved || !trusted)) m_link.close();
    m_netId = id;
    m_netName = name;
    m_trusted = trusted;
    m_address = address;
    // A network opened for a while stays opened until its time is up, also after
    // a trip to another network (as the security service keeps it); tick() drops it
    if (moved) m_peers.clear();
    const bool here = !id.isEmpty() && m_hereUntil.value(id) > now();
    const bool want = !id.isEmpty() && m_store.mode() != QLatin1String("off") && (trusted || here);
    // Sending works on any network: the multicast socket listens while the Send page is open
    if (want && !m_listening) openDoor();
    else if (!want && m_listening) closeDoor();
    if (!m_udp && m_looking && !id.isEmpty()) openDoor();
    emit changed();
}

void Engine::openDoor()
{
    if (!m_udp) {
        m_udp = new QUdpSocket(this);
        if (!m_udp->bind(QHostAddress::AnyIPv4, localsend::kPort, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
            qWarning("zirah-nearby: can't listen for devices on UDP %d: %s", localsend::kPort, qPrintable(m_udp->errorString()));
        } else {
            m_udp->joinMulticastGroup(QHostAddress(QString::fromLatin1(localsend::kGroup)));
            m_udp->setSocketOption(QAbstractSocket::MulticastTtlOption, 1);
            m_udp->setSocketOption(QAbstractSocket::MulticastLoopbackOption, 0);
        }
        connect(m_udp, &QUdpSocket::readyRead, this, &Engine::onDatagrams);
    }
    const bool here = m_hereUntil.value(m_netId) > now();
    const bool receive = m_store.mode() != QLatin1String("off") && (m_trusted || here);
    if (receive && !m_listening) {
        const QString why = m_server.listen(m_id.serverConfig(), localsend::kPort);
        if (!why.isEmpty()) {
            m_why = QStringLiteral("Port %1 is taken: %2").arg(localsend::kPort).arg(why);
            qWarning("zirah-nearby: %s", qPrintable(m_why));
        } else {
            m_listening = true;
        }
    }
    if (visible()) {
        announce();
        m_announceTimer.start();
    }
    emit changed();
}

void Engine::closeDoor()
{
    if (qEnvironmentVariableIsSet("ZIRAH_NEARBY_DEBUG")) qWarning("zirah-nearby: door closes (network %s, trusted %d)", qPrintable(m_netId), m_trusted);
    m_server.close();
    m_listening = false;
    m_announceTimer.stop();
    if (!m_looking && m_udp) {
        m_udp->close();
        m_udp->deleteLater();
        m_udp = nullptr;
    }
    // Anything half in stops; the sender is told by the closed connection
    for (InSession *s : std::as_const(m_sessions)) if (s->state == QLatin1String("asking") || s->state == QLatin1String("receiving")) finishSession(s, QStringLiteral("stopped"));
    emit changed();
}

// Seen by others: everyone may send, a network opened for a while, or the Send page is open
bool Engine::visible() const
{
    const bool here = m_hereUntil.value(m_netId) > now();
    return m_store.mode() == QLatin1String("everyone") || (here && !m_trusted) || m_looking;
}

// The code is asked of everyone but devices you know, while everyone may
// send, and always on a network you don't trust
bool Engine::needsCode() const
{
    return m_store.mode() == QLatin1String("everyone") || !m_trusted;
}

void Engine::newCode()
{
    m_code = QString::number(100000 + QRandomGenerator::system()->bounded(900000));
}

// What can run out: "Everyone" for 10 minutes and a network opened for a while
// (to the second: the shell counts down), a device that stopped answering
// (within half a minute). With none of these, nothing ticks.
void Engine::tickWhenNeeded()
{
    const bool soon = m_store.everyoneUntil() > 0 || !m_hereUntil.isEmpty();
    const int every = soon ? 1000 : !m_peers.isEmpty() ? 30 * 1000 : 0;
    if (!every) m_ticker.stop();
    else if (!m_ticker.isActive() || m_ticker.interval() != every) m_ticker.start(every);
}

void Engine::tick()
{
    // "Everyone" ends after its 10 minutes
    if (m_store.everyoneUntil() > 0 && m_store.everyoneUntil() <= now()
        && m_store.savedMode() == QLatin1String("everyone")) {
        m_store.setMode(QStringLiteral("known"));
        m_announceTimer.stop();
        applyNetwork(m_netId, m_netName, m_trusted, m_address);
    }
    // A network opened for a while shuts again (and others' times that ran out go)
    bool shut = false;
    for (auto it = m_hereUntil.begin(); it != m_hereUntil.end();) {
        if (it.value() <= now()) {
            shut = shut || it.key() == m_netId;
            if (it.key() == m_everyoneHere) m_everyoneHere.clear();
            it = m_hereUntil.erase(it);
        } else ++it;
    }
    if (shut && !m_netId.isEmpty()) applyNetwork(m_netId, m_netName, m_trusted, m_address);
    // Devices not heard from for 3 minutes leave the list (unless something is going to them)
    bool gone = false;
    for (auto it = m_peers.begin(); it != m_peers.end();) {
        bool busy = false;
        for (const Job *j : std::as_const(m_jobs)) if (j->peerId == it.key() && (j->state == QLatin1String("asking") || j->state == QLatin1String("sending"))) busy = true;
        if (!busy && now() - it->lastSeen > 180) { it = m_peers.erase(it); gone = true; }
        else ++it;
    }
    if (gone) emit changed();
    tickWhenNeeded();
}

void Engine::setMode(const QString &mode)
{
    if (mode != QLatin1String("off") && mode != QLatin1String("known") && mode != QLatin1String("everyone")) return;
    const bool everyone = mode == QLatin1String("everyone");
    if (everyone) newCode();
    m_store.setMode(mode, everyone ? now() + kEveryoneSeconds : 0);
    // "Everyone here" says anyone on this network may send (with the code), so
    // on a network that isn't trusted it opens the door as "Use here" does, for
    // the same 10 minutes. Choosing something else shuts what it opened.
    if (!everyone && !m_everyoneHere.isEmpty()) {
        m_hereUntil.remove(m_everyoneHere);
        m_everyoneHere.clear();
    } else if (everyone && !m_trusted && !m_netId.isEmpty()) {
        openHere(kEveryoneSeconds);
        m_everyoneHere = m_netId;
    }
    if (mode == QLatin1String("off")) closeDoor();
    else if (!visible()) m_announceTimer.stop();
    applyNetwork(m_netId, m_netName, m_trusted, m_address);
    if (visible() && m_udp) { announce(); m_announceTimer.start(); }
}

void Engine::useHere(int seconds)
{
    if (m_netId.isEmpty()) return;
    newCode();
    openHere(qBound(60, seconds, 3600));
    if (m_everyoneHere == m_netId) m_everyoneHere.clear();   // asked for by itself now
    if (m_store.mode() == QLatin1String("off")) m_store.setMode(QStringLiteral("known"));
    applyNetwork(m_netId, m_netName, m_trusted, m_address);
}

void Engine::openHere(int seconds)
{
    m_hereUntil.insert(m_netId, now() + seconds);
    tickWhenNeeded();
    // The security service opens the door on this network for the same time
    QDBusConnection bus = QDBusConnection::systemBus();
    if (bus.isConnected()) {
        QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"),
                                                           QStringLiteral("org.zirah.Security1"), QStringLiteral("NearbyHere"));
        call << seconds;
        bus.asyncCall(call, 8000);
    }
}

void Engine::setLooking(bool on)
{
    if (on == m_looking) return;
    m_looking = on;
    if (on) {
        if (!m_udp && !m_netId.isEmpty()) openDoor();
        announce();
        m_announceTimer.start();
    } else if (!visible()) {
        m_announceTimer.stop();
        if (!m_listening && m_udp) { m_udp->close(); m_udp->deleteLater(); m_udp = nullptr; }
    }
    emit changed();
}

QJsonObject Engine::status() const
{
    const qint64 here = m_hereUntil.value(m_netId);
    return QJsonObject{
        {"mode", m_store.mode()}, {"everyoneUntil", m_store.mode() == QLatin1String("everyone") ? m_store.everyoneUntil() : 0},
        {"listening", m_listening}, {"looking", m_looking}, {"visible", visible()}, {"needsCode", needsCode()},
        {"network", QJsonObject{{"id", m_netId}, {"name", m_netName}, {"trusted", m_trusted},
                                 {"wired", !m_netId.isEmpty() && !m_netId.startsWith(QLatin1String("wl")) && m_netId != QLatin1String("test")}}},
        {"hereUntil", here > now() ? here : 0},
        {"name", m_store.name()}, {"saveDir", m_store.saveDir()},
        {"key", Identity::shortForm(m_id.fingerprint())}, {"why", m_why},
        {"known", m_store.known()}, {"notKept", m_store.notKept()}, {"history", m_store.history()},
        {"link", QJsonObject{{"open", m_link.isOpen()}, {"until", m_link.state().value(QLatin1String("until"))},
                             {"fetched", m_link.state().value(QLatin1String("fetched"))}}},
        {"address", QJsonObject{{"host", m_addressCheck.host}, {"state", m_addressCheck.state}, {"why", m_addressCheck.why},
                                {"alias", m_addressCheck.alias}}}};
}

// ---- Finding each other ---------------------------------------------------

localsend::DeviceInfo Engine::me() const
{
    localsend::DeviceInfo d;
    d.alias = m_store.name();
    d.version = QString::fromLatin1(localsend::kVersion);
    d.deviceModel = QStringLiteral("Zirah");
    d.deviceType = QStringLiteral("desktop");
    d.fingerprint = m_id.fingerprint();
    d.port = localsend::kPort;
    d.protocol = QStringLiteral("https");
    d.download = false;
    return d;
}

void Engine::announce()
{
    if (!m_udp || !visible()) return;
    localsend::DeviceInfo d = me();
    d.announce = true;
    const QByteArray data = json(d.toJson(true));
    const QHostAddress group(QString::fromLatin1(localsend::kGroup));
    // Three times, as the LocalSend apps do: a datagram can be lost
    for (int ms : {0, 500, 2000})
        QTimer::singleShot(ms, this, [this, data, group] { if (m_udp) m_udp->writeDatagram(data, group, localsend::kPort); });
}

void Engine::onDatagrams()
{
    while (m_udp && m_udp->hasPendingDatagrams()) {
        const QNetworkDatagram dg = m_udp->receiveDatagram(16 * 1024);
        const QJsonObject o = QJsonDocument::fromJson(dg.data()).object();
        const localsend::DeviceInfo info = localsend::DeviceInfo::fromJson(o);
        if (!info.valid() || info.fingerprint.compare(m_id.fingerprint(), Qt::CaseInsensitive) == 0) continue;
        if (info.protocol != QLatin1String("https")) continue;   // Nearby Share never speaks plain HTTP
        QHostAddress from = dg.senderAddress();
        bool ok = false;
        const QHostAddress v4(from.toIPv4Address(&ok));
        if (ok) from = v4;
        notePeer(info, from, false, false);
        // Answer by HTTPS (/register), as LocalSend 1.18+ does: only while
        // this computer may be seen, or to a device whose key we know (the
        // answer checks that it really has that key)
        if (qEnvironmentVariableIsSet("ZIRAH_NEARBY_DEBUG"))
            qWarning("zirah-nearby: heard %s at %s:%d (visible %d)", qPrintable(info.alias), qPrintable(from.toString()), info.port, visible());
        if (visible() || m_store.isKnown(info.fingerprint)) registerWith(from, info.port, info.fingerprint, false);
    }
}

QString Engine::peerIdOf(const QString &fingerprint, const QHostAddress &address) const
{
    return fingerprint.isEmpty() ? QStringLiteral("addr:") + address.toString() : fingerprint.toUpper();
}

void Engine::notePeer(const localsend::DeviceInfo &info, const QHostAddress &from, bool proven, bool byAddress)
{
    const QString id = peerIdOf(info.fingerprint, from);
    Peer p = m_peers.value(id);
    // A device proven once stays proven at the same address; a new claim from
    // elsewhere starts over
    if (!p.address.isNull() && !p.address.isEqual(from)) p.proven = false;
    p.info = info;
    p.address = from;
    p.lastSeen = now();
    p.proven = p.proven || proven;
    p.byAddress = p.byAddress || byAddress;
    // Found by address before its key was known: the same device under its key now
    if (!info.fingerprint.isEmpty()) m_peers.remove(QStringLiteral("addr:") + from.toString());
    m_peers.insert(id, p);
    emit changed();
}

QJsonArray Engine::peers() const
{
    QJsonArray out;
    for (auto it = m_peers.begin(); it != m_peers.end(); ++it) {
        const Peer &p = it.value();
        const QJsonObject known = m_store.knownDevice(p.info.fingerprint);
        QJsonObject d = deviceJson(p.info, p.info.fingerprint, p.proven);
        d.insert(QStringLiteral("id"), it.key());
        d.insert(QStringLiteral("address"), p.address.toString());
        d.insert(QStringLiteral("lastSeen"), p.lastSeen);
        d.insert(QStringLiteral("byAddress"), p.byAddress);
        if (!known.value(QLatin1String("myName")).toString().isEmpty()) d.insert(QStringLiteral("alias"), known.value(QLatin1String("myName")));
        // What is going to it now
        for (const Job *j : std::as_const(m_jobs)) {
            if (j->peerId != it.key()) continue;
            d.insert(QStringLiteral("job"), jobJson(*j));
        }
        out.append(d);
    }
    return out;
}

QJsonObject Engine::deviceJson(const localsend::DeviceInfo &d, const QString &fingerprint, bool proven) const
{
    const bool known = proven && m_store.isKnown(fingerprint);
    return QJsonObject{{"alias", d.alias}, {"model", d.deviceModel}, {"type", d.deviceType},
                       {"platform", localsend::platformOf(d.deviceType, d.deviceModel)}, {"kind", localsend::kindWord(d.deviceType, d.deviceModel)},
                       {"fingerprint", fingerprint}, {"key", Identity::shortForm(fingerprint)}, {"proven", proven}, {"known", known},
                       {"autoAccept", known && m_store.knownDevice(fingerprint).value(QLatin1String("autoAccept")).toBool()}};
}

// ---- Receiving --------------------------------------------------------------

void Engine::onRequest(HttpRequest *req)
{
    const QString api = QString::fromLatin1(localsend::kApi);
    if (!req->path.startsWith(api)) { req->respond(404, errorBody(QStringLiteral("Not found"))); return; }
    const QString what = req->path.mid(api.size());
    if (req->method == "POST" && what == QLatin1String("register")) onRegister(req);
    else if (req->method == "POST" && what == QLatin1String("prepare-upload")) onPrepare(req);
    else if (req->method == "POST" && what == QLatin1String("upload")) onUpload(req);
    else if (req->method == "POST" && what == QLatin1String("cancel")) onCancel(req);
    else if (req->method == "GET" && what == QLatin1String("info") && visible()) req->respond(200, json(me().toJson(false)));
    else req->respond(what == QLatin1String("prepare-download") ? 403 : 404, errorBody(QStringLiteral("Not available")));
}

void Engine::onRegister(HttpRequest *req)
{
    QPointer<HttpRequest> r(req);
    req->readBody(64 * 1024, [this, r](const QByteArray &body) {
        if (!r) return;
        const localsend::DeviceInfo info = localsend::DeviceInfo::fromJson(QJsonDocument::fromJson(body).object());
        if (!info.valid()) { r->respond(400, errorBody(QStringLiteral("Bad request"))); return; }
        const bool proven = !r->peerFingerprint.isEmpty() && r->peerFingerprint.compare(info.fingerprint, Qt::CaseInsensitive) == 0;
        // With "devices you know", strangers don't learn that this computer is here
        if (!visible() && !(proven && m_store.isKnown(info.fingerprint))) { r->respond(403, errorBody(QStringLiteral("Not visible"))); return; }
        if (info.fingerprint.compare(m_id.fingerprint(), Qt::CaseInsensitive) == 0) { r->respond(403, errorBody(QStringLiteral("Self"))); return; }
        notePeer(info, r->peer, proven, false);
        localsend::DeviceInfo answer = me();
        QJsonObject o = answer.toJson(false);
        o.remove(QStringLiteral("port"));
        o.remove(QStringLiteral("protocol"));
        r->respond(200, json(o));
    });
}

bool Engine::tooManyCodes(const QHostAddress &peer) const
{
    int recent = 0;
    for (qint64 t : m_codeMisses.value(peer.toString())) if (now() - t < 600) ++recent;
    return recent >= 3;
}

void Engine::wrongCode(const QHostAddress &peer)
{
    QList<qint64> &l = m_codeMisses[peer.toString()];
    l.append(now());
    while (l.size() > 10) l.removeFirst();
}

void Engine::onPrepare(HttpRequest *req)
{
    QPointer<HttpRequest> r(req);
    req->readBody(kMaxPrepareBody, [this, r](const QByteArray &body) {
        if (!r) return;
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        const localsend::DeviceInfo info = localsend::DeviceInfo::fromJson(o.value(QLatin1String("info")).toObject());
        const QJsonObject files = o.value(QLatin1String("files")).toObject();
        if (!info.valid() || files.isEmpty() || files.size() > kMaxFiles) { r->respond(400, errorBody(QStringLiteral("Bad request"))); return; }

        // Who it is: a key shown by TLS that matches the one it claims (as LocalSend 1.18+ checks)
        if (!r->peerFingerprint.isEmpty() && r->peerFingerprint.compare(info.fingerprint, Qt::CaseInsensitive) != 0) {
            r->respond(403, errorBody(QStringLiteral("Fingerprint does not match the client certificate")));
            return;
        }
        const bool proven = !r->peerFingerprint.isEmpty();
        const QString fp = proven ? r->peerFingerprint.toUpper() : QString();
        const bool known = proven && m_store.isKnown(fp);

        // Who may send
        const QString mode = m_store.mode();
        const bool here = m_hereUntil.value(m_netId) > now();
        if (mode == QLatin1String("off") || !(m_trusted || here)) { r->respond(403, errorBody(QStringLiteral("Not receiving"))); return; }
        if (!known && mode == QLatin1String("known") && !here) { r->respond(403, errorBody(QStringLiteral("Only devices this computer knows can send"))); return; }
        if (!known && needsCode()) {
            if (tooManyCodes(r->peer)) { r->respond(429, errorBody(QStringLiteral("Too many requests"))); return; }
            const QString pin = r->query.queryItemValue(QStringLiteral("pin"));
            if (pin.isEmpty()) { r->respond(401, errorBody(QStringLiteral("PIN required"))); return; }
            if (pin != m_code) { wrongCode(r->peer); r->respond(401, errorBody(QStringLiteral("Invalid PIN"))); return; }
        }
        for (const InSession *s : std::as_const(m_sessions))
            if (s->state == QLatin1String("asking") || s->state == QLatin1String("receiving")) { r->respond(409, errorBody(QStringLiteral("Blocked by another session"))); return; }

        QList<localsend::FileOffer> offers;
        for (auto it = files.begin(); it != files.end(); ++it) {
            localsend::FileOffer f = localsend::FileOffer::fromJson(it.value().toObject());
            if (f.id.isEmpty()) f.id = it.key();
            if (f.size < 0) { r->respond(400, errorBody(QStringLiteral("Bad request"))); return; }
            offers.append(f);
        }

        const QJsonObject device = deviceJson(info, fp, proven);
        // A text: shown on a card at once and kept in Received; nothing is saved as a file
        if (offers.size() == 1 && offers.first().isMessage()) {
            const QString text = offers.first().preview;
            const QJsonObject entry{{"id", newId()}, {"dir", "in"}, {"time", now()}, {"peer", device}, {"text", text},
                                    {"network", m_netName}, {"status", "done"}};
            m_store.addHistory(entry);
            m_store.seen(QJsonObject{{"fingerprint", fp}, {"alias", info.alias}, {"model", info.deviceModel}, {"type", info.deviceType}}, m_netName, 0, text.toUtf8().size());
            emit message(entry);
            r->respond(204);
            return;
        }

        auto *s = new InSession;
        s->id = newId();
        s->askId = newId();
        s->from = info;
        s->fingerprint = fp;
        s->known = known;
        s->typedCode = !known && needsCode();
        s->address = r->peer;
        s->started = now();
        s->state = QStringLiteral("asking");
        QMimeDatabase mimes;
        for (const localsend::FileOffer &f : std::as_const(offers)) {
            InFile in;
            in.offer = f;
            in.relPath = plainName(safeRelative(f.fileName), f);
            if (in.relPath.isEmpty()) in.relPath = QStringLiteral("file-%1").arg(m_sessions.size() + 1);
            in.program = looksLikeProgram(in.relPath, f.fileType.isEmpty() ? mimes.mimeTypeForFile(in.relPath, QMimeDatabase::MatchExtension).name() : f.fileType);
            s->files.append(in);
            s->total += f.size;
        }
        s->pending = r;
        m_sessions.append(s);
        r->hold(true);
        connect(r, &HttpRequest::gone, this, [this, id = s->id] {
            if (InSession *x = sessionById(id); x && x->state == QLatin1String("asking")) finishSession(x, QStringLiteral("stopped"));
        });

        // A device you know, set to be accepted without asking (and never a program)
        bool program = false;
        for (const InFile &f : std::as_const(s->files)) program = program || f.program;
        const bool room = QStorageInfo(QFileInfo(m_store.saveDir()).absolutePath()).bytesAvailable() > s->total + (64 << 20)
                          || QStorageInfo(QDir::homePath()).bytesAvailable() > s->total + (64 << 20);
        if (qEnvironmentVariableIsSet("ZIRAH_NEARBY_DEBUG"))
            qWarning("zirah-nearby: prepare from %s: known %d program %d room %d auto %d", qPrintable(info.alias), known, program, room,
                     m_store.knownDevice(fp).value(QLatin1String("autoAccept")).toBool());
        if (known && !program && room && m_store.knownDevice(fp).value(QLatin1String("autoAccept")).toBool()) {
            answer(s->askId, true, false, false);
            return;
        }
        s->timeout = new QTimer(this);
        s->timeout->setSingleShot(true);
        s->timeout->setInterval(kAskSeconds * 1000);
        connect(s->timeout, &QTimer::timeout, this, [this, id = s->askId] { answer(id, false, false, false); });
        s->timeout->start();
        emit asking(askJson(*s));
        emit changed();
    });
}

QJsonObject Engine::askJson(const InSession &s) const
{
    QJsonArray files;
    int photos = 0, videos = 0, programs = 0;
    QMimeDatabase mimes;
    for (const InFile &f : s.files) {
        const QString mime = f.offer.fileType.isEmpty() ? mimes.mimeTypeForFile(f.relPath, QMimeDatabase::MatchExtension).name() : f.offer.fileType;
        photos += mime.startsWith(QLatin1String("image/"));
        videos += mime.startsWith(QLatin1String("video/"));
        programs += f.program;
        if (files.size() < 12) files.append(QJsonObject{{"name", f.relPath}, {"size", f.offer.size}, {"mime", mime}, {"program", f.program}});
    }
    const bool room = QStorageInfo(QDir::homePath()).bytesAvailable() > s.total + (64 << 20);
    return QJsonObject{{"id", s.askId}, {"session", s.id}, {"from", deviceJson(s.from, s.fingerprint, !s.fingerprint.isEmpty())},
                       {"files", files}, {"count", s.files.size()}, {"photos", photos}, {"videos", videos}, {"programs", programs},
                       {"total", s.total}, {"room", room}, {"until", now() + kAskSeconds}, {"everyone", m_store.mode() == QLatin1String("everyone")},
                       {"everyoneUntil", m_store.everyoneUntil()}, {"typedCode", s.typedCode}, {"network", m_netName}, {"saveDir", m_store.saveDir()}};
}

Engine::InSession *Engine::sessionById(const QString &id)
{
    for (InSession *s : std::as_const(m_sessions)) if (s->id == id || s->askId == id) return s;
    return nullptr;
}

void Engine::answer(const QString &askId, bool accept, bool always, bool keepIt)
{
    InSession *s = sessionById(askId);
    if (!s || s->state != QLatin1String("asking")) return;
    if (qEnvironmentVariableIsSet("ZIRAH_NEARBY_DEBUG")) qWarning("zirah-nearby: answer %s: accept %d", qPrintable(askId), accept);
    if (s->timeout) { s->timeout->stop(); s->timeout->deleteLater(); s->timeout = nullptr; }
    emit askDone(s->askId);
    if (!accept || !s->pending || !s->pending->alive()) {
        if (s->pending) s->pending->respond(403, errorBody(QStringLiteral("Rejected")));
        finishSession(s, accept ? QStringLiteral("stopped") : QStringLiteral("declined"));
        return;
    }
    const QJsonObject device{{"fingerprint", s->fingerprint}, {"alias", s->from.alias}, {"model", s->from.deviceModel}, {"type", s->from.deviceType}};
    if (!s->fingerprint.isEmpty() && (keepIt || always) && !m_store.isKnown(s->fingerprint)) m_store.keep(device);
    if (always && !s->fingerprint.isEmpty()) m_store.setAutoAccept(s->fingerprint, true);

    QDir().mkpath(m_store.saveDir());
    QJsonObject tokens;
    for (InFile &f : s->files) {
        f.token = QString::fromLatin1(QCryptographicHash::hash(QUuid::createUuid().toRfc4122(), QCryptographicHash::Sha256).toHex().left(32));
        tokens.insert(f.offer.id, f.token);
    }
    s->state = QStringLiteral("receiving");
    s->historyId = newId();
    QJsonArray items;
    for (const InFile &f : std::as_const(s->files)) items.append(QJsonObject{{"name", f.relPath}, {"size", f.offer.size}, {"mime", f.offer.fileType}, {"program", f.program}});
    m_store.addHistory(QJsonObject{{"id", s->historyId}, {"dir", "in"}, {"time", now()}, {"peer", deviceJson(s->from, s->fingerprint, !s->fingerprint.isEmpty())},
                                   {"items", items}, {"total", s->total}, {"network", m_netName}, {"status", "receiving"}, {"saveDir", m_store.saveDir()}});
    s->pending->hold(false);
    s->pending->respond(200, json(QJsonObject{{"sessionId", s->id}, {"files", tokens}}));
    s->pending = nullptr;
    emit changed();
}

void Engine::onUpload(HttpRequest *req)
{
    const QString sid = req->query.queryItemValue(QStringLiteral("sessionId"));
    const QString fid = req->query.queryItemValue(QStringLiteral("fileId"));
    const QString token = req->query.queryItemValue(QStringLiteral("token"));
    InSession *s = sessionById(sid);
    if (!s || s->id != sid || s->state != QLatin1String("receiving") || !s->address.isEqual(req->peer)) {
        req->respond(403, errorBody(QStringLiteral("Invalid token or IP address")));
        return;
    }
    InFile *f = nullptr;
    for (InFile &x : s->files) if (x.offer.id == fid) f = &x;
    if (!f || f->token.isEmpty() || f->token != token || f->done || !f->partPath.isEmpty()) {
        req->respond(f && f->done ? 409 : 403, errorBody(QStringLiteral("Invalid token or IP address")));
        return;
    }
    // Written beside where it goes, hidden until all of it is in and checked
    const QString target = QDir(m_store.saveDir()).filePath(f->relPath);
    QDir().mkpath(QFileInfo(target).absolutePath());
    if (!QDir::cleanPath(QFileInfo(target).absoluteFilePath()).startsWith(QDir::cleanPath(m_store.saveDir()) + u'/')) {
        req->respond(400, errorBody(QStringLiteral("Bad file name")));
        return;
    }
    f->partPath = QFileInfo(target).absolutePath() + QStringLiteral("/.") + QFileInfo(target).fileName() + QStringLiteral(".nearby-part");
    auto *file = new HashingFile(f->partPath, this);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::NewOnly)) {
        QFile::remove(f->partPath);
        if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            delete file;
            f->partPath.clear();
            req->respond(500, errorBody(QStringLiteral("Can't write the file")));
            return;
        }
    }
    file->setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f->upload = req;
    f->sink = file;
    ++s->uploading;
    const QString sessionId = s->id, fileId = f->offer.id;
    QPointer<HttpRequest> r(req);
    req->streamBody(file, f->offer.size, [this, sessionId, fileId](qint64 written) {
        InSession *s = sessionById(sessionId);
        if (!s) return;
        qint64 got = 0;
        for (InFile &x : s->files) { if (x.offer.id == fileId) x.got = written; got += x.got; }
        s->got = got;
        emit changed();
    }, [this, sessionId, fileId, file, r](bool ok) {
        file->close();
        const QString sum = QString::fromLatin1(file->hash.result().toHex());
        file->deleteLater();
        InSession *s = sessionById(sessionId);
        if (!s) { QFile::remove(file->fileName()); return; }
        --s->uploading;
        InFile *f = nullptr;
        for (InFile &x : s->files) if (x.offer.id == fileId) f = &x;
        if (!f) return;
        const qint64 size = QFileInfo(f->partPath).size();
        if (!ok || size != f->offer.size) {
            QFile::remove(f->partPath);
            f->partPath.clear();
            f->got = 0;
            if (r) r->respond(400, errorBody(QStringLiteral("Incomplete")));
            return;
        }
        if (!f->offer.sha256.isEmpty() && f->offer.sha256 != sum) {
            QFile::remove(f->partPath);
            f->partPath.clear();
            if (r) r->respond(422, errorBody(QStringLiteral("Checksum mismatch")));
            return;
        }
        // In place, under a name that isn't taken, marked with where it came from
        const QString target = unusedPath(QDir(m_store.saveDir()).filePath(f->relPath));
        QFile::rename(f->partPath, target);
        f->finalPath = target;
        f->partPath.clear();
        f->done = true;
        const QString platform = localsend::platformOf(s->from.deviceType, s->from.deviceModel);
        setAttr(target, "user.zirah.via", QStringLiteral("nearby"));
        setAttr(target, "user.zirah.from", platform.isEmpty() ? s->from.alias : QStringLiteral("%1 (%2)").arg(s->from.alias, platform));
        setAttr(target, "user.zirah.saved-by", QStringLiteral("Nearby Share"));   // what came from outside (src/once/CONTRACT.md)
        setAttr(target, "user.zirah.downloaded", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        setAttr(target, "user.zirah.key", s->fingerprint.isEmpty() ? QStringLiteral("not shown") : Identity::shortForm(s->fingerprint));
        if (!f->offer.sha256.isEmpty()) setAttr(target, "user.zirah.checksum", QStringLiteral("sha256 match"));
        if (QDateTime m = QDateTime::fromString(f->offer.modified, Qt::ISODate); m.isValid()) {
            QFile t(target);
            if (t.open(QIODevice::ReadWrite)) t.setFileTime(m, QFileDevice::FileModificationTime);
        }
        if (r) r->respond(200);
        bool all = true;
        for (const InFile &x : std::as_const(s->files)) all = all && x.done;
        if (all) finishSession(s, QStringLiteral("done"));
        else emit changed();
    });
}

void Engine::onCancel(HttpRequest *req)
{
    InSession *s = sessionById(req->query.queryItemValue(QStringLiteral("sessionId")));
    if (!s || !s->address.isEqual(req->peer)) { req->respond(403, errorBody(QStringLiteral("Invalid session"))); return; }
    finishSession(s, QStringLiteral("stopped"));
    req->respond(200);
}

void Engine::stopReceiving(const QString &sessionId)
{
    if (InSession *s = sessionById(sessionId)) finishSession(s, QStringLiteral("stopped"));
}

void Engine::finishSession(InSession *s, const QString &state)
{
    if (qEnvironmentVariableIsSet("ZIRAH_NEARBY_DEBUG")) qWarning("zirah-nearby: session %s (%s) ends as %s", qPrintable(s->id), qPrintable(s->state), qPrintable(state));
    if (s->timeout) { s->timeout->stop(); s->timeout->deleteLater(); s->timeout = nullptr; }
    if (s->state == QLatin1String("asking")) emit askDone(s->askId);
    if (s->pending) { s->pending->respond(403, errorBody(QStringLiteral("Rejected"))); s->pending = nullptr; }
    s->state = state;
    // Half-written files go; finished ones stay
    QJsonArray items;
    qint64 got = 0;
    for (InFile &f : s->files) {
        // A file coming in now: its connection ends (the sender hears it stopped)
        if (f.upload && !f.done) f.upload->respond(403, errorBody(QStringLiteral("Stopped")));
        if (f.sink && !f.done) { f.sink->close(); f.sink->deleteLater(); }
        if (!f.partPath.isEmpty()) { QFile::remove(f.partPath); f.partPath.clear(); }
        if (f.done) {
            got += f.offer.size;
            items.append(QJsonObject{{"name", QFileInfo(f.finalPath).fileName()}, {"path", f.finalPath}, {"size", f.offer.size},
                                     {"mime", f.offer.fileType}, {"program", f.program}});
        }
    }
    if (!s->historyId.isEmpty()) {
        m_store.updateHistory(s->historyId, QJsonObject{{"items", items}, {"status", state}, {"got", got}, {"ended", now()}});
        if (!s->fingerprint.isEmpty())
            m_store.seen(QJsonObject{{"fingerprint", s->fingerprint}, {"alias", s->from.alias}, {"model", s->from.deviceModel}, {"type", s->from.deviceType}},
                         m_netName, 0, got);
        if (state == QLatin1String("done")) {
            for (const QJsonValue &e : m_store.history())
                if (e.toObject().value(QLatin1String("id")).toString() == s->historyId) emit received(e.toObject());
        }
    }
    m_sessions.removeAll(s);
    // Kept a little while for the shell's progress card, then gone
    delete s;
    emit changed();
}

QJsonArray Engine::incoming() const
{
    QJsonArray out;
    for (const InSession *s : std::as_const(m_sessions)) {
        if (s->state != QLatin1String("receiving")) continue;
        QString current;
        for (const InFile &f : s->files) if (!f.done && f.got > 0) current = f.relPath;
        int done = 0;
        for (const InFile &f : s->files) done += f.done;
        out.append(QJsonObject{{"id", s->id}, {"from", deviceJson(s->from, s->fingerprint, !s->fingerprint.isEmpty())},
                               {"count", s->files.size()}, {"done", done}, {"total", s->total}, {"got", s->got}, {"current", current},
                               {"started", s->started}});
    }
    return out;
}

QString Engine::shareLink(const QStringList &paths)
{
    // Like phone scanning in Zirah Reader: only on a network you trust, where the
    // security service opens the port
    if (m_netId.isEmpty()) return QStringLiteral("This computer isn’t on a network.");
    if (!m_trusted) return QStringLiteral("Sharing by link works only on a network you trust (Control Panel › Network).");
    if (m_address.isNull()) return QStringLiteral("This computer has no address on %1.").arg(m_netName);
    return m_link.open(m_address, paths, m_store.name());
}

QJsonArray Engine::asks() const
{
    QJsonArray out;
    for (const InSession *s : std::as_const(m_sessions)) if (s->state == QLatin1String("asking")) out.append(askJson(*s));
    return out;
}

void Engine::keep(const QString &fingerprint)
{
    for (const QJsonValue &v : m_store.notKept()) {
        const QJsonObject d = v.toObject();
        if (d.value(QLatin1String("fingerprint")).toString().compare(fingerprint, Qt::CaseInsensitive) == 0) { m_store.keep(d); return; }
    }
}
