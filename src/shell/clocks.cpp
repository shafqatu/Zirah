#include "clocks.h"

#include "clocksclient.h"
#include "notifications.h"
#include "language.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJSEngine>
#include <QProcess>
#include <QTimeZone>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace
{
ShellClocks *s_clocks = nullptr;
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }
// (as the top bar's clock: the person's choice, else their formats' language's)
QString hm(qint64 ms) { return zirah::language::clock(QDateTime::fromMSecsSinceEpoch(ms)); }

// Is the sun up at (lat, lon) at `ms`? (NOAA's short series, as the app's Sun.js)
bool isDay(double lat, double lon, qint64 ms)
{
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(ms, QTimeZone::UTC);
    const int doy = t.date().dayOfYear();
    const double hours = t.time().hour() + t.time().minute() / 60.0;
    const double g = 2 * M_PI / 365 * (doy - 1 + (hours - 12) / 24);
    const double eqt = 229.18 * (0.000075 + 0.001868 * std::cos(g) - 0.032077 * std::sin(g) - 0.014615 * std::cos(2 * g) - 0.040849 * std::sin(2 * g));
    const double dec = 0.006918 - 0.399912 * std::cos(g) + 0.070257 * std::sin(g) - 0.006758 * std::cos(2 * g) + 0.000907 * std::sin(2 * g)
                     - 0.002697 * std::cos(3 * g) + 0.00148 * std::sin(3 * g);
    const double ha = (hours * 60 + eqt + 4 * lon) / 4 - 180;
    const double r = M_PI / 180;
    const double cosZ = std::sin(lat * r) * std::sin(dec) + std::cos(lat * r) * std::cos(dec) * std::cos(ha * r);
    return cosZ > std::cos(90.833 * r);
}
}   // namespace

ShellClocks::ShellClocks(QObject *parent) : QObject(parent)
{
    s_clocks = this;
    m_client = new ClocksClient(this);
    connect(m_client, &ClocksClient::connectedChanged, this, &ShellClocks::changed);
    connect(m_client, &ClocksClient::stateChanged, this, &ShellClocks::onState);
    // Lid and sleep: looked at every 5 s near an alarm, every 30 s otherwise,
    // and at once after the computer wakes (logind's PrepareForSleep(false))
    m_holdCheck.setInterval(30 * 1000);
    connect(&m_holdCheck, &QTimer::timeout, this, &ShellClocks::checkHold);
    m_holdCheck.start();
    QDBusConnection::systemBus().connect(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                         QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("PrepareForSleep"),
                                         this, SLOT(checkHold()));
    // Pictures (ZIRAH_SHELL_PICTURE): a made-up state from a file, in the agent's shape
    if (const QString f = qEnvironmentVariable("ZIRAH_SHELL_CLOCKS_SAMPLE"); !f.isEmpty()) {
        QFile in(f);
        if (in.open(QIODevice::ReadOnly)) m_client->useSample(QJsonDocument::fromJson(in.readAll()).object().toVariantMap());
    }
    // The pill and the panel count down
    // (and only then: without a timer or an alarm ringing nothing ticks)
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &ShellClocks::changed);
    auto follow = [this] {
        const bool counts = !pill().isEmpty() || !alarmRing().isEmpty() || !timerRings().isEmpty();
        if (counts != m_tick.isActive()) { if (counts) m_tick.start(); else m_tick.stop(); }
    };
    connect(this, &ShellClocks::changed, this, follow);
    follow();
}

ShellClocks *ShellClocks::instance() { return s_clocks; }
ShellClocks *ShellClocks::create(QQmlEngine *, QJSEngine *)
{
    if (!s_clocks) new ShellClocks;
    QJSEngine::setObjectOwnership(s_clocks, QJSEngine::CppOwnership);
    return s_clocks;
}

void ShellClocks::useSample(const QVariantMap &state) { m_client->useSample(state); }
void ShellClocks::ask(const QString &op, const QJsonObject &args, const std::function<void(const QJsonObject &)> &answer) { m_client->ask(op, args, answer); }
bool ShellClocks::connected() const { return m_client->connected(); }
QVariantMap ShellClocks::state() const { return m_client->state(); }

void ShellClocks::onState()
{
    noteMissed();
    checkHold();
    emit changed();
}

QVariantMap ShellClocks::alarmRing() const
{
    const QVariantList r = state().value("ringing").toList();
    for (int i = r.size() - 1; i >= 0; --i)
        if (r[i].toMap().value("kind") == QLatin1String("alarm")) return r[i].toMap();
    return {};
}

QVariantList ShellClocks::timerRings() const
{
    QVariantList out;
    for (const QVariant &v : state().value("ringing").toList())
        if (v.toMap().value("kind") == QLatin1String("timer")) {
            QVariantMap m = v.toMap();
            for (const QVariant &t : state().value("timers").toList())
                if (t.toMap().value("id") == m.value("id")) m.insert("seconds", t.toMap().value("seconds"));
            out << m;
        }
    return out;
}

