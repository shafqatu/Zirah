#include "bluez.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDBusVariant>

#include <unistd.h>

using Interfaces = QMap<QString, QVariantMap>;
using Managed = QMap<QDBusObjectPath, Interfaces>;
Q_DECLARE_METATYPE(Interfaces)
Q_DECLARE_METATYPE(Managed)

// A pattern in an advert, as BlueZ's monitor takes it: where, which part, what bytes
struct Pattern { uchar at = 0, type = 0; QByteArray bytes; };
Q_DECLARE_METATYPE(Pattern)
Q_DECLARE_METATYPE(QList<Pattern>)
QDBusArgument &operator<<(QDBusArgument &a, const Pattern &p)
{
    a.beginStructure();
    a << p.at << p.type << p.bytes;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, Pattern &p)
{
    a.beginStructure();
    a >> p.at >> p.type >> p.bytes;
    a.endStructure();
    return a;
}

namespace earbuds
{
namespace
{
const QString kBluez = QStringLiteral("org.bluez");
const QString kAdapter = QStringLiteral("org.bluez.Adapter1");
const QString kDevice = QStringLiteral("org.bluez.Device1");
const QString kBattery = QStringLiteral("org.bluez.Battery1");
const QString kManager = QStringLiteral("org.bluez.AdvertisementMonitorManager1");
const QString kProps = QStringLiteral("org.freedesktop.DBus.Properties");
const QString kMonitorRoot = QStringLiteral("/org/zirah/earbuds/monitors");
const QString kMonitor = QStringLiteral("/org/zirah/earbuds/monitors/airpods");
const QString kPresses = QStringLiteral("/org/zirah/earbuds/player");
const QString kMusicSink = QStringLiteral("0000110b-0000-1000-8000-00805f9b34fb");

QDBusConnection sys() { return QDBusConnection::systemBus(); }

QVariant plain(const QVariant &v) { return v.userType() == qMetaTypeId<QDBusVariant>() ? plain(v.value<QDBusVariant>().variant()) : v; }

QStringList strings(const QVariant &in)
{
    const QVariant v = plain(in);
    return v.userType() == qMetaTypeId<QDBusArgument>() ? qdbus_cast<QStringList>(v) : v.toStringList();
}

// Only a caller that is BlueZ: anyone may call an object on the system bus
bool fromBluez(const QDBusContext &c)
{
    if (!c.calledFromDBus()) return false;
    const QDBusReply<QString> owner = c.connection().interface()->serviceOwner(kBluez);
    return owner.isValid() && owner.value() == c.message().service();
}
}

// ---- What BlueZ calls -----------------------------------------------------------

class MonitorRoot : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.DBus.ObjectManager")
  public:
    using QObject::QObject;
    QVariantMap properties;
  public slots:
    Q_SCRIPTABLE Managed GetManagedObjects() const
    {
        return {{QDBusObjectPath(kMonitor), {{QStringLiteral("org.bluez.AdvertisementMonitor1"), properties}}}};
    }
  signals:
    Q_SCRIPTABLE void InterfacesAdded(const QDBusObjectPath &path, const Interfaces &ifaces);
};

class Monitor : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.AdvertisementMonitor1")
    Q_PROPERTY(QString Type READ type)
    Q_PROPERTY(QList<Pattern> Patterns READ patterns)
  public:
    explicit Monitor(Bluez *b) : QObject(b), m_bluez(b) {}
    QString type() const { return QStringLiteral("or_patterns"); }
    // Manufacturer data (0xff) from Apple (0x004c), type 7 with its 25 bytes: AirPods near their case
    QList<Pattern> patterns() const { return {Pattern{0, 0xff, QByteArray::fromHex("4c000719")}}; }
  public slots:
    Q_SCRIPTABLE void Release() { if (fromBluez(*this)) { m_bluez->m_registered = false; m_bluez->m_listening = Bluez::Listening::Cannot; emit m_bluez->changed(); } }
    Q_SCRIPTABLE void Activate() {}
    Q_SCRIPTABLE void DeviceFound(const QDBusObjectPath &p) { if (fromBluez(*this)) m_bluez->found(p.path()); }
    Q_SCRIPTABLE void DeviceLost(const QDBusObjectPath &) {}

  private:
    Bluez *m_bluez;
};

