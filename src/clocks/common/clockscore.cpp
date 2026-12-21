#include "clockscore.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QTimeZone>

#include <algorithm>

namespace clocks
{
Alarm Alarm::fromJson(const QJsonObject &o)
{
    Alarm a;
    a.id = o.value("id").toString();
    a.hour = std::clamp(o.value("hour").toInt(7), 0, 23);
    a.minute = std::clamp(o.value("minute").toInt(0), 0, 59);
    for (const QJsonValue &d : o.value("days").toArray())
        if (const int n = d.toInt(); n >= 1 && n <= 7 && !a.days.contains(n)) a.days << n;
    std::sort(a.days.begin(), a.days.end());
    a.date = o.value("date").toString();
    a.name = o.value("name").toString().left(80);
    a.sound = o.value("sound").toString(QStringLiteral("harbour-bell")).left(4096);
    a.loud = std::clamp(o.value("loud").toDouble(0.8), 0.1, 1.0);
    a.rampSec = std::clamp(o.value("rampSec").toInt(30), 0, 120);
    a.snoozeMin = std::clamp(o.value("snoozeMin").toInt(9), 1, 30);
    a.ringMin = std::clamp(o.value("ringMin").toInt(10), 1, 30);
    a.wake = o.value("wake").toBool(true);
    a.on = o.value("on").toBool(true);
    a.skip = o.value("skip").toString();
    return a;
}

QJsonObject Alarm::toJson() const
{
    QJsonArray d;
    for (int n : days) d << n;
    return {{"id", id}, {"hour", hour}, {"minute", minute}, {"days", d}, {"date", date}, {"name", name}, {"sound", sound},
            {"loud", loud}, {"rampSec", rampSec}, {"snoozeMin", snoozeMin}, {"ringMin", ringMin}, {"wake", wake}, {"on", on}, {"skip", skip}};
}

QDateTime atLocal(const QDate &day, int h, int m)
{
    using R = QDateTime::TransitionResolution;
    const QTime t(h, m);
    const QDateTime exact(day, t, QTimeZone::LocalTime, R::Reject);
    if (exact.isValid()) return exact;
    // In a transition: a repeated hour (both readings keep the clock time) rings at its first
    const QDateTime before(day, t, QTimeZone::LocalTime, R::PreferBefore), after(day, t, QTimeZone::LocalTime, R::PreferAfter);
    if (before.isValid() && after.isValid() && before.time() == t && after.time() == t) return std::min(before, after);
    // A skipped time (summer time starts): the first minute after the gap
    for (int i = 1; i <= 180; ++i) {
        const QDateTime next(day, t.addSecs(60 * i), QTimeZone::LocalTime, R::Reject);
        if (next.isValid() && next.date() == day) return next;
    }
    return QDateTime(day, t, QTimeZone::LocalTime);
}

QDateTime nextRing(const Alarm &a, const QDateTime &after)
{
    if (!a.on) return {};
    const QDateTime local = after.toLocalTime();
    if (a.once()) {
        const QDate d = QDate::fromString(a.date, Qt::ISODate);
        if (!d.isValid()) return {};
        const QDateTime at = atLocal(d, a.hour, a.minute);
        return at > after ? at : QDateTime();
    }
    const QDate skip = QDate::fromString(a.skip, Qt::ISODate);
    for (int i = 0; i <= 8; ++i) {
        const QDate d = local.date().addDays(i);
        if (!a.days.contains(d.dayOfWeek()) || d == skip) continue;
        const QDateTime at = atLocal(d, a.hour, a.minute);
        if (at > after) return at;
    }
    return {};
}

QString onceDate(int h, int m, const QDateTime &now)
{
    const QDate today = now.toLocalTime().date();
    return (atLocal(today, h, m) > now ? today : today.addDays(1)).toString(Qt::ISODate);
}

QString daysWords(const QList<int> &days)
{
    const auto tr = [](const char *s) { return QCoreApplication::translate("clocks", s); };
    if (days.isEmpty()) return tr("Once");
    if (days.size() == 7) return tr("Every day");
    if (days == QList<int>{1, 2, 3, 4, 5}) return tr("Weekdays");
    if (days == QList<int>{6, 7}) return tr("Weekends");
    static const char *names[] = {"", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    QStringList w;
    for (int d : days) w << tr(names[d]);
    if (w.size() == 1) return w.first();
    const QString last = w.takeLast();
    return w.join(QStringLiteral(", ")) + tr(" and ") + last;
}

QStringList zirahSounds()
{
    return {QStringLiteral("harbour-bell"), QStringLiteral("steel-chime"), QStringLiteral("beacon"), QStringLiteral("soft-rise"), QStringLiteral("classic-bell")};
}

QString soundName(const QString &sound)
{
    const auto tr = [](const char *s) { return QCoreApplication::translate("clocks", s); };
    if (sound == QLatin1String("harbour-bell")) return tr("Harbour bell");
    if (sound == QLatin1String("steel-chime")) return tr("Steel chime");
    if (sound == QLatin1String("beacon")) return tr("Beacon");
    if (sound == QLatin1String("soft-rise")) return tr("Soft rise");
    if (sound == QLatin1String("classic-bell")) return tr("Classic bell");
    if (sound == QLatin1String("freedesktop")) return tr("Alarm clock (freedesktop)");
    if (sound.startsWith(QLatin1String("file:"))) return QFileInfo(sound.mid(5)).completeBaseName();
    return tr("Harbour bell");
}

QString soundFile(const QString &sound)
{
    const QString dir = qEnvironmentVariable("ZIRAH_CLOCKS_SOUNDS", QStringLiteral("/usr/share/sounds/zirah/alarms"));
    QString f;
    if (zirahSounds().contains(sound)) f = dir + QLatin1Char('/') + sound + QStringLiteral(".oga");
    else if (sound == QLatin1String("freedesktop")) f = QStringLiteral("/usr/share/sounds/freedesktop/stereo/alarm-clock-elapsed.oga");
    else if (sound.startsWith(QLatin1String("file:"))) f = sound.mid(5);
    if (f.isEmpty() || !QFileInfo(f).isFile()) f = dir + QStringLiteral("/harbour-bell.oga");   // the default when a song is gone
    return QFileInfo(f).isFile() ? f : QString();
}
}   // namespace clocks
