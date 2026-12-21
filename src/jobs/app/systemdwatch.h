#pragma once
// One systemd manager's signals for Zirah Jobs (yours on the session bus,
// the system's on the system bus), boiled down to "something the window shows
// has changed". Which signals count, and why, is in core/watch.h.
//
// QT_LOGGING_RULES=zirah.jobs.watch.debug=true prints each signal that
// brings a look, and each look.
#include "watch.h"

#include <QDBusConnection>
#include <QLoggingCategory>
#include <QObject>

Q_DECLARE_LOGGING_CATEGORY(lcWatch)

class QDBusMessage;
class QDBusObjectPath;

class SystemdWatch : public QObject
{
    Q_OBJECT
  public:
    SystemdWatch(const QDBusConnection &bus, const QString &name, QObject *parent = nullptr);
    // The units the window shows now: their properties are listened to, other units' aren't
    void setWatched(const jobs::Watched &w);

  signals:
    void changed(const QString &why);

  private slots:
    void onUnitNew(const QString &unit, const QDBusObjectPath &path);
    void onUnitRemoved(const QString &unit, const QDBusObjectPath &path);
    void onJobNew(uint id, const QDBusObjectPath &job, const QString &unit);
    void onJobRemoved(uint id, const QDBusObjectPath &job, const QString &unit, const QString &result);
    void onUnitFilesChanged();
    void onReloading(bool active);
    void onProperties(const QString &interface, const QVariantMap &values, const QStringList &invalidated, const QDBusMessage &message);

  private:
    void subscribe();
    void listen(const QString &path, bool on);
    QDBusConnection m_bus;
    QString m_name;                 // "yours" or "system", for the log
    jobs::Watched m_watched;
    QHash<QString, QString> m_paths;   // object path → unit, those listened to
    jobs::UnitStates m_states;
};