class Serial : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Profile1")
  public:
    explicit Serial(Bluez *b) : QObject(b), m_bluez(b) {}
  public slots:
    Q_SCRIPTABLE void Release() {}
    Q_SCRIPTABLE void NewConnection(const QDBusObjectPath &device, const QDBusUnixFileDescriptor &fd, const QVariantMap &)
    {
        if (!fromBluez(*this) || !fd.isValid()) return;
        const int own = ::dup(fd.fileDescriptor());
        if (own >= 0) emit m_bluez->serial(device.path(), own);
    }
    Q_SCRIPTABLE void RequestDisconnection(const QDBusObjectPath &) {}

  private:
    Bluez *m_bluez;
};

class Presses : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
  public:
    explicit Presses(Bluez *b) : QObject(b), m_bluez(b) {}
    bool playing = false, registered = false;
  public slots:
    Q_SCRIPTABLE void Play() { press(QStringLiteral("Play")); }
    Q_SCRIPTABLE void Pause() { press(QStringLiteral("Pause")); }
    Q_SCRIPTABLE void PlayPause() { press(QStringLiteral("PlayPause")); }
    Q_SCRIPTABLE void Stop() { press(QStringLiteral("Stop")); }
    Q_SCRIPTABLE void Next() { press(QStringLiteral("Next")); }
    Q_SCRIPTABLE void Previous() { press(QStringLiteral("Previous")); }

  private:
    void press(const QString &w) { if (fromBluez(*this)) emit m_bluez->pressed(w); }
    Bluez *m_bluez;
};

// ---- The devices ----------------------------------------------------------------