QVariantMap ShellClocks::pill() const
{
    // The timer that ends first (a ringing one first of all), else a running stopwatch
    const qint64 now = nowMs();
    QVariantMap best;
    qint64 bestLeft = 0;
    for (const QVariant &v : state().value("timers").toList()) {
        const QVariantMap t = v.toMap();
        const QString st = t.value("state").toString();
        if (st != QLatin1String("running") && st != QLatin1String("paused") && st != QLatin1String("ringing")) continue;
        const qint64 left = st == QLatin1String("running") ? std::max<qint64>(0, qint64(t.value("endsAt").toDouble()) - now)
                          : st == QLatin1String("paused") ? qint64(t.value("left").toDouble()) : -1;
        if (best.isEmpty() || left < bestLeft) {
            best = {{"kind", "timer"}, {"id", t.value("id")}, {"name", t.value("name")}, {"endsAt", t.value("endsAt")}, {"left", double(std::max<qint64>(0, left))},
                    {"seconds", t.value("seconds")}, {"paused", st == QLatin1String("paused")}, {"ringing", st == QLatin1String("ringing")}};
            bestLeft = left;
        }
    }
    if (!best.isEmpty()) return best;
    const QVariantMap sw = state().value("stopwatch").toMap();
    if (sw.value("state") == QLatin1String("running"))
        return {{"kind", "stopwatch"}, {"name", tr("Stopwatch")}, {"base", sw.value("base")}, {"runFrom", sw.value("runFrom")}};
    return {};
}

QVariantMap ShellClocks::nextAlarm() const
{
    const QVariantMap n = state().value("next").toMap();
    const qint64 at = qint64(n.value("at").toDouble());
    if (at <= 0 || at - nowMs() > 24LL * 3600 * 1000) return {};
    return n;
}

QVariantMap ShellClocks::shutdownAlarm() const
{
    // An alarm within the next day, or a running timer: either can't ring while the computer is off
    QVariantMap n = nextAlarm();
    for (const QVariant &v : state().value("timers").toList()) {
        const QVariantMap t = v.toMap();
        if (t.value("state") != QLatin1String("running")) continue;
        if (n.isEmpty() || t.value("endsAt").toDouble() < n.value("at").toDouble())
            n = {{"name", t.value("name")}, {"at", t.value("endsAt")}, {"timer", true}};
    }
    return n;
}

QVariantList ShellClocks::panelWorld() const
{
    QVariantList out;
    for (const QVariant &v : state().value("world").toList()) {
        const QVariantMap p = v.toMap();
        if (p.value("panel") == false) continue;
        QVariantMap z = zoneNow(p.value("tz").toString(), p.value("lat").toDouble(), p.value("lon").toDouble());
        z.insert("name", p.value("name"));
        out << z;
        if (out.size() >= 3) break;
    }
    return out;
}

QVariantMap ShellClocks::zoneNow(const QString &tz, double lat, double lon) const
{
    const qint64 now = nowMs();
    const QDateTime at = QDateTime::fromMSecsSinceEpoch(now);
    const QTimeZone z(tz.toUtf8());
    const QDateTime there = z.isValid() ? at.toTimeZone(z) : at;
    const QDateTime local = at.toLocalTime();
    return {{"hm", zirah::language::date(there, zirah::language::clockFormat())}, {"hour", there.time().hour()}, {"minute", there.time().minute()},
            {"dayDiff", int(local.date().daysTo(there.date()))}, {"rel", there.offsetFromUtc() - local.offsetFromUtc()},
            {"day", isDay(lat, lon, now)}};
}

// ---- asking the agent ------------------------------------------------------------

void ShellClocks::snooze(const QString &key, int minutes) { m_client->send("snooze", {{"key", key}, {"minutes", minutes}}); }
void ShellClocks::stop(const QString &key) { m_client->send("stop", {{"key", key}}); }
void ShellClocks::timer(const QString &id, const QString &action, int seconds) { m_client->send("timer", {{"timerId", id}, {"action", action}, {"seconds", seconds}}); }
void ShellClocks::stopwatch(const QString &action) { m_client->send("stopwatch", {{"action", action}}); }

void ShellClocks::openClocks(const QString &page)
{
    QStringList args;
    if (!page.isEmpty()) args << QStringLiteral("--page") << page;
    QProcess::startDetached(QStringLiteral("zirah-clocks"), args);
}

// ---- notes ---------------------------------------------------------------------------

