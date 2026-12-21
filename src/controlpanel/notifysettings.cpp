#include "notifysettings.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace {
const QString kService = QStringLiteral("org.zirah.Shell");
QString stateDir()
{
    return qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + QStringLiteral("/.local/state")) + QStringLiteral("/zirah");
}
}

NotifySettings::NotifySettings(QObject *parent) : QObject(parent)
{
    // The shell writes these as things change: look again then (a little
    // later, so a burst of notifications is one look)
    m_soon.setSingleShot(true);
    m_soon.setInterval(400);
    connect(&m_soon, &QTimer::timeout, this, &NotifySettings::refresh);
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah");
    QDir().mkpath(stateDir());
    m_watcher.addPaths({config, stateDir()});
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_soon, qOverload<>(&QTimer::start));
    refresh();
}

QString NotifySettings::call(const QString &method, const QVariantList &args)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered(kService)) return tr("The desktop isn’t running, so its notifications can’t be changed from here.");
    QDBusMessage m = QDBusMessage::createMethodCall(kService, QStringLiteral("/org/zirah/Shell"), kService, method);
    m.setArguments(args);
    const QDBusMessage r = bus.call(m, QDBus::Block, 3000);
    if (r.type() != QDBusMessage::ReplyMessage) return tr("The desktop didn’t answer.");
    return r.arguments().isEmpty() ? QString() : r.arguments().first().toString();
}

void NotifySettings::refresh()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    m_available = bus.isConnected() && bus.interface()->isServiceRegistered(kService);
    if (m_available) {
        QDBusMessage m = QDBusMessage::createMethodCall(kService, QStringLiteral("/org/zirah/Shell"), kService, QStringLiteral("NotificationSettings"));
        const QDBusMessage r = bus.call(m, QDBus::Block, 3000);
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
            const QJsonObject o = QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).object();
            m_dnd = o.value(QLatin1String("doNotDisturb")).toBool();
            m_quietReason = o.value(QLatin1String("quietReason")).toString();
            m_settings = o.value(QLatin1String("settings")).toObject().toVariantMap();
            m_apps = o.value(QLatin1String("apps")).toArray().toVariantList();
        } else {
            m_available = false;
        }
    }
    emit changed();
}

void NotifySettings::set(const QString &key, const QVariant &value)
{
    const QString text = value.typeId() == QMetaType::Bool ? (value.toBool() ? QStringLiteral("true") : QStringLiteral("false")) : value.toString();
    m_error = call(QStringLiteral("SetNotificationSetting"), {key, text});
    refresh();
}

void NotifySettings::setAppMode(const QString &appKey, const QString &mode)
{
    m_error = call(QStringLiteral("SetAppNotifications"), {appKey, mode});
    refresh();
}

void NotifySettings::clearList()
{
    m_error = call(QStringLiteral("ClearNotifications"), {});
    refresh();
}