Bluez::Bluez(QObject *parent) : QObject(parent)
{
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Managed>();
    qDBusRegisterMetaType<Pattern>();
    qDBusRegisterMetaType<QList<Pattern>>();
    m_root = new MonitorRoot(this);
    m_monitor = new Monitor(this);
    m_presses = new Presses(this);
    m_root->properties = {{QStringLiteral("Type"), m_monitor->type()}, {QStringLiteral("Patterns"), QVariant::fromValue(m_monitor->patterns())}};
    sys().registerObject(kMonitorRoot, m_root, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals);
    sys().registerObject(kMonitor, m_monitor, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportAllProperties);
    sys().registerObject(kPresses, m_presses, QDBusConnection::ExportScriptableSlots);
    m_tell.setSingleShot(true);
    m_tell.setInterval(50);
    connect(&m_tell, &QTimer::timeout, this, &Bluez::changed);
    auto *service = new QDBusServiceWatcher(kBluez, sys(), QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(service, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &was, const QString &now) {
        if (!was.isEmpty()) lost();
        if (!now.isEmpty()) load();
        else told();
    });
    sys().connect(kBluez, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesAdded"), this, SLOT(added(QDBusMessage)));
    sys().connect(kBluez, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesRemoved"), this, SLOT(removed(QDBusMessage)));
    sys().connect(kBluez, QString(), kProps, QStringLiteral("PropertiesChanged"), this, SLOT(props(QString, QVariantMap, QStringList, QDBusMessage)));
    load();
}

void Bluez::load()
{
    QDBusMessage m = QDBusMessage::createMethodCall(kBluez, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects"));
    m.setAutoStartService(false);       // with no adapter bluetoothd doesn't run and can't be started
    auto *w = new QDBusPendingCallWatcher(sys().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
            const Managed all = qdbus_cast<Managed>(r.arguments().first());
            for (auto it = all.cbegin(); it != all.cend(); ++it) take(it.key().path(), it.value());
        }
        registerPresses();
        told();
    });
}

void Bluez::lost()
{
    m_adapter.clear();
    m_adapters.clear();
    m_monitors.clear();
    m_devices.clear();
    m_batteries.clear();
    qDeleteAll(m_serial);
    m_serial.clear();
    m_registered = false;
    m_presses->registered = false;
    m_listening = Listening::Off;
}

void Bluez::take(const QString &path, const Interfaces &ifaces)
{
    if (ifaces.contains(kAdapter)) {
        m_adapters.insert(path, ifaces.value(kAdapter));
        if (m_adapter.isEmpty()) m_adapter = path;
    }
    if (ifaces.contains(kManager)) m_monitors.insert(path, ifaces.value(kManager));
    if (ifaces.contains(kDevice)) m_devices.insert(path, ifaces.value(kDevice));
    if (ifaces.contains(kBattery)) m_batteries.insert(path, ifaces.value(kBattery).value(QStringLiteral("Percentage"), -1).toInt());
}

void Bluez::told()
{
    listen(m_wanted, m_thrifty);
    if (!m_tell.isActive()) m_tell.start();
}

void Bluez::added(const QDBusMessage &m)
{
    if (m.arguments().size() < 2) return;
    const QString path = m.arguments().at(0).value<QDBusObjectPath>().path();
    const bool newAdapter = m_adapter.isEmpty();
    take(path, qdbus_cast<Interfaces>(m.arguments().at(1)));
    if (newAdapter && !m_adapter.isEmpty()) registerPresses();
    if (m_devices.contains(path) && m_registered) sendAdvert(path);
    told();
}

void Bluez::removed(const QDBusMessage &m)
{
    if (m.arguments().size() < 2) return;
    const QString path = m.arguments().at(0).value<QDBusObjectPath>().path();
    const QStringList gone = strings(m.arguments().at(1));
    if (gone.contains(kDevice)) m_devices.remove(path);
    if (gone.contains(kBattery)) m_batteries.remove(path);
    if (gone.contains(kManager)) m_monitors.remove(path);
    if (gone.contains(kAdapter)) {
        m_adapters.remove(path);
        m_registered = false;
        m_presses->registered = false;
        if (m_adapter == path) m_adapter = m_adapters.isEmpty() ? QString() : m_adapters.firstKey();
    }
    told();
}

void Bluez::props(const QString &iface, const QVariantMap &changed, const QStringList &, const QDBusMessage &m)
{
    if (iface == kBattery) {
        if (changed.contains(QStringLiteral("Percentage"))) { m_batteries.insert(m.path(), plain(changed.value(QStringLiteral("Percentage"))).toInt()); told(); }
        return;
    }
    QMap<QString, QVariantMap> *in = iface == kDevice ? &m_devices : iface == kAdapter ? &m_adapters : nullptr;
    if (!in || !in->contains(m.path())) return;
    QVariantMap &d = (*in)[m.path()];
    bool more = false;
    for (auto it = changed.cbegin(); it != changed.cend(); ++it) {
        d.insert(it.key(), plain(it.value()));
        // (signal strength and adverts change all the time: nobody need look again)
        more = more || (it.key() != QLatin1String("RSSI") && it.key() != QLatin1String("ManufacturerData") && it.key() != QLatin1String("TxPower"));
    }
    if (iface == kDevice && changed.contains(QStringLiteral("ManufacturerData"))) sendAdvert(m.path());
    if (more) told();
}

Device Bluez::from(const QString &path, const QVariantMap &d) const
{
    Device o;
    o.path = path;
    o.address = d.value(QStringLiteral("Address")).toString();
    o.name = d.value(QStringLiteral("Alias")).toString();
    o.icon = d.value(QStringLiteral("Icon")).toString();
    o.battery = m_batteries.value(path, -1);
    o.modalias = d.value(QStringLiteral("Modalias")).toString();
    o.uuids = strings(d.value(QStringLiteral("UUIDs")));
    o.paired = d.value(QStringLiteral("Paired")).toBool();
    o.connected = d.value(QStringLiteral("Connected")).toBool();
    o.trusted = d.value(QStringLiteral("Trusted")).toBool();
    o.resolved = d.value(QStringLiteral("ServicesResolved")).toBool();
    return o;
}

QList<Device> Bluez::devices() const
{
    QList<Device> l;
    for (auto it = m_devices.cbegin(); it != m_devices.cend(); ++it) l << from(it.key(), it.value());
    return l;
}

Device Bluez::device(const QString &path) const { return m_devices.contains(path) ? from(path, m_devices.value(path)) : Device(); }
bool Bluez::powered() const { return m_adapters.value(m_adapter).value(QStringLiteral("Powered")).toBool(); }
QString Bluez::address() const { return m_adapters.value(m_adapter).value(QStringLiteral("Address")).toString(); }

void Bluez::call(const QString &path, const QString &iface, const QString &method, const QVariantList &args, Done done, int timeout)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kBluez, path, iface, method);
    m.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(sys().asyncCall(m, timeout), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, done] {
        w->deleteLater();
        if (done) done(w->reply().type() == QDBusMessage::ErrorMessage ? w->reply().errorName() : QString());
    });
}

