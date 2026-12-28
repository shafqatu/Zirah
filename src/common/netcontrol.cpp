#include "netcontrol.h"
#include "radioswitch.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QProcess>
#include <QSocketNotifier>
#include <QStandardPaths>

#include <algorithm>

#include <fcntl.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
const QString kIwd = QStringLiteral("net.connman.iwd");
const QString kWifiHelper = QStringLiteral("/usr/libexec/zirah/zirah-wifi-helper");
// How long the switch keeps trying (a card restarted takes a few seconds to come back)
constexpr int kTurnOnFor = 45 * 1000;
// A card that fell over is restarted unasked at most this often (one that
// keeps falling over is left to the switch, and to the words when it gives up)
constexpr int kMendEvery = 2 * 60 * 1000;
bool s_mends = false;              // this program restarts cards that fell over (the desktop)
NetControl *s_mender = nullptr;    // and this one of its NetControls does it

QJsonValue prop(const QJsonObject &iface, const char *name) { return iface.value(QLatin1String(name)).toObject().value(QLatin1String("data")); }

int barsFor(int dbm)   // iwd gives 100 × dBm
{
    const int d = dbm / 100;
    if (d >= -60) return 4;
    if (d >= -67) return 3;
    if (d >= -75) return 2;
    return 1;
}

QString securityWords(const QString &type, bool known)
{
    if (type == QLatin1String("open")) return QObject::tr("Open: others nearby can see what you send");
    if (type == QLatin1String("wep")) return QObject::tr("Old and unsafe security (WEP)");
    if (type == QLatin1String("8021x")) return known ? QObject::tr("Enterprise (WPA Enterprise)") : QObject::tr("Enterprise: needs settings from your IT team");
    return QObject::tr("Secured (WPA Personal)");
}

void busctl(QObject *ctx, const QStringList &args, std::function<void(const QByteArray &)> done)
{
    auto *p = new QProcess(ctx);
    QObject::connect(p, &QProcess::finished, ctx, [p, done] {
        p->deleteLater();
        if (p->exitStatus() == QProcess::NormalExit && p->exitCode() == 0) done(p->readAllStandardOutput());
        else done({});
    });
    p->start(QStringLiteral("busctl"), QStringList{QStringLiteral("--system"), QStringLiteral("--json=short")} + args);
}

QString defaultRouter(const QString &iface)
{
    QFile route(QStringLiteral("/proc/net/route"));
    if (!route.open(QIODevice::ReadOnly)) return {};
    // readAll, not atEnd(): /proc files report size 0, so QFile::atEnd() is true before anything is read
    for (const QByteArray &row : route.readAll().split('\n').mid(1)) {
        const QList<QByteArray> w = row.simplified().split(' ');
        if (w.size() > 2 && QString::fromLatin1(w[0]) == iface && w[1] == "00000000") {
            const quint32 g = w[2].toUInt(nullptr, 16);
            return QStringLiteral("%1.%2.%3.%4").arg(g & 0xff).arg((g >> 8) & 0xff).arg((g >> 16) & 0xff).arg((g >> 24) & 0xff);
        }
    }
    return {};
}
}   // namespace

