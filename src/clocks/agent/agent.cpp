#include "agent.h"

#include "clockswire.h"
#include "dropconnections.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cmath>
#include <sys/timerfd.h>
#include <unistd.h>

using namespace clocks;

namespace
{
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

// Is the person logged in here (logind: an active or online session)? While
// nobody is, the login screen rings their alarms (zirah-wake-helper), not this.
bool personHere()
{
    QFile f(QStringLiteral("/run/systemd/users/%1").arg(::getuid()));
    if (!f.open(QIODevice::ReadOnly)) return true;   // no logind to ask (tests): yes
    for (const QByteArray &line : f.readAll().split('\n'))
        if (line.startsWith("STATE=")) { const QByteArray st = line.mid(6).trimmed(); return st == "active" || st == "online"; }
    return true;
}
QString newId() { return QUuid::createUuid().toString(QUuid::Id128).left(10); }

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(4 * 1024 * 1024)).object();
}

bool writeJson(const QString &path, const QJsonObject &o)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}

constexpr int kMaxAlarms = 100;
constexpr int kMaxTimers = 40;
constexpr int kMaxWorld = 24;
constexpr int kMaxLaps = 999;
constexpr int kTimerRingSec = 60;   // timers ring a minute, then "Timer done" stays in the list
}   // namespace

// ============================================================================
// WallTimer

WallTimer::WallTimer(QObject *parent) : QObject(parent)
{
    m_fd = ::timerfd_create(CLOCK_REALTIME, TFD_NONBLOCK | TFD_CLOEXEC);
    if (m_fd < 0) return;
    m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, [this] {
        quint64 n = 0;
        const ssize_t r = ::read(m_fd, &n, sizeof n);
        if (r < 0 && errno == ECANCELED) emit clockSet();   // someone set the clock
        else emit fired();
    });
}

WallTimer::~WallTimer()
{
    if (m_fd >= 0) ::close(m_fd);
}

void WallTimer::arm(qint64 atMs)
{
    if (m_fd < 0) return;
    itimerspec spec{};
    if (atMs > 0) {
        spec.it_value.tv_sec = atMs / 1000;
        spec.it_value.tv_nsec = (atMs % 1000) * 1000000;
    }
    ::timerfd_settime(m_fd, atMs > 0 ? (TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET) : 0, &spec, nullptr);
}

// ============================================================================
// Timer, Ring

Timer Timer::fromJson(const QJsonObject &o)
{
    Timer t;
    t.id = o.value("id").toString();
    t.name = o.value("name").toString().left(60);
    t.seconds = std::clamp(o.value("seconds").toInt(300), 1, 99 * 3600);
    t.state = o.value("state").toString(QStringLiteral("idle"));
    if (!QStringList{"idle", "running", "paused", "ringing", "done"}.contains(t.state)) t.state = QStringLiteral("idle");
    t.endsAt = qint64(o.value("endsAt").toDouble());
    t.left = qint64(o.value("left").toDouble());
    t.startedAt = qint64(o.value("startedAt").toDouble());
    t.doneAt = qint64(o.value("doneAt").toDouble());
    t.sound = o.value("sound").toString(QStringLiteral("steel-chime"));
    return t;
}

QJsonObject Timer::toJson() const
{
    return {{"id", id}, {"name", name}, {"seconds", seconds}, {"state", state}, {"endsAt", double(endsAt)}, {"left", double(left)},
            {"startedAt", double(startedAt)}, {"doneAt", double(doneAt)}, {"sound", sound}};
}

QJsonObject Ring::toJson() const
{
    return {{"key", key}, {"kind", kind}, {"id", id}, {"name", name}, {"sound", sound}, {"soundName", soundName(sound)}, {"at", double(at)},
            {"since", double(since)}, {"snoozes", snoozes}, {"loud", loud}, {"rampSec", rampSec}, {"ringSec", ringSec}, {"snoozeMin", snoozeMin}};
}

Ring Ring::fromJson(const QJsonObject &o)
{
    Ring r;
    r.key = o.value("key").toString();
    r.kind = o.value("kind").toString();
    r.id = o.value("id").toString();
    r.name = o.value("name").toString();
    r.sound = o.value("sound").toString();
    r.at = qint64(o.value("at").toDouble());
    r.since = qint64(o.value("since").toDouble());
    r.snoozes = o.value("snoozes").toInt();
    r.loud = o.value("loud").toDouble(0.8);
    r.rampSec = o.value("rampSec").toInt(30);
    r.ringSec = o.value("ringSec").toInt(600);
    r.snoozeMin = o.value("snoozeMin").toInt(9);
    return r;
}

// ============================================================================
// Agent

