#pragma once
// The desktop's side of Zirah Clocks (src/clocks; designed 6 Dec 2026,
// boards "Ringing" and "Clock panel"): zirah-clocks-agent keeps and rings
// alarms and timers; the shell draws them.
//
//   - the alarm card over everything (AlarmCard.qml): its own path, not a
//     notification, so Do Not Disturb never holds it; the lock screen draws
//     its own (src/lock);
//   - the timers' banner with +1 min, +5 min and Stop (TimerBanner.qml);
//   - the top bar's timer pill (TimerLight.qml) and its panel
//     (TimersPanel.qml), and the alarm sign while an alarm is set within 24
//     hours (barmodel.js, StatusArea.qml);
//   - the clock panel's world clocks and next alarm (ClockPanelClocks.qml);
//   - "Missed alarm" notes, one per alarm, in the clock's list;
//   - holding the lid and sleep from a minute and a half before an alarm
//     until it stops ringing (logind's handle-lid-switch and sleep
//     inhibitors), so a closed laptop that woke for it rings, then sleeps;
//   - the shutdown question's "Sleep instead" (shutdownAlarm, Overlay.qml).
#include <QDBusUnixFileDescriptor>
#include <QJsonObject>
#include <functional>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class ClocksClient;
class QJSEngine;
class QQmlEngine;

class ShellClocks : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Clocks)
    QML_SINGLETON
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)
    // The alarm ringing now (the newest), {} none: {key, name, at, since, sound, soundName, snoozeMin, ringSec, loud, rampSec}
    Q_PROPERTY(QVariantMap alarmRing READ alarmRing NOTIFY changed)
    // Timers ringing now
    Q_PROPERTY(QVariantList timerRings READ timerRings NOTIFY changed)
    // The bar's pill: {kind: timer|stopwatch, id, name, endsAt, left (ms), paused, ringing, base, runFrom}; {} none
    Q_PROPERTY(QVariantMap pill READ pill NOTIFY changed)
    // The next alarm within 24 hours (the bar's sign, the panel): {id, name, at, snoozed}; {} none
    Q_PROPERTY(QVariantMap nextAlarm READ nextAlarm NOTIFY changed)
    // The world clocks shown in the clock panel (three at most)
    Q_PROPERTY(QVariantList panelWorld READ panelWorld NOTIFY changed)
    // An alarm or timer due within 24 hours: shutting down offers Sleep instead
    Q_PROPERTY(QVariantMap shutdownAlarm READ shutdownAlarm NOTIFY changed)
    Q_PROPERTY(bool holding READ holding NOTIFY changed)

  public:
    explicit ShellClocks(QObject *parent = nullptr);
    static ShellClocks *instance();
    static ShellClocks *create(QQmlEngine *, QJSEngine *);

    bool connected() const;
    QVariantMap state() const;
    QVariantMap alarmRing() const;
    QVariantList timerRings() const;
    QVariantMap pill() const;
    QVariantMap nextAlarm() const;
    QVariantList panelWorld() const;
    QVariantMap shutdownAlarm() const;
    bool holding() const { return m_hold.isValid(); }

    Q_INVOKABLE void snooze(const QString &key, int minutes = 0);
    Q_INVOKABLE void stop(const QString &key);
    Q_INVOKABLE void timer(const QString &id, const QString &action, int seconds = 60);
    Q_INVOKABLE void stopwatch(const QString &action);
    Q_INVOKABLE void openClocks(const QString &page = QString());
    /** {hm, hour, minute, dayDiff, rel (s), day (bool)} for a time zone now (the panel's world clocks). */
    Q_INVOKABLE QVariantMap zoneNow(const QString &tz, double lat, double lon) const;
    /** For pictures: show this state (ZIRAH_SHELL_DEMO). */
    void useSample(const QVariantMap &state);
    /** One request to the agent, with its answer (the professor's timers and alarms: professoracts.h). */
    void ask(const QString &op, const QJsonObject &args, const std::function<void(const QJsonObject &)> &answer);

  signals:
    void changed();

  private slots:
    void checkHold();

  private:
    void onState();
    void noteMissed();
    ClocksClient *m_client = nullptr;
    QTimer m_tick;                   // runs only while something counts down or rings
    QTimer m_holdCheck;
    QDBusUnixFileDescriptor m_hold;
    QSet<QString> m_noted;
    void batteryNote(qint64 alarmAt, const QString &name);
    qint64 m_batteryNoted = 0;   // the alarm the low-battery note was given for
};