NetControl::NetControl(QObject *parent) : QObject(parent)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(250);
    connect(&m_debounce, &QTimer::timeout, this, &NetControl::refresh);
    // iwd tells what changes; so does the kernel for wired links (below)
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(kIwd, QString(), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this, SLOT(propertiesChanged()));
    bus.connect(kIwd, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesAdded"), this, SLOT(propertiesChanged()));
    bus.connect(kIwd, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesRemoved"), this, SLOT(propertiesChanged()));
    m_poll.setInterval(5000);
    connect(&m_poll, &QTimer::timeout, this, [this] { readWired(); });
    // Wired links: the kernel tells when a cable, a link or an address comes
    // or goes (rtnetlink), so they're read then, not every few seconds; the
    // clock only if that can't be listened to
    m_wiredSoon.setSingleShot(true);
    m_wiredSoon.setInterval(250);
    connect(&m_wiredSoon, &QTimer::timeout, this, [this] { readWired(); });
    m_linkFd = ::socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_ROUTE);
    sockaddr_nl groups{};
    groups.nl_family = AF_NETLINK;
    groups.nl_groups = RTMGRP_LINK | RTMGRP_IPV4_IFADDR;
    if (m_linkFd >= 0 && ::bind(m_linkFd, reinterpret_cast<sockaddr *>(&groups), sizeof groups) == 0) {
        m_linkNotifier = new QSocketNotifier(m_linkFd, QSocketNotifier::Read, this);
        connect(m_linkNotifier, &QSocketNotifier::activated, this, [this] {
            // What changed doesn't matter: emptied, then everything read once
            char buf[8192];
            while (::recv(m_linkFd, buf, sizeof buf, 0) > 0) {}
            if (!m_wiredSoon.isActive()) m_wiredSoon.start();
        });
    } else {
        if (m_linkFd >= 0) ::close(m_linkFd);
        m_linkFd = -1;
        m_poll.start();
    }
    // The radio's switches: /dev/rfkill tells each change (the person at the
    // computer may read it: systemd's uaccess). Without it iwd still tells
    // when its card's switch changes
    m_rfkillFd = ::open("/dev/rfkill", O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (m_rfkillFd >= 0) {
        m_rfkillNotifier = new QSocketNotifier(m_rfkillFd, QSocketNotifier::Read, this);
        connect(m_rfkillNotifier, &QSocketNotifier::activated, this, [this] {
            char buf[512];
            while (::read(m_rfkillFd, buf, sizeof buf) > 0) {}
            m_debounce.start();
        });
    }
    m_settle.setSingleShot(true);
    m_settle.setInterval(1500);
    connect(&m_settle, &QTimer::timeout, this, &NetControl::refresh);
    // A card restarted by someone else (the desktop does it unasked) says so here too
    m_runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    m_who = QStringLiteral("%1.%2").arg(QCoreApplication::applicationPid()).arg(quintptr(this), 0, 16);
    m_noteAge.setSingleShot(true);
    m_noteAge.setInterval(61 * 1000);
    connect(&m_noteAge, &QTimer::timeout, this, &NetControl::readRestartNote);
    if (!m_runtimeDir.isEmpty() && QDir().mkpath(m_runtimeDir + QStringLiteral("/zirah-wifi"))) {
        QFile::setPermissions(m_runtimeDir + QStringLiteral("/zirah-wifi"), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        m_notes = new QFileSystemWatcher({m_runtimeDir + QStringLiteral("/zirah-wifi")}, this);
        connect(m_notes, &QFileSystemWatcher::directoryChanged, this, &NetControl::readRestartNote);
        m_elsewhere = radioswitch::restartingElsewhere(m_runtimeDir.toStdString(), m_who.toStdString());
        if (m_elsewhere) m_noteAge.start();
    }
    refresh();
}

void NetControl::readRestartNote()
{
    if (m_runtimeDir.isEmpty()) return;
    const bool e = radioswitch::restartingElsewhere(m_runtimeDir.toStdString(), m_who.toStdString());
    if (e) m_noteAge.start();
    if (e == m_elsewhere) return;
    m_elsewhere = e;
    emit changed();
    if (!e) m_debounce.start();   // the card back: read afresh
}

void NetControl::mendCardsInThisProgram() { s_mends = true; }

NetControl::~NetControl()
{
    if (s_mender == this) s_mender = nullptr;
    if (m_restarting && !m_runtimeDir.isEmpty()) radioswitch::removeRestartNote(m_runtimeDir.toStdString(), m_who.toStdString());
    delete m_linkNotifier;
    if (m_linkFd >= 0) ::close(m_linkFd);
    delete m_rfkillNotifier;
    if (m_rfkillFd >= 0) ::close(m_rfkillFd);
}

void NetControl::propertiesChanged() { m_debounce.start(); }

void NetControl::refresh()
{
    readWired();
    busctl(this, {QStringLiteral("call"), kIwd, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects")},
           [this](const QByteArray &out) { readObjects(out); });
}

void NetControl::readObjects(const QByteArray &json)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    const bool iwdHere = doc.isObject();       // (busctl gives nothing when iwd isn't there)
    const bool wasOn = m_powered;
    const QJsonObject objects = doc.object().value(QLatin1String("data")).toArray().first().toObject();
    bool anyDevice = false;                    // in any mode: the hotspot's is in "ap"
    m_device.clear(); m_station.clear(); m_iface.clear(); m_connectedPath.clear(); m_adapter.clear();
    m_networkInfo.clear(); m_known.clear(); m_saved.clear();
    QHash<QString, bool> here;   // saved networks in range (their paths) → connected
    m_powered = false; m_scanning = false; m_state = QStringLiteral("off");
    for (auto it = objects.begin(); it != objects.end(); ++it) {
        const QJsonObject ifaces = it.value().toObject();
        if (m_adapter.isEmpty() && ifaces.contains(QLatin1String("net.connman.iwd.Adapter"))) m_adapter = it.key();
        const QJsonObject dev = ifaces.value(QLatin1String("net.connman.iwd.Device")).toObject();
        if (!dev.isEmpty()) anyDevice = true;
        if (!dev.isEmpty() && m_device.isEmpty() && prop(dev, "Mode").toString() == QLatin1String("station")) {
            m_device = it.key();
            m_iface = prop(dev, "Name").toString();
            m_powered = prop(dev, "Powered").toBool();
        }
        const QJsonObject st = ifaces.value(QLatin1String("net.connman.iwd.Station")).toObject();
        if (!st.isEmpty() && (m_station.isEmpty() || it.key() == m_device)) {
            m_station = it.key();
            m_state = prop(st, "State").toString();
            m_scanning = prop(st, "Scanning").toBool();
            m_connectedPath = prop(st, "ConnectedNetwork").toString();
        }
        const QJsonObject net = ifaces.value(QLatin1String("net.connman.iwd.Network")).toObject();
        if (!net.isEmpty()) {
            const QString saved = prop(net, "KnownNetwork").toString();
            const bool connected = prop(net, "Connected").toBool();
            m_networkInfo.insert(it.key(), QVariantMap{{"name", prop(net, "Name").toString()}, {"type", prop(net, "Type").toString()},
                                                       {"known", !saved.isEmpty()}, {"connected", connected}});
            if (!saved.isEmpty()) here[saved] = here.value(saved) || connected;
        }
        const QJsonObject kn = ifaces.value(QLatin1String("net.connman.iwd.KnownNetwork")).toObject();
        if (!kn.isEmpty()) {
            m_known.insert(prop(kn, "Name").toString(), QVariantMap{{"path", it.key()}, {"autoConnect", prop(kn, "AutoConnect").toBool()}, {"type", prop(kn, "Type").toString()}});
            const QDateTime last = QDateTime::fromString(prop(kn, "LastConnectedTime").toString(), Qt::ISODate);
            m_saved << QVariantMap{{"path", it.key()}, {"name", prop(kn, "Name").toString()}, {"type", prop(kn, "Type").toString()},
                                   {"autoConnect", prop(kn, "AutoConnect").toBool()}, {"lastUsed", last.isValid() ? double(last.toMSecsSinceEpoch()) : 0.0}};
        }
    }
    for (QVariant &v : m_saved) {
        QVariantMap s = v.toMap();
        const QString path = s.value(QStringLiteral("path")).toString();
        s.insert(QStringLiteral("inRange"), here.contains(path));
        s.insert(QStringLiteral("connected"), here.value(path));
        v = s;
    }
    std::stable_sort(m_saved.begin(), m_saved.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        const bool xc = x.value(QStringLiteral("connected")).toBool(), yc = y.value(QStringLiteral("connected")).toBool();
        return xc != yc ? xc : x.value(QStringLiteral("lastUsed")).toDouble() > y.value(QStringLiteral("lastUsed")).toDouble();
    });
    if (m_device.isEmpty()) m_station.clear();
    // The radio's switches. A card in the computer that iwd has nothing for
    // (its driver gave up, or a switch cut it off) keeps the Wi-Fi switch: a
    // radio the kernel lists, a card Wi-Fi was on before, or one a driver took
    readRadio();
    if (!m_device.isEmpty()) m_seenWifi = true;
    m_cardHere = iwdHere && !anyDevice && (m_soft || m_hard || m_radioCard || m_seenWifi || radioswitch::wifiCardOnPci({}, true));
    if (m_soft || m_hard) m_powered = false;
    if (!m_powered) m_state = QStringLiteral("off");
    mendIfFallen(wasOn);
    keepTurningOn();
    if (m_station.isEmpty() || !m_powered) {
        m_networks.clear();
        emit changed();
        return;
    }
    busctl(this, {QStringLiteral("call"), kIwd, m_station, QStringLiteral("net.connman.iwd.Station"), QStringLiteral("GetOrderedNetworks")},
           [this](const QByteArray &out) { readOrder(out); });
}

void NetControl::readOrder(const QByteArray &json)
{
    QVariantList list;
    const QJsonArray order = QJsonDocument::fromJson(json).object().value(QLatin1String("data")).toArray().first().toArray();
    for (const QJsonValue &v : order) {
        const QJsonArray pair = v.toArray();
        const QString path = pair.at(0).toString();
        const int dbm = pair.at(1).toInt();
        const QVariantMap info = m_networkInfo.value(path).toMap();
        if (info.isEmpty()) continue;
        const QString name = info.value(QStringLiteral("name")).toString();
        const QString type = info.value(QStringLiteral("type")).toString();
        const bool known = info.value(QStringLiteral("known")).toBool();
        const bool connected = path == m_connectedPath;
        list << QVariantMap{{"path", path}, {"name", name}, {"type", type}, {"security", securityWords(type, known)}, {"bars", barsFor(dbm)},
                            {"dbm", dbm / 100}, {"known", known}, {"connected", connected},
                            {"autoConnect", m_known.value(name).toMap().value(QStringLiteral("autoConnect"), true)},
                            {"canJoin", type != QLatin1String("8021x") || known}};
    }
    // The connected network first
    std::stable_sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("connected")).toBool() && !b.toMap().value(QStringLiteral("connected")).toBool();
    });
    m_networks = list;
    emit changed();
}

