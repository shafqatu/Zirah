#include "btcontrol.h"

#include "../earbuds/core/models.h"
#include "radioswitch.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFile>
#include <QProcess>

namespace {
const QString kBluez = QStringLiteral("org.bluez");

// BlueZ's GetManagedObjects, as QtDBus reads it
using Interfaces = QMap<QString, QVariantMap>;
using Managed = QMap<QDBusObjectPath, Interfaces>;

// What BlueZ says, in the form busctl's JSON has it ({"data": …} for each
// property), so one reader serves BlueZ and the pictures' sample files.
// BlueZ isn't asked through busctl --json any more: a phone or earbuds nearby
// carry ManufacturerData, a dictionary keyed by numbers (a{qv}), and busctl
// can't write that as JSON ("Failed to create new json object: Invalid
// argument"), so the whole answer was lost and Bluetooth looked gone the
// moment the page's search heard a phone (Acer, 25 Dec 2026). What the pages
// don't read (ManufacturerData, ServiceData, …) is left out.
QJsonValue jsonOf(const QVariant &v)
{
    switch (v.metaType().id()) {
    case QMetaType::Bool: return v.toBool();
    case QMetaType::QString: return v.toString();
    case QMetaType::QStringList: return QJsonArray::fromStringList(v.toStringList());
    case QMetaType::Char: case QMetaType::SChar: case QMetaType::UChar: case QMetaType::Short: case QMetaType::UShort:
    case QMetaType::Int: case QMetaType::UInt: case QMetaType::Long: case QMetaType::ULong: case QMetaType::LongLong: case QMetaType::ULongLong:
        return double(v.toLongLong());
    case QMetaType::Double: return v.toDouble();
    default:
        if (v.metaType() == QMetaType::fromType<QDBusObjectPath>()) return v.value<QDBusObjectPath>().path();
        return QJsonValue();
    }
}

QJsonObject jsonOf(const Managed &all)
{
    QJsonObject objects;
    for (auto o = all.cbegin(); o != all.cend(); ++o) {
        QJsonObject ifaces;
        for (auto i = o.value().cbegin(); i != o.value().cend(); ++i) {
            QJsonObject props;
            for (auto p = i.value().cbegin(); p != i.value().cend(); ++p) props.insert(p.key(), QJsonObject{{QStringLiteral("data"), jsonOf(p.value())}});
            ifaces.insert(i.key(), props);
        }
        objects.insert(o.key().path(), ifaces);
    }
    return objects;
}

QJsonValue prop(const QJsonObject &iface, const char *name) { return iface.value(QLatin1String(name)).toObject().value(QLatin1String("data")); }

// BlueZ's Icon names, as the kinds the pages draw
QString kindOf(const QString &icon, uint cls)
{
    if (icon.startsWith(QLatin1String("audio-head")) || icon == QLatin1String("audio-earbuds")) return QStringLiteral("headphones");
    if (icon == QLatin1String("audio-card") || icon.startsWith(QLatin1String("audio"))) return QStringLiteral("speaker");
    if (icon == QLatin1String("input-keyboard")) return QStringLiteral("keyboard");
    if (icon == QLatin1String("input-mouse") || icon == QLatin1String("input-tablet")) return QStringLiteral("mouse");
    if (icon == QLatin1String("input-gaming")) return QStringLiteral("gamepad");
    if (icon == QLatin1String("phone")) return QStringLiteral("phone");
    if (icon == QLatin1String("computer")) return QStringLiteral("computer");
    // Class of device's major class when there's no icon
    switch ((cls >> 8) & 0x1f) {
    case 1: return QStringLiteral("computer");
    case 2: return QStringLiteral("phone");
    case 4: return QStringLiteral("speaker");
    // (a peripheral's minor class: joystick 1, gamepad 2; a keyboard bit, a pointer bit)
    case 5: return (cls & 0x40) ? QStringLiteral("keyboard")
                 : (((cls >> 2) & 0x0f) == 1 || ((cls >> 2) & 0x0f) == 2) ? QStringLiteral("gamepad") : QStringLiteral("mouse");
    default: return QStringLiteral("device");
    }
}

// Earbuds and headphones (src/earbuds): whose they are, apple, samsung or other, and which drawing is theirs
struct Buds { QString brand, shape; };
Buds budsOf(const QJsonObject &dev, const QString &name)
{
    std::vector<std::string> services;
    for (const QJsonValue &v : prop(dev, "UUIDs").toArray()) services.push_back(v.toString().toLower().toStdString());
    const std::string n = name.toStdString();
    auto m = earbuds::recognise(prop(dev, "Modalias").toString().toStdString(), services, n);
    if (!m) m = earbuds::anyOther(prop(dev, "Icon").toString().toStdString(), services, n);
    if (!m) return {};
    QString brand = m->brand == earbuds::Brand::Apple ? QStringLiteral("apple") : m->brand == earbuds::Brand::Samsung ? QStringLiteral("samsung") : QStringLiteral("other");
    QString shape = QString::fromStdString(m->shape);
    // Not paired yet, they've only said their name
    if (m->brand == earbuds::Brand::Other && !prop(dev, "Paired").toBool() && name.contains(QLatin1String("AirPods"))) {
        brand = QStringLiteral("apple");
        shape = name.contains(QLatin1String("Max")) ? QStringLiteral("headset") : QStringLiteral("stem");
    }
    return {brand, shape};
}
}   // namespace

