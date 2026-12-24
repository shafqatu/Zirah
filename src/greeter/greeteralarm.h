#pragma once
// Alarms at the login screen (Zirah Clocks, the user's answer of 6 Dec
// 2026): while nobody is logged in, alarms of people who logged out still
// ring here, showing the time only (never the alarm's name or whose it is),
// with Snooze and Stop. The root wake helper keeps the times
// (/run/zirah-wake.socket, "due", "stop", "snooze"); the greeter asks it
// every 15 seconds and plays the Zirah sound with pw-play.
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class GreeterAlarm : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(GreeterAlarm)
    QML_SINGLETON
    // {key, at (s), ring (s), sound}; {} none
    Q_PROPERTY(QVariantMap due READ due NOTIFY changed)

  public:
    static GreeterAlarm *create(QQmlEngine *, QJSEngine *);
    QVariantMap due() const { return m_due; }
    Q_INVOKABLE void snooze();
    Q_INVOKABLE void stop();

  signals:
    void changed();

  private:
    explicit GreeterAlarm(QObject *parent = nullptr);
    ~GreeterAlarm() override;
    void ask();
    void send(const QByteArray &line, bool thenAsk);
    void play();
    QTimer m_poll;
    QProcess m_player;
    QVariantMap m_due;
    qint64 m_since = 0;
};