void NetControl::readWired()
{
    QVariantMap w{{"present", false}, {"connected", false}};
    for (const QNetworkInterface &nif : QNetworkInterface::allInterfaces()) {
        if (nif.type() != QNetworkInterface::Ethernet || nif.name().startsWith(QLatin1String("wl"))) continue;
        if (!QFile::exists(QStringLiteral("/sys/class/net/%1/device").arg(nif.name()))) continue;   // real hardware (or the VM's), not bridges
        QFile carrier(QStringLiteral("/sys/class/net/%1/carrier").arg(nif.name()));
        const bool up = carrier.open(QIODevice::ReadOnly) && carrier.readAll().trimmed() == "1";
        QFile speedF(QStringLiteral("/sys/class/net/%1/speed").arg(nif.name()));
        const int speed = speedF.open(QIODevice::ReadOnly) ? speedF.readAll().trimmed().toInt() : 0;
        QString address;
        for (const QNetworkAddressEntry &e : nif.addressEntries())
            if (e.ip().protocol() == QAbstractSocket::IPv4Protocol) { address = e.ip().toString(); break; }
        w = {{"present", true}, {"connected", up}, {"iface", nif.name()}, {"speed", speed > 0 ? speed : 0}, {"address", address}};
        if (up) break;
    }
    if (w != m_wired) {
        m_wired = w;
        emit changed();
    }
}