BtControl::BtControl(QObject *parent) : QObject(parent)
{
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Managed>();
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(250);
    connect(&m_debounce, &QTimer::timeout, this, &BtControl::refresh);
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(kBluez, QString(), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this, SLOT(somethingChanged()));
    bus.connect(kBluez, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesAdded"), this, SLOT(somethingChanged()));
    bus.connect(kBluez, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesRemoved"), this, SLOT(somethingChanged()));
    refresh();
}

void BtControl::somethingChanged() { m_debounce.start(); }

void BtControl::refresh()
{
    // Pictures without Bluetooth: what BlueZ would say, as busctl prints it
    if (const QString sample = qEnvironmentVariable("ZIRAH_BLUETOOTH_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) readObjects(QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("data")).toArray().first().toObject());
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(kBluez, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects"));
    // With no adapter bluetoothd doesn't run and can't be started: without this
    // the answer "there's none" would wait for the bus to give up (25 seconds).
    // Once it starts, its InterfacesAdded asks again.
    m.setAutoStartService(false);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        readObjects(r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty() ? jsonOf(qdbus_cast<Managed>(r.arguments().first())) : QJsonObject());
    });
}

void BtControl::readObjects(const QJsonObject &objects)
{
    m_adapter.clear();
    m_names.clear();
    m_kinds.clear();
    QVariantList devices, nearby;
    QHash<QString, int> battery;
    for (auto it = objects.begin(); it != objects.end(); ++it) {
        const QJsonObject b = it.value().toObject().value(QLatin1String("org.bluez.Battery1")).toObject();
        if (!b.isEmpty()) battery.insert(it.key(), prop(b, "Percentage").toInt());
    }
    for (auto it = objects.begin(); it != objects.end(); ++it) {
        const QJsonObject ifaces = it.value().toObject();
        const QJsonObject ad = ifaces.value(QLatin1String("org.bluez.Adapter1")).toObject();
        if (!ad.isEmpty() && m_adapter.isEmpty()) {
            m_adapter = it.key();
            m_powered = prop(ad, "Powered").toBool();
            m_discoverable = prop(ad, "Discoverable").toBool();
            m_discovering = prop(ad, "Discovering").toBool();
            m_name = prop(ad, "Alias").toString();
        }
        const QJsonObject dev = ifaces.value(QLatin1String("org.bluez.Device1")).toObject();
        if (dev.isEmpty()) continue;
        const QString addr = prop(dev, "Address").toString();
        const QString name = prop(dev, "Name").toString();
        const bool named = !name.isEmpty();
        const QString shown = named ? prop(dev, "Alias").toString() : addr;
        const QString kind = kindOf(prop(dev, "Icon").toString(), prop(dev, "Class").toInt());
        const Buds buds = budsOf(dev, shown);
        m_names.insert(it.key(), shown);
        m_kinds.insert(it.key(), kind);
        if (prop(dev, "Paired").toBool() || prop(dev, "Bonded").toBool()) {
            devices << QVariantMap{{"path", it.key()}, {"name", shown}, {"kind", kind}, {"connected", prop(dev, "Connected").toBool()},
                                   {"battery", battery.value(it.key(), -1)}, {"address", addr}, {"earbuds", buds.brand}, {"shape", buds.shape}};
        } else {
            nearby << QVariantMap{{"path", it.key()}, {"name", shown}, {"kind", kind}, {"named", named},
                                  {"rssi", prop(dev, "RSSI").toInt()}, {"address", addr}, {"earbuds", buds.brand}, {"shape", buds.shape}};
        }
    }
    if (m_adapter.isEmpty()) { m_powered = m_discoverable = m_discovering = false; }
    // Connected first, then by name; nearby: named first, strongest first
    std::stable_sort(devices.begin(), devices.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        if (x.value("connected").toBool() != y.value("connected").toBool()) return x.value("connected").toBool();
        return x.value("name").toString().localeAwareCompare(y.value("name").toString()) < 0;
    });
    std::stable_sort(nearby.begin(), nearby.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        if (x.value("named").toBool() != y.value("named").toBool()) return x.value("named").toBool();
        return x.value("rssi").toInt() > y.value("rssi").toInt();
    });
    m_devices = devices;
    m_nearby = nearby;
    emit changed();
}

QString BtControl::deviceName(const QString &path) const { return m_names.value(path).toString(); }
QString BtControl::deviceKind(const QString &path) const { return m_kinds.value(path, QStringLiteral("device")).toString(); }

void BtControl::setProperty(const QString &path, const QString &iface, const QString &name, const QVariant &value)
{
    if (path.isEmpty()) return;
    QDBusMessage m = QDBusMessage::createMethodCall(kBluez, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Set"));
    m << iface << name << QVariant::fromValue(QDBusVariant(value));
    QDBusConnection::systemBus().asyncCall(m);
}

void BtControl::setPowered(bool on)
{
    // The aeroplane key (Fn+F3 on an Acer) turns Bluetooth off through the
    // kernel (rfkill), and BlueZ won't turn it on then ("Blocked through
    // rfkill"): that block is lifted first, as for Wi-Fi (src/common/radioswitch.h).
    // A hard block (the computer's own switch) only that switch lifts
    if (on && radioswitch::read(radioswitch::Kind::Bluetooth).anySoft) {
        if (!radioswitch::unblock(radioswitch::Kind::Bluetooth)) {
            auto *p = new QProcess(this);
            connect(p, &QProcess::finished, p, &QObject::deleteLater);
            p->start(QStringLiteral("pkexec"), {QStringLiteral("/usr/libexec/zirah/zirah-wifi-helper"), QStringLiteral("unblock"), QStringLiteral("bluetooth")});
        }
        // BlueZ sees the adapter come back a moment later
        QTimer::singleShot(1500, this, [this] { setProperty(m_adapter, QStringLiteral("org.bluez.Adapter1"), QStringLiteral("Powered"), true); });
        return;
    }
    setProperty(m_adapter, QStringLiteral("org.bluez.Adapter1"), QStringLiteral("Powered"), on);
}

void BtControl::setDiscoverable(bool on)
{
    if (on) setProperty(m_adapter, QStringLiteral("org.bluez.Adapter1"), QStringLiteral("DiscoverableTimeout"), uint(300));
    setProperty(m_adapter, QStringLiteral("org.bluez.Adapter1"), QStringLiteral("Discoverable"), on);
}

void BtControl::startDiscovery()
{
    if (m_adapter.isEmpty() || !m_powered || m_discovering) return;
    QDBusConnection::systemBus().asyncCall(QDBusMessage::createMethodCall(kBluez, m_adapter, QStringLiteral("org.bluez.Adapter1"), QStringLiteral("StartDiscovery")));
}

void BtControl::stopDiscovery()
{
    if (m_adapter.isEmpty() || !m_discovering) return;
    QDBusConnection::systemBus().asyncCall(QDBusMessage::createMethodCall(kBluez, m_adapter, QStringLiteral("org.bluez.Adapter1"), QStringLiteral("StopDiscovery")));
}

void BtControl::call(const QString &path, const QString &iface, const QString &method, const QString &busyPath, std::function<void()> after)
{
    m_busy = busyPath;
    m_error.clear();
    emit changed();
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(QDBusMessage::createMethodCall(kBluez, path, iface, method), 2 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, busyPath, method, after] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (m_busy == busyPath) m_busy.clear();
        if (r.type() == QDBusMessage::ErrorMessage) {
            const QString n = r.errorName(), who = deviceName(busyPath);
            if (n.endsWith(QLatin1String("AuthenticationCanceled")) || n.endsWith(QLatin1String("AuthenticationRejected"))) m_error = tr("Pairing with %1 was cancelled.").arg(who);
            else if (n.endsWith(QLatin1String("AuthenticationFailed"))) m_error = tr("Pairing with %1 failed: the codes didn’t match.").arg(who);
            else if (n.endsWith(QLatin1String("AuthenticationTimeout")) || n.endsWith(QLatin1String("ConnectionAttemptFailed")) || n.endsWith(QLatin1String("Failed")))
                m_error = method == QLatin1String("Pair") ? tr("%1 didn’t answer. Make sure it’s on and ready to pair, then try again.").arg(who)
                                                          : tr("%1 didn’t answer. Make sure it’s on and nearby.").arg(who);
            else if (n.endsWith(QLatin1String("AlreadyExists"))) m_error.clear();
            else m_error = r.errorMessage();
        } else if (after) {
            after();
        }
        emit changed();
        refresh();
    });
}

void BtControl::pair(const QString &path)
{
    stopDiscovery();
    call(path, QStringLiteral("org.bluez.Device1"), QStringLiteral("Pair"), path, [this, path] {
        // Paired: trusted, so it comes back by itself, and connected now
        setProperty(path, QStringLiteral("org.bluez.Device1"), QStringLiteral("Trusted"), true);
        connectDevice(path);
    });
}

void BtControl::connectDevice(const QString &path) { call(path, QStringLiteral("org.bluez.Device1"), QStringLiteral("Connect"), path); }

void BtControl::disconnectDevice(const QString &path) { call(path, QStringLiteral("org.bluez.Device1"), QStringLiteral("Disconnect"), path); }

void BtControl::forget(const QString &path)
{
    if (m_adapter.isEmpty()) return;
    QDBusMessage m = QDBusMessage::createMethodCall(kBluez, m_adapter, QStringLiteral("org.bluez.Adapter1"), QStringLiteral("RemoveDevice"));
    m << QVariant::fromValue(QDBusObjectPath(path));
    QDBusConnection::systemBus().asyncCall(m);
}

void BtControl::clearError()
{
    m_error.clear();
    emit changed();
}