void Bluez::connectDevice(const QString &path, Done done) { call(path, kDevice, QStringLiteral("Connect"), {}, done); }
void Bluez::disconnectDevice(const QString &path, Done done) { call(path, kDevice, QStringLiteral("Disconnect"), {}, done); }
void Bluez::connectMusic(const QString &path, Done done) { call(path, kDevice, QStringLiteral("ConnectProfile"), {kMusicSink}, done); }
void Bluez::forget(const QString &path) { if (present()) call(m_adapter, kAdapter, QStringLiteral("RemoveDevice"), {QVariant::fromValue(QDBusObjectPath(path))}, {}); }
void Bluez::trust(const QString &path) { call(path, kProps, QStringLiteral("Set"), {kDevice, QStringLiteral("Trusted"), QVariant::fromValue(QDBusVariant(true))}, {}); }
void Bluez::rename(const QString &path, const QString &name)
{
    call(path, kProps, QStringLiteral("Set"), {kDevice, QStringLiteral("Alias"), QVariant::fromValue(QDBusVariant(name))}, {});
}

// ---- The case -------------------------------------------------------------------

void Bluez::listen(bool wanted, bool thrifty)
{
    m_wanted = wanted;
    m_thrifty = thrifty;
    const QVariantMap manager = m_monitors.value(m_adapter);
    const bool can = !manager.isEmpty() && strings(manager.value(QStringLiteral("SupportedMonitorTypes"))).contains(QStringLiteral("or_patterns"));
    const bool chip = can && strings(manager.value(QStringLiteral("SupportedFeatures"))).contains(QStringLiteral("controller-patterns"));
    const bool on = wanted && powered() && can && (chip || !thrifty);
    const Listening is = !wanted ? Listening::Off : on ? (chip ? Listening::Chip : Listening::Software) : powered() && (!can || !chip) ? Listening::Cannot : Listening::Off;
    if (on != m_registered) {
        m_registered = on;
        const QString adapter = m_adapter;
        call(adapter, kManager, on ? QStringLiteral("RegisterMonitor") : QStringLiteral("UnregisterMonitor"), {QVariant::fromValue(QDBusObjectPath(kMonitorRoot))},
             [this, on](const QString &error) {
                 if (!on || error.isEmpty() || error.endsWith(QLatin1String("AlreadyExists"))) return;
                 qWarning("zirah-earbuds: can't listen for the case: %s", qPrintable(error));
                 // (asked once: told again when the adapter changes)
                 m_listening = Listening::Cannot;
                 emit changed();
             });
        m_listening = is;
    } else if (m_listening != Listening::Cannot || !on) {
        m_listening = is;
    }
}