QVariantMap NetControl::current() const
{
    for (const QVariant &v : m_networks)
        if (v.toMap().value(QStringLiteral("connected")).toBool()) return v.toMap();
    return {};
}

void NetControl::setError(const QString &e)
{
    m_error = e;
    emit changed();
}

void NetControl::clearError() { setError({}); }

void NetControl::readRadio()
{
    const radioswitch::State s = radioswitch::read(radioswitch::Kind::Wifi);
    m_soft = s.soft;
    m_hard = s.hard;
    m_anySoft = s.anySoft;
    m_radioCard = s.card;
}

QString NetControl::blocked() const { return m_hard ? QStringLiteral("hard") : m_soft ? QStringLiteral("soft") : QString(); }

QString NetControl::blockedWords() const
{
    if (!m_hard) return {};
    // Acer's key for the radios is Fn+F3 on its laptops (the Predator Helios too)
    static const bool acer = [] {
        QFile f(QStringLiteral("/sys/class/dmi/id/sys_vendor"));
        return f.open(QIODevice::ReadOnly) && f.readAll().trimmed().startsWith("Acer");
    }();
    if (acer) return tr("The computer’s own key turned Wi-Fi off. Press %1 to turn it on again.").arg(QStringLiteral("Fn+F3"));
    return tr("The computer’s own key or switch turned Wi-Fi off (often one with an aeroplane on it). Press it to turn Wi-Fi on again.");
}

