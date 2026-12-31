#pragma once
// zirah-clocks-agent: Zirah Clocks' part that keeps running (one per
// person, with the session; src/clocks/data/zirah-clocks-agent.service).
// It keeps the alarms, timers, the stopwatch and the world clocks in
// ~/.local/share/zirah/clocks, rings them through PipeWire (media role
// Alarm, turning the speakers up for the ring when they're off or very low
// and back afterwards), and tells the root wake helper when the computer
// must be awake. It has no network, no screen and no session bus: it runs
// behind zirah-seal's walls (spec "clocks"), and the shell draws its cards.
#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QLocalServer>
#include <QLocalSocket>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QSocketNotifier>
#include <QTimer>

#include "clockscore.h"

// A wall-clock alarm that keeps counting while the computer sleeps and
// notices when the clock is set (timerfd on CLOCK_REALTIME)
class WallTimer : public QObject
{
    Q_OBJECT
  public:
    explicit WallTimer(QObject *parent = nullptr);
    ~WallTimer() override;
    void arm(qint64 atMs);   // 0: off
  signals:
    void fired();
    void clockSet();
  private:
    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
};

struct Timer
{
    QString id, name;
    int seconds = 300;         // its length
    QString state = QStringLiteral("idle");   // idle | running | paused | ringing | done
    qint64 endsAt = 0;         // ms, while running
    qint64 left = 0;           // ms, while paused
    qint64 startedAt = 0;      // ms, the start of this run
    qint64 doneAt = 0;
    QString sound = QStringLiteral("steel-chime");
    static Timer fromJson(const QJsonObject &o);
    QJsonObject toJson() const;
};

struct Ring
{
    QString key;     // alarm:<id>:<at> | timer:<id>
    QString kind;    // alarm | timer
    QString id, name, sound;
    qint64 at = 0;       // ms: when it was due
    qint64 since = 0;    // ms: when this ring started (after a snooze too)
    int snoozes = 0;
    double loud = 0.8;
    int rampSec = 30;
    int ringSec = 600;
    int snoozeMin = 9;
    QJsonObject toJson() const;
    static Ring fromJson(const QJsonObject &o);
};

class Agent : public QObject
{
    Q_OBJECT
  public:
    explicit Agent(QObject *parent = nullptr);
    ~Agent() override;
    bool listen();

  private:
    // ---- the person's things
    void load();
    void saveAlarms();
    void saveTimers();
    void saveStopwatch();
    void saveWorld();
    void saveState();
    QString dir() const;

    // ---- requests
    void onConnection();
    void onFrame(QLocalSocket *s, const QJsonObject &req);
    QJsonObject handle(const QJsonObject &req, QLocalSocket *s);
    QJsonObject state() const;
    void changed();   // push the state, plan again, tell the wake helper (soon)

    // ---- time
    void plan();
    void onTime();
    void startRing(const Ring &r);
    void endRing(const QString &key, bool answered);
    void snooze(const QString &key, int minutes);
    void noteMissed(const QString &kind, const QString &id, const QString &name, qint64 at);
    void catchUp();

    // ---- sound
    void sound();
    void playOnce();
    void stopSound();
    void raiseSpeakers();
    void restoreSpeakers();
    void preview(const QString &sound, double loud);

    // ---- waking (the root helper)
    void tellWakeHelper();

    QLocalServer m_server;
    QList<QPointer<QLocalSocket>> m_watchers;
    QHash<QLocalSocket *, QByteArray> m_buffers;

    QList<clocks::Alarm> m_alarms;
    QList<Timer> m_timers;
    QJsonObject m_stopwatch;     // {state, runFrom (ms), base (ms), laps [ms totals], firstStart}
    QJsonArray m_world;          // [{id,name,admin1,cc,country,lat,lon,elev,tz}]
    QList<Ring> m_ringing;
    QList<Ring> m_snoozed;       // .since = when it rings again
    QJsonArray m_missed;         // [{key, kind, name, at, noted}]
    QHash<QString, qint64> m_rang;   // alarm id → the last instance rung (ms), so it rings once
    qint64 m_lastSeen = 0;
    qint64 m_lastCheck = 0;      // everything due up to here was handled (ms)
    QJsonObject m_savedState;    // state.json as last written, but for lastSeen
    qint64 m_savedAt = 0;
    QJsonObject m_wake;          // {ok, wakeAt, error, sent}

    WallTimer m_wall;
    QTimer m_tick;               // every 20 s: the time zone, the ramp, a safety net
    QTimer m_wakeSoon;           // the helper hears of changes a second later, once
    QTimer m_saveSoon;

    QProcess *m_player = nullptr;
    QProcess *m_previewer = nullptr;
    qint64 m_playFrom = 0;
    bool m_raised = false;
    double m_oldVolume = -1;
    bool m_oldMuted = false;
};