Agent::Agent(QObject *parent) : QObject(parent)
{
    load();
    connect(&m_wall, &WallTimer::fired, this, &Agent::onTime);
    connect(&m_wall, &WallTimer::clockSet, this, [this] { onTime(); changed(); });
    m_tick.setInterval(20 * 1000);
    int ticks = 0;
    connect(&m_tick, &QTimer::timeout, this, [this, ticks]() mutable {
        onTime();
        if (!m_ringing.isEmpty()) sound();
        // Once an hour the wake helper hears again (a missed reply, a new day)
        if (++ticks % 180 == 0) tellWakeHelper();
        if (ticks % 3 == 0) saveState();
    });
    m_tick.start();
    m_wakeSoon.setSingleShot(true);
    m_wakeSoon.setInterval(1000);
    connect(&m_wakeSoon, &QTimer::timeout, this, &Agent::tellWakeHelper);
    m_saveSoon.setSingleShot(true);
    m_saveSoon.setInterval(500);
    connect(&m_saveSoon, &QTimer::timeout, this, &Agent::saveState);
    catchUp();
}

// The shell's, the lock screen's and the app's connections first: they're
// m_server's, which C++ takes apart after m_buffers and m_watchers, and one
// still open then said "disconnected" into those freed lists (the same fault
// as the security service's finger broker, 31 Dec 2026)
Agent::~Agent()
{
    zirah::dropConnections({&m_server});
    m_watchers.clear();
    m_buffers.clear();
}

QString Agent::dir() const
{
    const QString d = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/clocks");
    QDir().mkpath(d);
    return d;
}

void Agent::load()
{
    const QString d = dir();
    for (const QJsonValue &v : readJson(d + "/alarms.json").value("alarms").toArray()) {
        clocks::Alarm a = clocks::Alarm::fromJson(v.toObject());
        if (!a.id.isEmpty() && m_alarms.size() < kMaxAlarms) m_alarms << a;
    }
    const QJsonObject t = readJson(d + "/timers.json");
    if (t.isEmpty()) {
        // A first start: three timers to start with (renamed or deleted at will)
        const QList<QPair<QString, int>> starters{{tr("Tea"), 4 * 60}, {tr("Eggs"), 7 * 60}, {tr("Pasta"), 10 * 60}};
        for (const auto &[name, secs] : starters) {
            Timer x;
            x.id = newId(); x.name = name; x.seconds = secs;
            m_timers << x;
        }
        saveTimers();
    } else {
        for (const QJsonValue &v : t.value("timers").toArray()) {
            Timer x = Timer::fromJson(v.toObject());
            if (!x.id.isEmpty() && m_timers.size() < kMaxTimers) m_timers << x;
        }
    }
    m_stopwatch = readJson(d + "/stopwatch.json");
    if (m_stopwatch.value("state").toString().isEmpty()) m_stopwatch = {{"state", "idle"}, {"base", 0}, {"laps", QJsonArray()}};
    m_world = readJson(d + "/world.json").value("places").toArray();
    const QJsonObject s = readJson(d + "/state.json");
    m_lastSeen = qint64(s.value("lastSeen").toDouble());
    m_missed = s.value("missed").toArray();
    for (const QJsonValue &v : s.value("ringing").toArray()) m_ringing << Ring::fromJson(v.toObject());
    for (const QJsonValue &v : s.value("snoozed").toArray()) m_snoozed << Ring::fromJson(v.toObject());
    const QJsonObject rang = s.value("rang").toObject();
    for (auto it = rang.begin(); it != rang.end(); ++it) m_rang.insert(it.key(), qint64(it.value().toDouble()));
}

void Agent::saveAlarms()
{
    QJsonArray a;
    for (const clocks::Alarm &x : m_alarms) a << x.toJson();
    writeJson(dir() + "/alarms.json", {{"alarms", a}});
}

void Agent::saveTimers()
{
    QJsonArray a;
    for (const Timer &x : m_timers) a << x.toJson();
    writeJson(dir() + "/timers.json", {{"timers", a}});
}

void Agent::saveStopwatch() { writeJson(dir() + "/stopwatch.json", m_stopwatch); }
void Agent::saveWorld() { writeJson(dir() + "/world.json", {{"places", m_world}}); }

void Agent::saveState()
{
    const qint64 now = nowMs();
    m_lastSeen = std::max(m_lastSeen, now);
    QJsonArray ringing, snoozed;
    for (const Ring &r : m_ringing) ringing << r.toJson();
    for (const Ring &r : m_snoozed) snoozed << r.toJson();
    QJsonObject rang;
    for (auto it = m_rang.cbegin(); it != m_rang.cend(); ++it) rang.insert(it.key(), double(it.value()));
    QJsonObject state{{"missed", m_missed}, {"ringing", ringing}, {"snoozed", snoozed}, {"rang", rang}};
    // Each save is a flush to the disk: the minute's look writes only when
    // something changed, or once an hour to move lastSeen on (each alarm's
    // last ring is in "rang" already, so an older lastSeen rings nothing twice)
    if (state == m_savedState && now - m_savedAt < 3600 * 1000) return;
    const QJsonObject unchanged = state;
    state.insert("lastSeen", double(m_lastSeen));
    if (writeJson(dir() + "/state.json", state)) {
        m_savedState = unchanged;
        m_savedAt = now;
    }
}