QString NetControl::busy() const { return m_restarting || m_elsewhere ? tr("Restarting Wi-Fi…") : QString(); }

void NetControl::setPowered(bool on)
{
    if (!on) {
        m_wantOn = false;
        if (m_device.isEmpty()) return;
        QDBusMessage m = QDBusMessage::createMethodCall(kIwd, m_device, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Set"));
        m << QStringLiteral("net.connman.iwd.Device") << QStringLiteral("Powered") << QVariant::fromValue(QDBusVariant(false));
        QDBusConnection::systemBus().asyncCall(m);
        return;
    }
    if (!wifiPresent()) return;
    m_wantOn = true;
    m_restarted = false;
    m_powerTries = 0;
    m_wantSince.start();
    m_error.clear();
    readRadio();
    if (m_anySoft) {
        // Every soft block of Wi-Fi: the card's own and the laptop's own,
        // which can be what holds the card hard off. The helper when this
        // person can't write /dev/rfkill, iwd (the card's own) when that fails too
        if (!radioswitch::unblock(radioswitch::Kind::Wifi)) {
            auto *p = new QProcess(this);
            connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
                p->deleteLater();
                if ((st != QProcess::NormalExit || code != 0) && !m_adapter.isEmpty()) {
                    QDBusMessage m = QDBusMessage::createMethodCall(kIwd, m_adapter, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Set"));
                    m << QStringLiteral("net.connman.iwd.Adapter") << QStringLiteral("Powered") << QVariant::fromValue(QDBusVariant(true));
                    QDBusConnection::systemBus().asyncCall(m);
                }
                m_settle.start();
            });
            p->start(QStringLiteral("pkexec"), {kWifiHelper, QStringLiteral("unblock"), QStringLiteral("wifi")});
        }
        m_settle.start();   // then iwd turns the card on by itself, or keepTurningOn does
        emit changed();
        return;
    }
    emit changed();
    keepTurningOn();
}

void NetControl::keepTurningOn()
{
    if (!m_wantOn) return;
    if (m_powered) { m_wantOn = false; return; }                        // on: done
    if (m_wantSince.elapsed() > kTurnOnFor) {
        // A hard block says what to do by itself (blockedWords); anything else didn't work
        if (m_hard) m_wantOn = false;
        else giveUp();
        return;
    }
    // A step under way (here, or a restart by another program), a block just lifted, or the computer's own key to press
    if (m_poweringUp || m_restarting || m_elsewhere || m_settle.isActive() || m_soft || m_hard) {
        if (!m_settle.isActive() && !m_poweringUp && !m_restarting) m_settle.start();   // (look again: the key may be pressed)
        return;
    }
    // A card that lost its settings comes back only set up afresh: restarted at once
    if (!m_restarted && (!m_device.isEmpty() || m_cardHere) && radioswitch::wifiCardLostSettings()) {
        restartCard();
        return;
    }
    // The card: turned on (twice: iwd may say yes and the card still not
    // come on), then restarted once, then given up on
    if (!m_device.isEmpty()) {
        if (m_powerTries < 2) powerUp();
        else if (!m_restarted) restartCard();
        else giveUp();
    } else if (m_cardHere && !m_restarted) {
        restartCard();
    } else {
        m_settle.start();                                               // iwd picking the card up
    }
}

