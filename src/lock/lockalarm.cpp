#include "lockalarm.h"

#include "clocksclient.h"

#include <QCoreApplication>
#include <QJSEngine>

LockAlarm::LockAlarm(QObject *parent) : QObject(parent)
{
    m_client = new ClocksClient(this);
    connect(m_client, &ClocksClient::stateChanged, this, &LockAlarm::changed);
    // Pictures: ZIRAH_LOCK_ALARM=1 shows a made-up alarm ringing
    if (!qEnvironmentVariableIsEmpty("ZIRAH_LOCK_ALARM"))
        m_client->useSample({{"ringing", QVariantList{QVariantMap{{"key", "alarm:work:1"}, {"kind", "alarm"}, {"name", "Work"},
                                                                  {"at", 1796623200000.0}, {"soundName", "Harbour bell"}, {"snoozeMin", 9}}}}});
}

LockAlarm *LockAlarm::create(QQmlEngine *, QJSEngine *)
{
    static LockAlarm *s = new LockAlarm(qApp);
    QJSEngine::setObjectOwnership(s, QJSEngine::CppOwnership);
    return s;
}

QVariantMap LockAlarm::ring() const
{
    const QVariantList r = m_client->state().value("ringing").toList();
    return r.isEmpty() ? QVariantMap() : r.last().toMap();
}

void LockAlarm::snooze(const QString &key)
{
    if (ring().value("kind") == QLatin1String("timer")) m_client->send("timer", {{"timerId", ring().value("id")}, {"action", "add"}, {"seconds", 60}});
    else m_client->send("snooze", {{"key", key}});
}
void LockAlarm::stop(const QString &key)
{
    if (ring().value("kind") == QLatin1String("timer")) m_client->send("timer", {{"timerId", ring().value("id")}, {"action", "stop"}});
    else m_client->send("stop", {{"key", key}});
}
