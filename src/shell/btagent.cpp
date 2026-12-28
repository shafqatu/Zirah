#include "btagent.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusServiceWatcher>
#include <QQmlEngine>

namespace {
BtAgent *s_instance = nullptr;
const QString kBluez = QStringLiteral("org.bluez");
const QString kPath = QStringLiteral("/org/zirah/Shell/BtAgent");
const QString kRejected = QStringLiteral("org.bluez.Error.Rejected");
const QString kCanceled = QStringLiteral("org.bluez.Error.Canceled");

QString kindOf(const QString &icon, uint cls)
{
    // A controller (BlueZ's icon, or a peripheral whose minor class is joystick 1 or gamepad 2)
    if (icon == QLatin1String("input-gaming") || (((cls >> 8) & 0x1f) == 5 && !(cls & 0x40) && (((cls >> 2) & 0x0f) == 1 || ((cls >> 2) & 0x0f) == 2)))
        return QStringLiteral("gamepad");
    if (icon == QLatin1String("input-keyboard") || ((cls >> 8) & 0x1f) == 5) return (cls & 0x40) || icon == QLatin1String("input-keyboard") ? QStringLiteral("keyboard") : QStringLiteral("mouse");
    if (icon.startsWith(QLatin1String("audio"))) return QStringLiteral("headphones");
    if (icon == QLatin1String("phone")) return QStringLiteral("phone");
    if (icon == QLatin1String("computer")) return QStringLiteral("computer");
    return QStringLiteral("device");
}
}   // namespace

BtAgent::BtAgent(QObject *parent) : QObject(parent)
{
    s_instance = this;
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.registerObject(kPath, this, QDBusConnection::ExportAllSlots);
    auto *watcher = new QDBusServiceWatcher(kBluez, bus, QDBusServiceWatcher::WatchForRegistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &BtAgent::bluezAppeared);
    if (bus.interface()->isServiceRegistered(kBluez).value()) bluezAppeared();
}

BtAgent *BtAgent::instance() { return s_instance; }

BtAgent *BtAgent::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new BtAgent(nullptr);
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

void BtAgent::bluezAppeared()
{
    // KeyboardDisplay: this computer can show a code and take one typed
    QDBusMessage reg = QDBusMessage::createMethodCall(kBluez, QStringLiteral("/org/bluez"), QStringLiteral("org.bluez.AgentManager1"), QStringLiteral("RegisterAgent"));
    reg << QVariant::fromValue(QDBusObjectPath(kPath)) << QStringLiteral("KeyboardDisplay");
    QDBusConnection::systemBus().call(reg, QDBus::Block, 3000);
    QDBusMessage def = QDBusMessage::createMethodCall(kBluez, QStringLiteral("/org/bluez"), QStringLiteral("org.bluez.AgentManager1"), QStringLiteral("RequestDefaultAgent"));
    def << QVariant::fromValue(QDBusObjectPath(kPath));
    QDBusConnection::systemBus().asyncCall(def);
}

void BtAgent::show(const QDBusObjectPath &device, const QString &kind, const QString &code, bool needsReply)
{
    if (needsReply && m_waiting) {
        sendErrorReply(kRejected, QStringLiteral("Another pairing is open"));
        return;
    }
    QDBusInterface dev(kBluez, device.path(), QStringLiteral("org.bluez.Device1"), QDBusConnection::systemBus());
    QString name = dev.property("Alias").toString();
    if (name.isEmpty()) name = dev.property("Address").toString();
    const QString what = kindOf(dev.property("Icon").toString(), dev.property("Class").toUInt());
    if (needsReply) {
        setDelayedReply(true);
        m_pending = message();
        m_waiting = true;
    }
    // While a code shows, watch the device: once it's paired the card goes
    if (m_watched != device.path()) {
        if (!m_watched.isEmpty())
            QDBusConnection::systemBus().disconnect(kBluez, m_watched, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"),
                                                    this, SLOT(devicePropertiesChanged(QString,QVariantMap,QStringList)));
        m_watched = device.path();
        QDBusConnection::systemBus().connect(kBluez, m_watched, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"),
                                             this, SLOT(devicePropertiesChanged(QString,QVariantMap,QStringList)));
    }
    m_request = {{"kind", kind}, {"device", name}, {"what", what}, {"code", code}, {"entered", 0}, {"path", device.path()}};
    emit requestChanged();
}