void NetControl::powerUp()
{
    m_poweringUp = true;
    ++m_powerTries;
    QDBusMessage m = QDBusMessage::createMethodCall(kIwd, m_device, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Set"));
    m << QStringLiteral("net.connman.iwd.Device") << QStringLiteral("Powered") << QVariant::fromValue(QDBusVariant(true));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 20000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        m_poweringUp = false;
        const QDBusMessage r = w->reply();
        if (r.type() == QDBusMessage::ErrorMessage && m_wantOn) {
            readRadio();
            const QString n = r.errorName();
            // A switch meanwhile (the key), or iwd still busy with the card: look again soon
            if (m_soft || m_hard || n.endsWith(QLatin1String("Busy")) || n.endsWith(QLatin1String("InProgress"))) {
                --m_powerTries;
                m_settle.start();
                return;
            }
            // The card didn't come on: restart it once, as unplugging it would
            qWarning().noquote() << "zirah: Wi-Fi didn't turn on:" << n << r.errorMessage();
            if (!m_restarted) restartCard();
            else giveUp();
            return;
        }
        m_settle.start();   // on in a moment, or tried again
        refresh();
    });
}

void NetControl::restartCard()
{
    m_restarting = m_restarted = true;
    if (!m_runtimeDir.isEmpty()) radioswitch::writeRestartNote(m_runtimeDir.toStdString(), m_who.toStdString());
    emit changed();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        m_restarting = false;
        if (!m_runtimeDir.isEmpty()) radioswitch::removeRestartNote(m_runtimeDir.toStdString(), m_who.toStdString());
        if (st != QProcess::NormalExit || code != 0) {
            qWarning().noquote() << "zirah: Wi-Fi card not restarted:" << QString::fromUtf8(p->readAllStandardError()).trimmed();
            giveUp();
            return;
        }
        m_powerTries = 0;
        m_settle.start();   // iwd picks the card up again
        refresh();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        m_restarting = false;
        if (!m_runtimeDir.isEmpty()) radioswitch::removeRestartNote(m_runtimeDir.toStdString(), m_who.toStdString());
        giveUp();
    });
    p->start(QStringLiteral("pkexec"), {kWifiHelper, QStringLiteral("restart")});
}

// Wi-Fi went off without anyone asking, no switch holds it off, and the card
// lost its settings (it was reset behind its driver's back: the Acer's AX200,
// docs/design.md "When Wi-Fi stops"). It's turned on again the way the switch
// does it, which restarts the card first; "Restarting Wi-Fi…" meanwhile
void NetControl::mendIfFallen(bool wasOn)
{
    if (!s_mends || !wasOn || m_powered || m_soft || m_hard || m_wantOn || m_restarting || m_elsewhere) return;
    if (!s_mender) s_mender = this;
    if (s_mender != this) return;
    if (m_lastMend.isValid() && m_lastMend.elapsed() < kMendEvery) return;
    if (!radioswitch::wifiCardLostSettings()) return;
    qInfo().noquote() << "zirah: the Wi-Fi card lost its settings (it was reset behind its driver's back): restarting it";
    m_lastMend.start();
    m_wantOn = true;
    m_restarted = false;
    m_powerTries = 0;
    m_wantSince.start();
    m_error.clear();
}

void NetControl::giveUp()
{
    m_wantOn = false;
    setError(tr("Wi-Fi didn’t start. Restarting the computer may help."));
}

