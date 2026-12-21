#pragma once
// The apps' side of zirah-clocks-agent's socket (clockswire.h): Zirah
// Clocks, the shell (the ringing card, the bar's timer pill and alarm sign,
// the clock panel's world clocks and next alarm) and the lock screen. It
// connects by itself, again whenever the agent restarts, and keeps the
// agent's whole state (pushed on every change):
//
//   state.alarms    [{id, hour, minute, days [1..7], date, name, sound, soundName, daysWords,
//                     loud, rampSec, snoozeMin, ringMin, wake, on, skip, next (ms, 0 none)}]
//   state.timers    [{id, name, seconds, state (idle|running|paused|ringing|done), endsAt, left, startedAt, doneAt}]
//   state.stopwatch {state (idle|running|paused), runFrom, base (ms), laps [ms totals], firstStart}
//   state.world     [{id, name, admin1, cc, country, lat, lon, elev, tz, panel}]
//   state.ringing   [{key, kind (alarm|timer), id, name, sound, soundName, at, since, snoozes, loud, ringSec, snoozeMin}]
//   state.snoozed   (as ringing; since = when it rings again)
//   state.next      {id, name, at, wake, snoozed?}: the next alarm, {} none
//   state.missed    [{key, kind, id, name, at, noted, when}]
//   state.wake      {ok, wakeAt (s), error, canWake, sleepKind, test}
//   state.sounds    [{id, name}]
//
// From QML: Clocks.ask("saveAlarm", {alarm: {...}}, function (r) { … }); Clocks.send(op, args).
#include <QHash>
#include <QJSValue>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QTimer>
#include <QVariantMap>

#include <functional>

class ClocksClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QVariantMap state READ state NOTIFY stateChanged)

  public:
    explicit ClocksClient(QObject *parent = nullptr);
    ~ClocksClient() override;

    bool connected() const { return m_ready; }
    QVariantMap state() const { return m_state; }

    using Answer = std::function<void(const QJsonObject &)>;
    void ask(const QString &op, const QJsonObject &args, Answer answer);
    Q_INVOKABLE void ask(const QString &op, const QVariantMap &args = {}, const QJSValue &callback = QJSValue());
    Q_INVOKABLE void send(const QString &op, const QVariantMap &args = {}) { ask(op, QJsonObject::fromVariantMap(args), nullptr); }
    /** Pictures and tests: show this state and never connect (requests answer {"ok": true}). */
    void useSample(const QVariantMap &state);

  signals:
    void connectedChanged();
    void stateChanged();
    // A request the agent turned down, in words for the person
    void problem(const QString &words);

  private:
    void connectNow();
    void onFrame(const QJsonObject &o);
    struct Waiting { QJsonObject request; Answer answer; qint64 since = 0; bool sent = false; };
    QLocalSocket m_socket;
    QByteArray m_buffer;
    QTimer m_retry, m_expire;
    bool m_ready = false;
    qint64 m_nextId = 1;
    QHash<qint64, Waiting> m_waiting;
    QVariantMap m_state;
    bool m_sample = false;
};