void ShellClocks::noteMissed()
{
    NotificationServer *n = NotificationServer::instance();
    if (!n) return;
    QVariantList keys;
    for (const QVariant &v : state().value("missed").toList()) {
        const QVariantMap m = v.toMap();
        const QString key = m.value("key").toString();
        if (m.value("noted").toBool() || m_noted.contains(key + QString::number(m.value("at").toLongLong()))) continue;
        m_noted.insert(key + QString::number(m.value("at").toLongLong()));
        keys << key;
        const bool timer = m.value("kind") == QLatin1String("timer");
        const qint64 at = qint64(m.value("at").toDouble());
        const QString name = m.value("name").toString();
        // While the screen is shared, the note doesn't say what the alarm is
        const bool hide = n->quietReason() == QLatin1String("sharing");
        const QString summary = timer ? tr("Timer done: %1").arg(hide ? tr("a timer") : name)
                                      : (name.isEmpty() || hide ? tr("Missed alarm at %1").arg(hm(at)) : tr("Missed alarm: %1").arg(name));
        const QString body = timer ? tr("It ended at %1 and rang for a minute while nobody answered.").arg(hm(at))
                                   : tr("Rang at %1 while nobody answered.").arg(hm(at));
        n->notify(tr("Zirah Clocks"), 0, QStringLiteral("org.zirah.Clocks"), summary, body, {QStringLiteral("default"), tr("Open Clocks")},
                  {{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.Clocks")}, {QStringLiteral("category"), QStringLiteral("x-zirah.missed")}}, 0);
    }
    if (!keys.isEmpty()) m_client->send("noted", {{"keys", keys}});
}

// ---- the lid and sleep ---------------------------------------------------------------

void ShellClocks::checkHold()
{
    if (!qEnvironmentVariableIsEmpty("ZIRAH_SHELL_CLOCKS_SAMPLE")) return;   // pictures hold nothing
    const qint64 now = nowMs();
    qint64 soon = 0;
    auto take = [&soon](qint64 t) { if (t > 0 && (soon == 0 || t < soon)) soon = t; };
    take(qint64(state().value("next").toMap().value("at").toDouble()));
    for (const QVariant &v : state().value("timers").toList())
        if (v.toMap().value("state") == QLatin1String("running")) take(qint64(v.toMap().value("endsAt").toDouble()));
    // The battery won't last until the next alarm: one note, then quiet
    const QVariantMap nextAlarm = state().value("next").toMap();
    if (const qint64 at = qint64(nextAlarm.value("at").toDouble()); at > now && at - now < 14LL * 3600 * 1000 && at != m_batteryNoted)
        batteryNote(at, nextAlarm.value("name").toString());
    const bool ringing = !state().value("ringing").toList().isEmpty();
    // From 90 seconds before (the wake timer goes off 60 seconds before) until it stops ringing
    const bool want = ringing || (soon > 0 && soon - now <= 90 * 1000 && soon - now > -5000);
    m_holdCheck.setInterval(soon > 0 && soon - now < 5 * 60 * 1000 ? 5000 : 30000);
    if (want && !m_hold.isValid()) {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                                        QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Inhibit"));
        m << QStringLiteral("handle-lid-switch:sleep") << tr("Zirah Clocks") << tr("An alarm is about to ring or ringing") << QStringLiteral("block");
        const QDBusReply<QDBusUnixFileDescriptor> r = QDBusConnection::systemBus().call(m, QDBus::Block, 3000);
        if (r.isValid() && r.value().isValid()) { m_hold = r.value(); emit changed(); }
    } else if (!want && m_hold.isValid()) {
        // Let go: with the lid still closed logind puts it back to sleep (after its 30 s hold-off)
        m_hold = QDBusUnixFileDescriptor();
        emit changed();
    }
}

// On battery and low: asleep, a computer uses about 1% an hour (more on some),
// and a flat one can't ring. Below 5% plus 1% for each hour until the alarm,
// one note says plug it in.
void ShellClocks::batteryNote(qint64 alarmAt, const QString &name)
{
    const QDir d(QStringLiteral("/sys/class/power_supply"));
    for (const QString &e : d.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        auto read = [&](const char *f) { QFile x(d.filePath(e) + QLatin1Char('/') + QLatin1String(f)); return x.open(QIODevice::ReadOnly) ? QString::fromLatin1(x.readAll()).trimmed() : QString(); };
        if (read("type") != QLatin1String("Battery")) continue;
        const QString status = read("status");
        const int pct = read("capacity").toInt();
        if (status == QLatin1String("Charging") || status == QLatin1String("Full")) return;
        const int hours = int((alarmAt - nowMs()) / 3600000) + 1;
        if (pct >= 5 + hours) return;
        NotificationServer *n = NotificationServer::instance();
        if (!n) return;
        m_batteryNoted = alarmAt;
        n->notify(tr("Zirah Clocks"), 0, QStringLiteral("org.zirah.Clocks"), tr("Plug in for your %1 alarm").arg(hm(alarmAt)),
                  tr("The battery is at %1%. Asleep until %2%3, it may run flat before the alarm, and a flat computer can’t ring.")
                      .arg(pct).arg(hm(alarmAt)).arg(name.isEmpty() ? QString() : QStringLiteral(" (") + name + QLatin1Char(')')),
                  {}, {{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.Clocks")}, {QStringLiteral("urgency"), 2}}, 0);
        return;
    }
}