void NetControl::scan()
{
    if (m_station.isEmpty()) return;
    QDBusConnection::systemBus().asyncCall(QDBusMessage::createMethodCall(kIwd, m_station, QStringLiteral("net.connman.iwd.Station"), QStringLiteral("Scan")));
}

void NetControl::join(const QString &path)
{
    if (path.isEmpty()) return;
    m_joining = path;
    m_error.clear();
    emit changed();
    QDBusMessage m = QDBusMessage::createMethodCall(kIwd, path, QStringLiteral("net.connman.iwd.Network"), QStringLiteral("Connect"));
    // iwd asks the agent (the shell) for the password and waits for it
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 3 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, path](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (m_joining == path) m_joining.clear();
        if (r.type() == QDBusMessage::ErrorMessage) {
            const QString n = r.errorName();
            const QString name = m_networkInfo.value(path).toMap().value(QStringLiteral("name")).toString();
            if (n.endsWith(QLatin1String("Aborted")) || n.endsWith(QLatin1String("Canceled"))) setError({});
            else if (n.endsWith(QLatin1String("NotConfigured"))) setError(tr("%1 needs settings from your IT team (an enterprise network).").arg(name));
            else if (n.endsWith(QLatin1String("Failed")) || n.endsWith(QLatin1String("InvalidFormat")))
                setError(tr("Couldn’t join %1. If it asked for a password, check it and try again.").arg(name));
            else if (n.endsWith(QLatin1String("Busy")) || n.endsWith(QLatin1String("InProgress"))) setError({});
            else setError(tr("Couldn’t join %1: %2").arg(name, r.errorMessage()));
        }
        refresh();
    });
}

void NetControl::joinHidden(const QString &name)
{
    if (m_station.isEmpty() || name.trimmed().isEmpty()) return;
    m_joining = QStringLiteral("hidden:") + name;
    m_error.clear();
    emit changed();
    QDBusMessage m = QDBusMessage::createMethodCall(kIwd, m_station, QStringLiteral("net.connman.iwd.Station"), QStringLiteral("ConnectHiddenNetwork"));
    m << name.trimmed();
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 3 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, name](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        m_joining.clear();
        if (r.type() == QDBusMessage::ErrorMessage) {
            if (r.errorName().endsWith(QLatin1String("NotFound"))) setError(tr("No network called %1 answered. Check the name; capitals count.").arg(name));
            else if (!r.errorName().endsWith(QLatin1String("Aborted")) && !r.errorName().endsWith(QLatin1String("Canceled")))
                setError(tr("Couldn’t join %1: %2").arg(name, r.errorMessage()));
        }
        refresh();
    });
}

void NetControl::disconnectWifi()
{
    if (m_station.isEmpty()) return;
    QDBusConnection::systemBus().asyncCall(QDBusMessage::createMethodCall(kIwd, m_station, QStringLiteral("net.connman.iwd.Station"), QStringLiteral("Disconnect")));
}

QString NetControl::knownPath(const QString &name) const { return m_known.value(name).toMap().value(QStringLiteral("path")).toString(); }

void NetControl::forget(const QString &name)
{
    const QString path = knownPath(name);
    if (path.isEmpty()) return;
    QDBusConnection::systemBus().asyncCall(QDBusMessage::createMethodCall(kIwd, path, QStringLiteral("net.connman.iwd.KnownNetwork"), QStringLiteral("Forget")));
}

void NetControl::forgetSaved(const QString &path)
{
    QString name;
    for (const QVariant &v : std::as_const(m_saved))
        if (v.toMap().value(QStringLiteral("path")).toString() == path) name = v.toMap().value(QStringLiteral("name")).toString();
    if (path.isEmpty() || name.isEmpty()) return;
    m_error.clear();
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(QDBusMessage::createMethodCall(
                  kIwd, path, QStringLiteral("net.connman.iwd.KnownNetwork"), QStringLiteral("Forget"))), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, name](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() == QDBusMessage::ErrorMessage) setError(tr("Couldn’t forget %1: %2").arg(name, r.errorMessage()));
        refresh();
    });
}