// ---- the socket ------------------------------------------------------------

bool Agent::listen()
{
    const QString path = socketPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile::setPermissions(QFileInfo(path).absolutePath(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    // One agent per person: another one answering keeps the place
    QLocalSocket probe;
    probe.connectToServer(path);
    if (probe.waitForConnected(300)) return false;
    QLocalServer::removeServer(path);
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!m_server.listen(path)) return false;
    connect(&m_server, &QLocalServer::newConnection, this, &Agent::onConnection);
    return true;
}

void Agent::onConnection()
{
    while (QLocalSocket *s = m_server.nextPendingConnection()) {
        connect(s, &QLocalSocket::readyRead, this, [this, s] {
            QByteArray &buf = m_buffers[s];
            buf += s->readAll();
            if (!takeFrames(buf, [this, s](const QJsonObject &o) { onFrame(s, o); })) s->abort();
        });
        connect(s, &QLocalSocket::disconnected, this, [this, s] {
            m_buffers.remove(s);
            m_watchers.removeAll(s);
            s->deleteLater();
        });
    }
}

void Agent::onFrame(QLocalSocket *s, const QJsonObject &req)
{
    QJsonObject answer = handle(req, s);
    answer.insert("id", req.value("id"));
    if (s->state() == QLocalSocket::ConnectedState) s->write(frame(answer));
}

QJsonObject Agent::state() const
{
    const qint64 now = nowMs();
    QJsonArray alarms;
    QJsonObject next;
    for (const clocks::Alarm &a : m_alarms) {
        QJsonObject o = a.toJson();
        const QDateTime at = nextRing(a, QDateTime::fromMSecsSinceEpoch(std::max(now, m_rang.value(a.id))));
        o.insert("next", at.isValid() ? double(at.toMSecsSinceEpoch()) : 0.0);
        o.insert("soundName", soundName(a.sound));
        o.insert("daysWords", daysWords(a.days));
        alarms << o;
        if (at.isValid() && (next.isEmpty() || at.toMSecsSinceEpoch() < qint64(next.value("at").toDouble())))
            next = {{"id", a.id}, {"name", a.name}, {"at", double(at.toMSecsSinceEpoch())}, {"wake", a.wake}};
    }
    for (const Ring &r : m_snoozed)
        if (r.kind == QLatin1String("alarm") && (next.isEmpty() || r.since < qint64(next.value("at").toDouble())))
            next = {{"id", r.id}, {"name", r.name}, {"at", double(r.since)}, {"snoozed", true}, {"wake", true}};
    QJsonArray timers, ringing, snoozed;
    for (const Timer &t : m_timers) timers << t.toJson();
    for (const Ring &r : m_ringing) ringing << r.toJson();
    for (const Ring &r : m_snoozed) snoozed << r.toJson();
    QJsonArray sounds;
    for (const QString &id : zirahSounds()) sounds << QJsonObject{{"id", id}, {"name", soundName(id)}};
    if (QFileInfo::exists(QStringLiteral("/usr/share/sounds/freedesktop/stereo/alarm-clock-elapsed.oga")))
        sounds << QJsonObject{{"id", "freedesktop"}, {"name", soundName("freedesktop")}};
    return {{"now", double(now)}, {"alarms", alarms}, {"timers", timers}, {"stopwatch", m_stopwatch}, {"world", m_world},
            {"ringing", ringing}, {"snoozed", snoozed}, {"next", next}, {"missed", m_missed}, {"wake", m_wake}, {"sounds", sounds}};
}

void Agent::changed()
{
    plan();
    QJsonObject push = state();
    push.insert("push", "state");
    const QByteArray f = frame(push);
    for (const QPointer<QLocalSocket> &w : std::as_const(m_watchers))
        if (w && w->state() == QLocalSocket::ConnectedState) w->write(f);
    m_wakeSoon.start();
    m_saveSoon.start();
}

QJsonObject Agent::handle(const QJsonObject &req, QLocalSocket *s)
{
    const QString op = req.value("op").toString();
    const qint64 now = nowMs();
    auto alarmAt = [this](const QString &id) { for (int i = 0; i < m_alarms.size(); ++i) if (m_alarms[i].id == id) return i; return -1; };
    auto timerAt = [this](const QString &id) { for (int i = 0; i < m_timers.size(); ++i) if (m_timers[i].id == id) return i; return -1; };
    auto ok = [this](QJsonObject extra = {}) { changed(); extra.insert("ok", true); return extra; };

    if (op == QLatin1String("watch")) {
        if (!m_watchers.contains(s)) m_watchers << s;
        return state();
    }
    if (op == QLatin1String("state")) return state();

    // ---- alarms
    if (op == QLatin1String("saveAlarm")) {
        clocks::Alarm a = clocks::Alarm::fromJson(req.value("alarm").toObject());
        const int i = a.id.isEmpty() ? -1 : alarmAt(a.id);
        if (i < 0 && m_alarms.size() >= kMaxAlarms) return {{"error", tr("That’s as many alarms as Clocks keeps (%1).").arg(kMaxAlarms)}};
        if (a.id.isEmpty() || i < 0) a.id = newId();
        if (a.once()) a.date = onceDate(a.hour, a.minute, QDateTime::currentDateTime());
        a.on = true;
        a.skip.clear();
        if (i >= 0) m_alarms[i] = a; else m_alarms << a;
        m_rang.insert(a.id, now);   // from now on (a time that just passed doesn't ring at once)
        saveAlarms();
        return ok({{"alarmId", a.id}});
    }
    if (op == QLatin1String("deleteAlarm")) {
        const int i = alarmAt(req.value("alarmId").toString());
        if (i < 0) return {{"error", tr("That alarm is gone already.")}};
        const QString id = m_alarms[i].id;
        m_alarms.removeAt(i);
        m_rang.remove(id);
        for (int j = m_snoozed.size() - 1; j >= 0; --j) if (m_snoozed[j].id == id) m_snoozed.removeAt(j);
        saveAlarms();
        return ok();
    }
    if (op == QLatin1String("setAlarmOn")) {
        const int i = alarmAt(req.value("alarmId").toString());
        if (i < 0) return {{"error", tr("That alarm is gone already.")}};
        clocks::Alarm &a = m_alarms[i];
        a.on = req.value("on").toBool();
        if (a.on && a.once()) a.date = onceDate(a.hour, a.minute, QDateTime::currentDateTime());
        if (a.on) m_rang.insert(a.id, now);
        if (!a.on) a.skip.clear();
        saveAlarms();
        return ok();
    }
    if (op == QLatin1String("skipNext")) {
        const int i = alarmAt(req.value("alarmId").toString());
        if (i < 0) return {{"error", tr("That alarm is gone already.")}};
        clocks::Alarm &a = m_alarms[i];
        if (req.value("skip").toBool()) {
            a.skip.clear();
            const QDateTime at = nextRing(a, QDateTime::currentDateTime());
            a.skip = at.isValid() ? at.date().toString(Qt::ISODate) : QString();
        } else a.skip.clear();
        saveAlarms();
        return ok();
    }

    // ---- ringing
    if (op == QLatin1String("snooze")) { snooze(req.value("key").toString(), req.value("minutes").toInt(0)); return ok(); }
    if (op == QLatin1String("stop")) {
        const QString key = req.value("key").toString();
        if (key == QLatin1String("all")) { while (!m_ringing.isEmpty()) endRing(m_ringing.first().key, true); }
        else endRing(key, true);
        // A snoozed alarm stopped from the clock panel or the app ("Stop the snooze")
        for (int j = m_snoozed.size() - 1; j >= 0; --j) if (m_snoozed[j].key == key) m_snoozed.removeAt(j);
        return ok();
    }
    if (op == QLatin1String("noted")) {
        const QJsonArray keys = req.value("keys").toArray();
        for (int i = 0; i < m_missed.size(); ++i) {
            QJsonObject m = m_missed[i].toObject();
            if (keys.contains(m.value("key"))) { m.insert("noted", true); m_missed[i] = m; }
        }
        return ok();
    }
    if (op == QLatin1String("clearMissed")) {
        const QString key = req.value("key").toString();
        for (int i = m_missed.size() - 1; i >= 0; --i)
            if (key.isEmpty() || m_missed[i].toObject().value("key").toString() == key) m_missed.removeAt(i);
        return ok();
    }
    if (op == QLatin1String("preview")) { preview(req.value("sound").toString(), req.value("loud").toDouble(0.8)); return {{"ok", true}}; }
    if (op == QLatin1String("previewStop")) { preview(QString(), 0); return {{"ok", true}}; }

    // ---- timers
    if (op == QLatin1String("saveTimer")) {
        const QJsonObject o = req.value("timer").toObject();
        const int i = timerAt(o.value("id").toString());
        if (i < 0 && m_timers.size() >= kMaxTimers) return {{"error", tr("That’s as many timers as Clocks keeps (%1).").arg(kMaxTimers)}};
        Timer t = i >= 0 ? m_timers[i] : Timer();
        if (i < 0) t.id = newId();
        t.name = o.value("name").toString(t.name).trimmed().left(60);
        if (t.name.isEmpty()) t.name = tr("Timer");
        t.seconds = std::clamp(o.value("seconds").toInt(t.seconds), 1, 99 * 3600);
        if (i >= 0) m_timers[i] = t; else m_timers << t;
        if (req.value("start").toBool()) {
            Timer &x = i >= 0 ? m_timers[i] : m_timers.last();
            x.state = "running"; x.startedAt = now; x.endsAt = now + qint64(x.seconds) * 1000; x.left = 0;
        }
        saveTimers();
        return ok({{"timerId", t.id}});
    }
    if (op == QLatin1String("timer")) {
        const int i = timerAt(req.value("timerId").toString());
        if (i < 0) return {{"error", tr("That timer is gone already.")}};
        Timer &t = m_timers[i];
        const QString act = req.value("action").toString();
        const QString ringKey = QStringLiteral("timer:") + t.id;
        if (act == QLatin1String("start")) {
            if (t.state == QLatin1String("paused") && t.left > 0) { t.endsAt = now + t.left; t.left = 0; }
            else if (t.state != QLatin1String("running")) { t.startedAt = now; t.endsAt = now + qint64(t.seconds) * 1000; }
            t.state = "running";
            endRing(ringKey, true);
        } else if (act == QLatin1String("pause") && t.state == QLatin1String("running")) {
            t.left = std::max<qint64>(0, t.endsAt - now); t.state = "paused";
        } else if (act == QLatin1String("add")) {
            const qint64 add = qint64(std::clamp(req.value("seconds").toInt(60), 1, 3600)) * 1000;
            if (t.state == QLatin1String("running")) t.endsAt += add;
            else if (t.state == QLatin1String("paused")) t.left += add;
            else { endRing(ringKey, true); t.state = "running"; t.startedAt = now; t.endsAt = now + add; }
        } else if (act == QLatin1String("stop")) {
            endRing(ringKey, true);
            t.state = "idle"; t.endsAt = 0; t.left = 0; t.doneAt = 0;
        } else if (act == QLatin1String("delete")) {
            endRing(ringKey, true);
            m_timers.removeAt(i);
        } else return {{"error", tr("Clocks doesn’t know how to do that.")}};
        saveTimers();
        return ok();
    }

    // ---- the stopwatch
    if (op == QLatin1String("stopwatch")) {
        const QString act = req.value("action").toString();
        const QString st = m_stopwatch.value("state").toString();
        const qint64 base = qint64(m_stopwatch.value("base").toDouble()), from = qint64(m_stopwatch.value("runFrom").toDouble());
        const qint64 elapsed = base + (st == QLatin1String("running") ? now - from : 0);
        if (act == QLatin1String("start") && st != QLatin1String("running")) {
            m_stopwatch.insert("state", "running");
            m_stopwatch.insert("runFrom", double(now));
            if (st == QLatin1String("idle")) m_stopwatch.insert("firstStart", double(now));
        } else if (act == QLatin1String("pause") && st == QLatin1String("running")) {
            m_stopwatch.insert("state", "paused");
            m_stopwatch.insert("base", double(elapsed));
        } else if (act == QLatin1String("lap") && st == QLatin1String("running")) {
            QJsonArray laps = m_stopwatch.value("laps").toArray();
            if (laps.size() < kMaxLaps) laps << double(elapsed);
            m_stopwatch.insert("laps", laps);
        } else if (act == QLatin1String("reset")) {
            m_stopwatch = {{"state", "idle"}, {"base", 0}, {"laps", QJsonArray()}};
        }
        saveStopwatch();
        return ok();
    }

    // ---- world clocks
    if (op == QLatin1String("setWorld")) {
        QJsonArray places;
        for (const QJsonValue &v : req.value("places").toArray()) {
            const QJsonObject p = v.toObject();
            if (p.value("tz").toString().isEmpty() || places.size() >= kMaxWorld) continue;
            places << QJsonObject{{"id", p.value("id")}, {"name", p.value("name").toString().left(80)}, {"admin1", p.value("admin1")}, {"cc", p.value("cc")},
                                  {"country", p.value("country")}, {"lat", p.value("lat")}, {"lon", p.value("lon")}, {"elev", p.value("elev")},
                                  {"tz", p.value("tz")}, {"panel", p.value("panel").toBool(true)}};
        }
        m_world = places;
        saveWorld();
        return ok();
    }
    if (op == QLatin1String("wake")) { tellWakeHelper(); return {{"wake", m_wake}}; }
    return {{"error", tr("Clocks doesn’t know “%1”.").arg(op.left(40))}};
}

// ---- time --------------------------------------------------------------------

void Agent::catchUp()
{
    const qint64 now = nowMs();
    // Off for a while (logged out, switched off): what was due meanwhile rings
    // now if it's still within its ringing time, otherwise it's one note
    for (const clocks::Alarm &a : std::as_const(m_alarms))
        if (!m_rang.contains(a.id)) m_rang.insert(a.id, m_lastSeen > 0 ? m_lastSeen : now);
    // The first look goes back to when the agent last ran: starting from now
    // (as until 9 December 2026) skipped everything due while it was off,
    // with no ring and no note. Each alarm's own last ring ("rang") still
    // keeps anything from ringing twice.
    if (m_lastCheck <= 0) m_lastCheck = m_lastSeen > 0 ? std::min(m_lastSeen, now) : now;
    onTime();
    // Rings that were going when the agent stopped go on (or end now)
    changed();
}

void Agent::onTime()
{
    const qint64 now = nowMs();
    const qint64 horizon = now + 999;
    // From the last look (not from now: the wall timer fires right at an alarm's time)
    const qint64 from = m_lastCheck > 0 ? m_lastCheck : now;
    bool any = false;
    // Alarms
    for (int i = 0; i < m_alarms.size(); ++i) {
        clocks::Alarm &a = m_alarms[i];
        if (!a.on) continue;
        qint64 after = std::max(m_rang.value(a.id, 0), from);
        qint64 missedAt = 0;   // only the latest miss is noted: one note per alarm
        // Off for years at most: an alarm rings once a day at most
        for (int guard = 0; guard < 2000; ++guard) {
            const QDateTime at = nextRing(a, QDateTime::fromMSecsSinceEpoch(after));
            if (!at.isValid() || at.toMSecsSinceEpoch() > horizon) break;
            const qint64 due = at.toMSecsSinceEpoch();
            after = due;
            m_rang.insert(a.id, due);
            any = true;
            if (!personHere()) {
                // Logged out: the login screen rings it (the time only), so no note here
                std::fprintf(stderr, "zirah-clocks-agent: an alarm was due while you were logged out\n");
            } else if (now - due < qint64(a.ringMin) * 60000) {
                Ring r;
                r.key = QStringLiteral("alarm:%1:%2").arg(a.id).arg(due / 1000);
                r.kind = "alarm"; r.id = a.id; r.name = a.name; r.sound = a.sound; r.at = due; r.since = now;
                r.loud = a.loud; r.rampSec = a.rampSec; r.ringSec = a.ringMin * 60; r.snoozeMin = a.snoozeMin;
                startRing(r);
            } else missedAt = due;
            if (a.once()) { a.on = false; break; }
        }
        if (missedAt > 0) noteMissed("alarm", a.id, a.name, missedAt);
    }
    if (any) saveAlarms();
    // Snoozes
    for (int i = m_snoozed.size() - 1; i >= 0; --i)
        if (m_snoozed[i].since <= horizon) {
            Ring r = m_snoozed.takeAt(i);
            r.since = now;
            startRing(r);
            any = true;
        }
    // Timers
    bool timers = false;
    for (Timer &t : m_timers)
        if (t.state == QLatin1String("running") && t.endsAt <= horizon) {
            t.state = "ringing";
            t.doneAt = t.endsAt;
            Ring r;
            r.key = QStringLiteral("timer:") + t.id;
            r.kind = "timer"; r.id = t.id; r.name = t.name; r.sound = t.sound; r.at = t.endsAt; r.since = now;
            r.loud = 0.7; r.rampSec = 0; r.ringSec = kTimerRingSec; r.snoozeMin = 1;
            startRing(r);
            timers = any = true;
        }
    if (timers) saveTimers();
    m_lastCheck = std::max(m_lastCheck, horizon);
    // Rings nobody answered
    for (int i = m_ringing.size() - 1; i >= 0; --i)
        if (i < m_ringing.size() && m_ringing[i].since + qint64(m_ringing[i].ringSec) * 1000 <= now) { endRing(m_ringing[i].key, false); any = true; }
    if (any) changed();
    else plan();
}

void Agent::plan()
{
    const qint64 now = nowMs();
    qint64 next = 0;
    auto take = [&next](qint64 t) { if (t > 0 && (next == 0 || t < next)) next = t; };
    for (const clocks::Alarm &a : std::as_const(m_alarms)) {
        const QDateTime at = nextRing(a, QDateTime::fromMSecsSinceEpoch(std::max(now, m_rang.value(a.id))));
        if (at.isValid()) take(at.toMSecsSinceEpoch());
    }
    for (const Ring &r : std::as_const(m_snoozed)) take(r.since);
    for (const Timer &t : std::as_const(m_timers)) if (t.state == QLatin1String("running")) take(t.endsAt);
    for (const Ring &r : std::as_const(m_ringing)) take(r.since + qint64(r.ringSec) * 1000);
    m_wall.arm(next > 0 ? std::max(next, now + 1) : 0);
}

void Agent::startRing(const Ring &r)
{
    for (const Ring &x : std::as_const(m_ringing)) if (x.key == r.key) return;
    m_ringing << r;
    if (!m_raised) raiseSpeakers();
    sound();
}

void Agent::endRing(const QString &key, bool answered)
{
    int i = -1;
    for (int j = 0; j < m_ringing.size(); ++j) if (m_ringing[j].key == key) i = j;
    if (i < 0) return;
    const Ring r = m_ringing.takeAt(i);
    if (r.kind == QLatin1String("timer")) {
        for (Timer &t : m_timers)
            if (t.id == r.id && t.state == QLatin1String("ringing")) { t.state = answered ? "idle" : "done"; if (answered) t.doneAt = 0; }
        saveTimers();
    }
    if (!answered) noteMissed(r.kind, r.id, r.name, r.at);
    if (m_ringing.isEmpty()) { stopSound(); restoreSpeakers(); }
    else sound();
}

void Agent::snooze(const QString &key, int minutes)
{
    for (int i = 0; i < m_ringing.size(); ++i) {
        if (m_ringing[i].key != key) continue;
        Ring r = m_ringing.takeAt(i);
        if (r.kind == QLatin1String("timer")) {   // a timer's snooze is "+1 min"
            for (Timer &t : m_timers)
                if (t.id == r.id) { t.state = "running"; t.endsAt = nowMs() + qint64(std::max(1, minutes)) * 60000; }
            saveTimers();
        } else {
            r.since = nowMs() + qint64(minutes > 0 ? minutes : r.snoozeMin) * 60000;
            ++r.snoozes;
            m_snoozed << r;
        }
        break;
    }
    if (m_ringing.isEmpty()) { stopSound(); restoreSpeakers(); }
    else sound();
}

void Agent::noteMissed(const QString &kind, const QString &id, const QString &name, qint64 at)
{
    // One note per alarm or timer, never a pile: a newer one takes the older's place
    const QString key = QStringLiteral("missed:%1:%2").arg(kind, id);
    for (int i = m_missed.size() - 1; i >= 0; --i)
        if (m_missed[i].toObject().value("key").toString() == key) m_missed.removeAt(i);
    m_missed.prepend(QJsonObject{{"key", key}, {"kind", kind}, {"id", id}, {"name", name}, {"at", double(at)}, {"noted", false}, {"when", double(nowMs())}});
    while (m_missed.size() > 20) m_missed.removeLast();
}

// ---- sound ---------------------------------------------------------------------

void Agent::sound()
{
    if (m_ringing.isEmpty()) { stopSound(); return; }
    if (m_player && m_player->state() != QProcess::NotRunning) return;   // the next pass picks up the newest ring and loudness
    playOnce();
}

void Agent::playOnce()
{
    if (m_ringing.isEmpty()) return;
    const Ring &r = m_ringing.last();
    const QString file = soundFile(r.sound);
    const QString player = QStandardPaths::findExecutable(QStringLiteral("pw-play"));
    if (file.isEmpty() || player.isEmpty()) return;
    // Soft at first, the loudest after rampSec (the sheet's "Loudness")
    const double t = double(nowMs() - r.since) / 1000.0;
    const double level = r.rampSec <= 0 ? r.loud : r.loud * (0.25 + 0.75 * std::min(1.0, t / r.rampSec));
    const double volume = std::clamp(level * level, 0.01, 1.0);   // the ear hears about the square
    if (!m_player) {
        m_player = new QProcess(this);
        m_player->setProcessChannelMode(QProcess::ForwardedErrorChannel);
        connect(m_player, &QProcess::finished, this, [this] {
            if (m_ringing.isEmpty()) return;
            // A player that ends at once (no PipeWire yet) tries again a little later, not in a tight loop
            const int wait = nowMs() - m_playFrom < 800 ? 2000 : 150;
            QTimer::singleShot(wait, this, [this] { if (!m_ringing.isEmpty() && m_player->state() == QProcess::NotRunning) playOnce(); });
        });
    }
    m_playFrom = nowMs();
    m_player->start(player, {QStringLiteral("--media-role"), QStringLiteral("Alarm"), QStringLiteral("--media-category"), QStringLiteral("Playback"),
                             QStringLiteral("--volume"), QString::number(volume, 'f', 3), file});
}

void Agent::stopSound()
{
    if (m_player && m_player->state() != QProcess::NotRunning) { m_player->terminate(); m_player->waitForFinished(500); }
}

namespace
{
// wpctl get-volume @DEFAULT_AUDIO_SINK@ → "Volume: 0.40 [MUTED]"
bool readSpeakers(double &volume, bool &muted)
{
    QProcess p;
    p.start(QStringLiteral("wpctl"), {QStringLiteral("get-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@")});
    if (!p.waitForFinished(1500) || p.exitCode() != 0) return false;
    const QString out = QString::fromUtf8(p.readAllStandardOutput());
    static const QRegularExpression re(QStringLiteral("Volume:\\s*([0-9.]+)"));
    const auto m = re.match(out);
    if (!m.hasMatch()) return false;
    volume = m.captured(1).toDouble();
    muted = out.contains(QLatin1String("MUTED"));
    return true;
}
void wpctl(const QStringList &args)
{
    QProcess p;
    p.start(QStringLiteral("wpctl"), args);
    p.waitForFinished(1500);
}
}

void Agent::raiseSpeakers()
{
    // Sound turned off or very low: the alarm turns it up for itself, then puts it back
    double vol = 0;
    bool muted = false;
    if (!readSpeakers(vol, muted)) return;
    if (!muted && vol >= 0.3) return;
    m_raised = true;
    m_oldVolume = vol;
    m_oldMuted = muted;
    if (muted) wpctl({QStringLiteral("set-mute"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), QStringLiteral("0")});
    if (vol < 0.5) wpctl({QStringLiteral("set-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), QStringLiteral("0.5")});
}

void Agent::restoreSpeakers()
{
    if (!m_raised) return;
    m_raised = false;
    wpctl({QStringLiteral("set-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), QString::number(m_oldVolume, 'f', 2)});
    if (m_oldMuted) wpctl({QStringLiteral("set-mute"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), QStringLiteral("1")});
}

void Agent::preview(const QString &sound, double loud)
{
    if (m_previewer && m_previewer->state() != QProcess::NotRunning) { m_previewer->terminate(); m_previewer->waitForFinished(300); }
    if (sound.isEmpty()) return;
    const QString file = soundFile(sound), player = QStandardPaths::findExecutable(QStringLiteral("pw-play"));
    if (file.isEmpty() || player.isEmpty()) return;
    if (!m_previewer) m_previewer = new QProcess(this);
    const double l = std::clamp(loud, 0.1, 1.0);
    m_previewer->start(player, {QStringLiteral("--media-role"), QStringLiteral("Alarm"), QStringLiteral("--volume"), QString::number(l * l, 'f', 3), file});
}

// ---- waking ----------------------------------------------------------------------

void Agent::tellWakeHelper()
{
    // What's due in the next 48 hours: alarms (with whether each wakes the
    // computer), snoozes and running timers. The helper keeps one system
    // timer a minute before the earliest that wakes, and lets the login
    // screen ring them for people who aren't logged in (the time only).
    const qint64 now = nowMs(), until = now + 48LL * 3600 * 1000;
    QJsonArray list;
    for (const clocks::Alarm &a : std::as_const(m_alarms)) {
        QDateTime at = QDateTime::fromMSecsSinceEpoch(std::max(now, m_rang.value(a.id)));
        for (int i = 0; i < 4; ++i) {
            at = nextRing(a, at);
            if (!at.isValid() || at.toMSecsSinceEpoch() > until) break;
            list << QJsonObject{{"at", at.toSecsSinceEpoch()}, {"wake", a.wake}, {"ring", a.ringMin * 60}, {"sound", zirahSounds().contains(a.sound) ? a.sound : QStringLiteral("harbour-bell")}};
        }
    }
    for (const Ring &r : std::as_const(m_snoozed))
        list << QJsonObject{{"at", r.since / 1000}, {"wake", true}, {"ring", r.ringSec}, {"sound", zirahSounds().contains(r.sound) ? r.sound : QStringLiteral("harbour-bell")}};
    for (const Timer &t : std::as_const(m_timers))
        if (t.state == QLatin1String("running") && t.endsAt <= until)
            list << QJsonObject{{"at", t.endsAt / 1000}, {"wake", true}, {"ring", kTimerRingSec}, {"sound", QStringLiteral("steel-chime")}, {"timer", true}};
    auto *s = new QLocalSocket(this);
    auto *guard = new QTimer(s);
    guard->setSingleShot(true);
    connect(guard, &QTimer::timeout, s, [this, s] {
        m_wake = {{"ok", false}, {"error", "timeout"}, {"sent", double(nowMs())}};
        s->abort(); s->deleteLater();
    });
    guard->start(4000);
    QByteArray *buf = new QByteArray;
    connect(s, &QObject::destroyed, this, [buf] { delete buf; });
    connect(s, &QLocalSocket::connected, s, [s, list] {
        s->write(QJsonDocument(QJsonObject{{"op", "set"}, {"alarms", list}}).toJson(QJsonDocument::Compact) + '\n');
    });
    connect(s, &QLocalSocket::readyRead, this, [this, s, buf, guard] {
        *buf += s->readAll();
        const int nl = buf->indexOf('\n');
        if (nl < 0) return;
        guard->stop();
        const QJsonObject a = QJsonDocument::fromJson(buf->left(nl)).object();
        const QJsonObject old = m_wake;
        m_wake = {{"ok", a.value("ok").toBool()}, {"wakeAt", a.value("wakeAt")}, {"error", a.value("error")}, {"sent", double(nowMs())},
                  {"canWake", a.value("canWake")}, {"sleepKind", a.value("sleepKind")}, {"test", a.value("test")}};
        s->disconnectFromServer();
        s->deleteLater();
        if (old.value("ok") != m_wake.value("ok") || old.value("wakeAt") != m_wake.value("wakeAt") || old.value("error") != m_wake.value("error")) {
            QJsonObject push = state();
            push.insert("push", "state");
            const QByteArray f = frame(push);
            for (const QPointer<QLocalSocket> &w : std::as_const(m_watchers)) if (w) w->write(f);
        }
    });
    connect(s, &QLocalSocket::errorOccurred, this, [this, s, guard] {
        guard->stop();
        m_wake = {{"ok", false}, {"error", "unreachable"}, {"sent", double(nowMs())}};
        s->deleteLater();
    });
    s->connectToServer(wakeSocketPath());
}
