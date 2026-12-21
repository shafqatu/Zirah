#include "systemdwatch.h"

#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

Q_LOGGING_CATEGORY(lcWatch, "zirah.jobs.watch", QtWarningMsg)

namespace
{
const QString kService = QStringLiteral("org.freedesktop.systemd1");
const QString kPath = QStringLiteral("/org/freedesktop/systemd1");
const QString kManager = QStringLiteral("org.freedesktop.systemd1.Manager");
const QString kProps = QStringLiteral("org.freedesktop.DBus.Properties");
}

SystemdWatch::SystemdWatch(const QDBusConnection &bus, const QString &name, QObject *parent)
    : QObject(parent), m_bus(bus), m_name(name)
{
    if (!m_bus.isConnected()) {
        qCWarning(lcWatch) << m_name << "systemd: no bus; the list changes only when you change it";
        return;
    }
    m_bus.connect(kService, kPath, kManager, QStringLiteral("UnitNew"), this, SLOT(onUnitNew(QString, QDBusObjectPath)));
    m_bus.connect(kService, kPath, kManager, QStringLiteral("UnitRemoved"), this, SLOT(onUnitRemoved(QString, QDBusObjectPath)));
    m_bus.connect(kService, kPath, kManager, QStringLiteral("JobNew"), this, SLOT(onJobNew(uint, QDBusObjectPath, QString)));
    m_bus.connect(kService, kPath, kManager, QStringLiteral("JobRemoved"), this, SLOT(onJobRemoved(uint, QDBusObjectPath, QString, QString)));
    m_bus.connect(kService, kPath, kManager, QStringLiteral("UnitFilesChanged"), this, SLOT(onUnitFilesChanged()));
    m_bus.connect(kService, kPath, kManager, QStringLiteral("Reloading"), this, SLOT(onReloading(bool)));
    // systemd sends its signals only while someone is subscribed, and forgets
    // the subscription when it starts again (an update re-executes it)
    auto *again = new QDBusServiceWatcher(kService, m_bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(again, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &owner) {
        if (owner.isEmpty()) return;
        m_states.clear();
        subscribe();
        emit changed(QStringLiteral("%1 systemd started again").arg(m_name));
    });
    subscribe();
}

void SystemdWatch::subscribe()
{
    const QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kManager, QStringLiteral("Subscribe"));
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        // Subscribing twice is refused by older systemd, and is harmless
        if (w->isError() && w->error().name() != QLatin1String("org.freedesktop.systemd1.AlreadySubscribed"))
            qCWarning(lcWatch) << m_name << "systemd: couldn't subscribe:" << w->error().message();
        else qCDebug(lcWatch) << m_name << "systemd: subscribed";
    });
}

void SystemdWatch::listen(const QString &path, bool on)
{
    const char *slot = SLOT(onProperties(QString, QVariantMap, QStringList, QDBusMessage));
    if (on) m_bus.connect(kService, path, kProps, QStringLiteral("PropertiesChanged"), this, slot);
    else m_bus.disconnect(kService, path, kProps, QStringLiteral("PropertiesChanged"), this, slot);
}

void SystemdWatch::setWatched(const jobs::Watched &w)
{
    if (w == m_watched || !m_bus.isConnected()) return;
    m_watched = w;
    // One match rule per unit shown: the bus daemon passes on only theirs
    QHash<QString, QString> want;
    for (const QString &unit : w.units) want.insert(jobs::unitPath(unit), unit);
    for (auto it = m_paths.cbegin(); it != m_paths.cend(); ++it)
        if (!want.contains(it.key())) {
            listen(it.key(), false);
            m_states.forget(it.key());
        }
    for (auto it = want.cbegin(); it != want.cend(); ++it)
        if (!m_paths.contains(it.key())) listen(it.key(), true);
    m_paths = want;
    qCDebug(lcWatch) << m_name << "systemd: listening to" << m_paths.size() << "units," << w.timers.size() << "timers known";
}

void SystemdWatch::onUnitNew(const QString &unit, const QDBusObjectPath &)
{
    if (jobs::unitSignalMatters(unit, true, m_watched)) emit changed(QStringLiteral("%1 UnitNew %2").arg(m_name, unit));
}

void SystemdWatch::onUnitRemoved(const QString &unit, const QDBusObjectPath &)
{
    if (jobs::unitSignalMatters(unit, false, m_watched)) emit changed(QStringLiteral("%1 UnitRemoved %2").arg(m_name, unit));
}

void SystemdWatch::onJobNew(uint, const QDBusObjectPath &, const QString &unit)
{
    if (jobs::jobSignalMatters(unit, m_watched)) emit changed(QStringLiteral("%1 JobNew %2").arg(m_name, unit));
}

void SystemdWatch::onJobRemoved(uint, const QDBusObjectPath &, const QString &unit, const QString &result)
{
    if (jobs::jobSignalMatters(unit, m_watched)) emit changed(QStringLiteral("%1 JobRemoved %2 %3").arg(m_name, unit, result));
}

void SystemdWatch::onUnitFilesChanged() { emit changed(QStringLiteral("%1 UnitFilesChanged").arg(m_name)); }

void SystemdWatch::onReloading(bool active)
{
    if (!active) emit changed(QStringLiteral("%1 reloaded").arg(m_name));
}

void SystemdWatch::onProperties(const QString &interface, const QVariantMap &values, const QStringList &invalidated, const QDBusMessage &message)
{
    const QString path = message.path();
    if (!m_paths.contains(path)) return;
    if (m_states.changed(path, interface, values, invalidated))
        emit changed(QStringLiteral("%1 %2 %3").arg(m_name, m_paths.value(path), interface.section(QLatin1Char('.'), -1)));
}