void NetControl::setAutoConnect(const QString &name, bool on)
{
    const QString path = knownPath(name);
    if (path.isEmpty()) return;
    QDBusMessage m = QDBusMessage::createMethodCall(kIwd, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Set"));
    m << QStringLiteral("net.connman.iwd.KnownNetwork") << QStringLiteral("AutoConnect") << QVariant::fromValue(QDBusVariant(on));
    QDBusConnection::systemBus().asyncCall(m);
}

QVariantMap NetControl::details()
{
    QVariantMap d = current();
    if (d.isEmpty() || m_station.isEmpty()) return d;
    // Mode, frequency and speed, from iwd's diagnostics
    QProcess p;
    p.start(QStringLiteral("busctl"), {QStringLiteral("--system"), QStringLiteral("--json=short"), QStringLiteral("call"), kIwd, m_station,
                                       QStringLiteral("net.connman.iwd.StationDiagnostic"), QStringLiteral("GetDiagnostics")});
    if (p.waitForFinished(2000)) {
        const QJsonObject diag = QJsonDocument::fromJson(p.readAllStandardOutput()).object().value(QLatin1String("data")).toArray().first().toObject();
        const int freq = diag.value(QLatin1String("Frequency")).toObject().value(QLatin1String("data")).toInt();
        auto field = [&diag](const char *k) { return diag.value(QLatin1String(k)).toObject().value(QLatin1String("data")); };
        QString mode = field("RxMode").toString();
        if (mode.isEmpty()) mode = field("TxMode").toString();
        // The faster way (sending or receiving), in 100 kbit/s
        const int rate = qMax(field("RxBitrate").toInt(), field("TxBitrate").toInt());
        const QString sec = diag.value(QLatin1String("Security")).toObject().value(QLatin1String("data")).toString();
        QStringList signal;
        if (!mode.isEmpty()) signal << (mode.contains(QLatin1String("ax")) ? tr("Wi-Fi 6") : mode.contains(QLatin1String("ac")) ? tr("Wi-Fi 5") : mode.contains(QLatin1String("n")) ? tr("Wi-Fi 4") : mode);
        if (freq > 0) signal << (freq >= 5900 ? tr("6 GHz") : freq >= 4900 ? tr("5 GHz") : tr("2.4 GHz"));
        if (rate > 0) signal << (rate >= 10000 ? tr("%1 Gb/s").arg(rate / 10000.0, 0, 'f', 1) : tr("%1 Mb/s").arg(rate / 10));
        d.insert(QStringLiteral("signalWords"), signal.join(QStringLiteral(", ")));
        if (!sec.isEmpty()) d.insert(QStringLiteral("securityName"), QString(sec).replace(u'-', u' '));
    }
    // Addresses (systemd-networkd), the router, the names (systemd-resolved)
    const QNetworkInterface nif = QNetworkInterface::interfaceFromName(m_iface);
    QString v4, v6;
    for (const QNetworkAddressEntry &e : nif.addressEntries()) {
        if (e.ip().protocol() == QAbstractSocket::IPv4Protocol && v4.isEmpty()) v4 = e.ip().toString();
        else if (e.ip().protocol() == QAbstractSocket::IPv6Protocol && !e.ip().isLinkLocal() && v6.isEmpty()) v6 = e.ip().toString();
    }
    d.insert(QStringLiteral("address"), v4);
    d.insert(QStringLiteral("address6"), v6);
    d.insert(QStringLiteral("router"), defaultRouter(m_iface));
    d.insert(QStringLiteral("mac"), nif.hardwareAddress().toLower());
    QProcess r;
    r.start(QStringLiteral("resolvectl"), {QStringLiteral("dns"), m_iface});
    if (r.waitForFinished(2000)) d.insert(QStringLiteral("dns"), QString::fromUtf8(r.readAllStandardOutput()).section(u':', 1).trimmed());
    d.insert(QStringLiteral("iface"), m_iface);
    return d;
}
