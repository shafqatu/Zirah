#include "p2p.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusVariant>

namespace
{
const QString kIwd = QStringLiteral("net.connman.iwd");
const QString kDevice = QStringLiteral("net.connman.iwd.p2p.Device");
const QString kPeer = QStringLiteral("net.connman.iwd.p2p.Peer");
const QString kDisplay = QStringLiteral("net.connman.iwd.p2p.Display");
const QString kServices = QStringLiteral("net.connman.iwd.p2p.ServiceManager");
const QString kWsc = QStringLiteral("net.connman.iwd.SimpleConfiguration");
const QString kProps = QStringLiteral("org.freedesktop.DBus.Properties");
const QString kObjects = QStringLiteral("org.freedesktop.DBus.ObjectManager");
constexpr quint16 kRtspPort = 7236;

using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

QDBusConnection bus() { return QDBusConnection::systemBus(); }
}

Q_DECLARE_METATYPE(Interfaces)
Q_DECLARE_METATYPE(Objects)

P2P::P2P(QObject *parent)
    : QObject(parent)
{
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Objects>();
    bus().connect(kIwd, QStringLiteral("/"), kObjects, QStringLiteral("InterfacesAdded"), this,
                  SLOT(onInterfacesAdded(QDBusObjectPath, QVariantMap)));
    bus().connect(kIwd, QStringLiteral("/"), kObjects, QStringLiteral("InterfacesRemoved"), this,
                  SLOT(onInterfacesRemoved(QDBusObjectPath, QStringList)));
    bus().connect(kIwd, QString(), kProps, QStringLiteral("PropertiesChanged"), this,
                  SLOT(onPropertiesChanged(QString, QVariantMap, QStringList, QDBusMessage)));
    load();
}

P2P::~P2P()
{
    setDiscovering(false);
    if (m_registered)
        bus().call(QDBusMessage::createMethodCall(kIwd, QStringLiteral("/net/connman/iwd"), kServices, QStringLiteral("UnregisterDisplayService")),
                   QDBus::NoBlock);
}

void P2P::load()
{
    QDBusMessage call = QDBusMessage::createMethodCall(kIwd, QStringLiteral("/"), kObjects, QStringLiteral("GetManagedObjects"));
    const QDBusReply<Objects> reply = bus().call(call, QDBus::Block, 3000);
    if (!reply.isValid()) return;   // no iwd (wired-only computer)
    const Objects objects = reply.value();
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const QString path = it.key().path();
        for (auto i = it.value().cbegin(); i != it.value().cend(); ++i) readPeer(path, i.key(), i.value());
    }
}

void P2P::readPeer(const QString &path, const QString &interface, const QVariantMap &props)
{
    if (interface == kDevice) {
        if (m_device.isEmpty()) m_device = path;
        if (path == m_device) {
            if (props.contains(QStringLiteral("AvailableConnections"))) m_available = props.value(QStringLiteral("AvailableConnections")).toInt();
            if (props.contains(QStringLiteral("Enabled")) && !m_discovering) m_wasEnabled = props.value(QStringLiteral("Enabled")).toBool();
        }
        return;
    }
    if (interface != kPeer && interface != kDisplay) return;
    Peer &p = m_peers[path];
    p.path = path;
    if (interface == kPeer) {
        if (props.contains(QStringLiteral("Name"))) p.name = props.value(QStringLiteral("Name")).toString();
        if (props.contains(QStringLiteral("Address"))) p.address = props.value(QStringLiteral("Address")).toString();
        if (props.contains(QStringLiteral("DeviceCategory"))) p.category = props.value(QStringLiteral("DeviceCategory")).toString();
        if (props.contains(QStringLiteral("DeviceSubcategory"))) p.subcategory = props.value(QStringLiteral("DeviceSubcategory")).toString();
        if (props.contains(QStringLiteral("Connected"))) p.connected = props.value(QStringLiteral("Connected")).toBool();
        if (props.contains(QStringLiteral("ConnectedInterface"))) p.interface = props.value(QStringLiteral("ConnectedInterface")).toString();
        if (props.contains(QStringLiteral("ConnectedIP"))) p.ip = props.value(QStringLiteral("ConnectedIP")).toString();
        if (!p.connected) p.interface.clear(), p.ip.clear();
    } else {
        if (props.contains(QStringLiteral("Sink"))) p.sink = props.value(QStringLiteral("Sink")).toBool();
        if (props.contains(QStringLiteral("HasAudio"))) p.audio = props.value(QStringLiteral("HasAudio")).toBool();
        if (props.contains(QStringLiteral("HasContentProtection"))) p.contentProtection = props.value(QStringLiteral("HasContentProtection")).toBool();
    }
}