void Bluez::found(const QString &path)
{
    sendAdvert(path);
}

void Bluez::sendAdvert(const QString &path)
{
    if (!m_wanted) return;
    const QVariantMap d = m_devices.value(path);
    const QVariant v = plain(d.value(QStringLiteral("ManufacturerData")));
    QMap<quint16, QVariant> data;
    if (v.userType() == qMetaTypeId<QDBusArgument>()) {
        const QDBusArgument a = v.value<QDBusArgument>();
        a.beginMap();
        while (!a.atEnd()) {
            quint16 k = 0;
            QDBusVariant b;
            a.beginMapEntry();
            a >> k >> b;
            a.endMapEntry();
            data.insert(k, b.variant());
        }
        a.endMap();
    }
    if (data.contains(0x004c)) emit advert(d.value(QStringLiteral("Address")).toString(), plain(data.value(0x004c)).toByteArray());
}

// ---- Galaxy Buds' serial channel ------------------------------------------------

void Bluez::openSerial(const QString &path, const QString &uuid, Done done)
{
    const auto go = [this, path, uuid, done] { call(path, kDevice, QStringLiteral("ConnectProfile"), {uuid}, done); };
    if (m_serial.contains(uuid)) { go(); return; }
    auto *s = new Serial(this);
    const QString at = QStringLiteral("/org/zirah/earbuds/serial") + QString::number(m_serial.size());
    sys().registerObject(at, s, QDBusConnection::ExportScriptableSlots);
    m_serial.insert(uuid, s);
    const QVariantMap options{{QStringLiteral("Name"), QStringLiteral("Zirah earbuds")}, {QStringLiteral("Role"), QStringLiteral("client")},
                              {QStringLiteral("RequireAuthentication"), true}, {QStringLiteral("AutoConnect"), false}};
    call(QStringLiteral("/org/bluez"), QStringLiteral("org.bluez.ProfileManager1"), QStringLiteral("RegisterProfile"), {QVariant::fromValue(QDBusObjectPath(at)), uuid, options},
         [this, go, done, uuid](const QString &error) {
             if (error.isEmpty() || error.endsWith(QLatin1String("AlreadyExists"))) { go(); return; }
             if (Serial *s = m_serial.take(uuid)) s->deleteLater();
             if (done) done(error);
         });
}

// ---- Presses --------------------------------------------------------------------

void Bluez::registerPresses()
{
    if (m_presses->registered || m_adapter.isEmpty()) return;
    m_presses->registered = true;
    const QVariantMap p{{QStringLiteral("PlaybackStatus"), m_presses->playing ? QStringLiteral("Playing") : QStringLiteral("Paused")}, {QStringLiteral("CanControl"), true},
                        {QStringLiteral("CanPlay"), true}, {QStringLiteral("CanPause"), true}, {QStringLiteral("CanGoNext"), true},
                        {QStringLiteral("CanGoPrevious"), true}, {QStringLiteral("Identity"), QStringLiteral("Zirah")}};
    call(m_adapter, QStringLiteral("org.bluez.Media1"), QStringLiteral("RegisterPlayer"), {QVariant::fromValue(QDBusObjectPath(kPresses)), p}, [this](const QString &error) {
        if (!error.isEmpty()) { m_presses->registered = false; qWarning("zirah-earbuds: presses on the earbuds aren't handled: %s", qPrintable(error)); }
    });
}

void Bluez::playing(bool on)
{
    if (m_presses->playing == on) return;
    m_presses->playing = on;
    if (!m_presses->registered) return;
    QDBusMessage s = QDBusMessage::createSignal(kPresses, kProps, QStringLiteral("PropertiesChanged"));
    s << QStringLiteral("org.mpris.MediaPlayer2.Player") << QVariantMap{{QStringLiteral("PlaybackStatus"), on ? QStringLiteral("Playing") : QStringLiteral("Paused")}} << QStringList();
    sys().send(s);
}
}

#include "bluez.moc"