void BtAgent::devicePropertiesChanged(const QString &iface, const QVariantMap &changed, const QStringList &)
{
    if (iface == QLatin1String("org.bluez.Device1") && changed.value(QStringLiteral("Paired")).toBool() && !m_waiting) close();
}

void BtAgent::close()
{
    m_request.clear();
    emit requestChanged();
}

QString BtAgent::RequestPinCode(const QDBusObjectPath &device) { show(device, QStringLiteral("pin"), {}, true); return {}; }

void BtAgent::DisplayPinCode(const QDBusObjectPath &device, const QString &pincode) { show(device, QStringLiteral("display"), pincode, false); }

uint BtAgent::RequestPasskey(const QDBusObjectPath &device) { show(device, QStringLiteral("passkey"), {}, true); return 0; }

void BtAgent::DisplayPasskey(const QDBusObjectPath &device, uint passkey, ushort entered)
{
    const QString code = QStringLiteral("%1").arg(passkey, 6, 10, QLatin1Char('0'));
    if (m_request.value(QStringLiteral("path")).toString() == device.path() && m_request.value(QStringLiteral("kind")).toString() == QLatin1String("display")) {
        m_request.insert(QStringLiteral("entered"), int(entered));
        emit requestChanged();
        return;
    }
    show(device, QStringLiteral("display"), code, false);
}

void BtAgent::RequestConfirmation(const QDBusObjectPath &device, uint passkey)
{
    show(device, QStringLiteral("confirm"), QStringLiteral("%1").arg(passkey, 6, 10, QLatin1Char('0')), true);
}

void BtAgent::RequestAuthorization(const QDBusObjectPath &device) { show(device, QStringLiteral("authorize"), {}, true); }

void BtAgent::AuthorizeService(const QDBusObjectPath &device, const QString &)
{
    // Paired devices may use this computer's services; others may not
    QDBusInterface dev(kBluez, device.path(), QStringLiteral("org.bluez.Device1"), QDBusConnection::systemBus());
    if (!dev.property("Paired").toBool()) sendErrorReply(kRejected, QStringLiteral("Not paired"));
}

void BtAgent::accept(const QString &typed)
{
    if (!m_waiting) { close(); return; }
    const QString kind = m_request.value(QStringLiteral("kind")).toString();
    QDBusMessage reply = m_pending.createReply();
    if (kind == QLatin1String("pin")) reply << typed.trimmed();
    else if (kind == QLatin1String("passkey")) reply << uint(typed.trimmed().toUInt());
    QDBusConnection::systemBus().send(reply);
    m_waiting = false;
    m_pending = {};
    close();
}

void BtAgent::reject()
{
    if (m_waiting) QDBusConnection::systemBus().send(m_pending.createErrorReply(kRejected, QStringLiteral("Refused by the person")));
    else if (!m_request.isEmpty()) {
        // A code shown on this side: stop the pairing
        QDBusMessage m = QDBusMessage::createMethodCall(kBluez, m_request.value(QStringLiteral("path")).toString(), QStringLiteral("org.bluez.Device1"), QStringLiteral("CancelPairing"));
        QDBusConnection::systemBus().asyncCall(m);
    }
    m_waiting = false;
    m_pending = {};
    close();
}

void BtAgent::Cancel()
{
    m_waiting = false;
    m_pending = {};
    close();
}

void BtAgent::Release() { Cancel(); }