void P2P::onInterfacesAdded(const QDBusObjectPath &path, const QVariantMap &interfaces)
{
    // Qt hands a{sa{sv}} over as a QDBusArgument inside the map's values
    for (auto it = interfaces.cbegin(); it != interfaces.cend(); ++it) {
        QVariantMap props;
        if (it.value().canConvert<QDBusArgument>()) it.value().value<QDBusArgument>() >> props;
        else props = it.value().toMap();
        readPeer(path.path(), it.key(), props);
    }
    emit changed();
}

void P2P::onInterfacesRemoved(const QDBusObjectPath &path, const QStringList &interfaces)
{
    if (interfaces.contains(kPeer) && m_peers.remove(path.path())) emit changed();
    if (interfaces.contains(kDisplay) && m_peers.contains(path.path())) {
        m_peers[path.path()].sink = false;
        emit changed();
    }
    if (interfaces.contains(kDevice) && path.path() == m_device) {
        m_device.clear();
        m_peers.clear();
        emit changed();
    }
}

void P2P::onPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &, const QDBusMessage &msg)
{
    if (interface != kPeer && interface != kDisplay && interface != kDevice) return;
    readPeer(msg.path(), interface, changed);
    emit this->changed();
}

QList<P2P::Peer> P2P::displays() const
{
    QList<Peer> out;
    for (const Peer &p : m_peers)
        if (p.sink && !p.name.isEmpty()) out.append(p);
    return out;
}

const P2P::Peer *P2P::peer(const QString &path) const
{
    auto it = m_peers.constFind(path);
    return it == m_peers.cend() ? nullptr : &*it;
}

void P2P::setEnabled(bool on)
{
    if (m_device.isEmpty()) return;
    QDBusMessage set = QDBusMessage::createMethodCall(kIwd, m_device, kProps, QStringLiteral("Set"));
    set << kDevice << QStringLiteral("Enabled") << QVariant::fromValue(QDBusVariant(on));
    bus().call(set, QDBus::Block, 3000);
}

void P2P::registerSource()
{
    if (m_registered) return;
    // We are a source: displays connect to our RTSP server on 7236
    QDBusMessage call = QDBusMessage::createMethodCall(kIwd, QStringLiteral("/net/connman/iwd"), kServices, QStringLiteral("RegisterDisplayService"));
    call << QVariantMap{{QStringLiteral("Source"), true}, {QStringLiteral("Sink"), false},
                        {QStringLiteral("Port"), QVariant::fromValue(quint16(kRtspPort))}, {QStringLiteral("HasUIBC"), false},
                        {QStringLiteral("HasContentProtection"), false}};
    const QDBusMessage reply = bus().call(call, QDBus::Block, 3000);
    m_registered = reply.type() == QDBusMessage::ReplyMessage || reply.errorName().endsWith(QLatin1String("AlreadyExists"));
    if (!m_registered) qWarning("cast: iwd didn't take Zirah as a Miracast source: %s", qPrintable(reply.errorMessage()));
}

void P2P::setDiscovering(bool on)
{
    if (on == m_discovering || m_device.isEmpty()) return;
    m_discovering = on;
    if (on) {
        registerSource();
        setEnabled(true);
        bus().asyncCall(QDBusMessage::createMethodCall(kIwd, m_device, kDevice, QStringLiteral("RequestDiscovery")));
    } else {
        bus().asyncCall(QDBusMessage::createMethodCall(kIwd, m_device, kDevice, QStringLiteral("ReleaseDiscovery")));
        bool connected = false;
        for (const Peer &p : std::as_const(m_peers)) connected = connected || p.connected;
        // Off again as it was, unless a display is linked
        if (!m_wasEnabled && !connected) setEnabled(false);
    }
}

void P2P::connectPeer(const QString &path, const QString &pin, std::function<void(QString)> done)
{
    registerSource();
    QDBusMessage call = pin.isEmpty() ? QDBusMessage::createMethodCall(kIwd, path, kWsc, QStringLiteral("PushButton"))
                                      : QDBusMessage::createMethodCall(kIwd, path, kWsc, QStringLiteral("StartPin"));
    if (!pin.isEmpty()) call << pin;
    // iwd answers once linked (or failed): up to two minutes for a walk timer
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(call, 130000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, done] {
        w->deleteLater();
        const QDBusPendingReply<> r = *w;
        done(r.isError() ? r.error().name().section(QLatin1Char('.'), -1) + QStringLiteral(": ") + r.error().message() : QString());
    });
}

void P2P::cancel(const QString &path)
{
    bus().asyncCall(QDBusMessage::createMethodCall(kIwd, path, kWsc, QStringLiteral("Cancel")));
}

void P2P::disconnectPeer(const QString &path)
{
    bus().asyncCall(QDBusMessage::createMethodCall(kIwd, path, kPeer, QStringLiteral("Disconnect")));
}
