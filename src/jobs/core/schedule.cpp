#include "schedule.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>
#include <QVariantMap>

#include <algorithm>
#include <functional>

namespace jobs
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("jobs::Schedule", s); }

QList<int> tidy(QList<int> v, int lo, int hi)
{
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    v.erase(std::remove_if(v.begin(), v.end(), [lo, hi](int x) { return x < lo || x > hi; }), v.end());
    if (v.size() == hi - lo + 1) v.clear();   // every value: the same as any
    return v;
}

QList<int> range(int a, int b, int step = 1)
{
    QList<int> v;
    for (int i = a; i <= b; i += std::max(1, step)) v << i;
    return v;
}

// An evenly spaced set that runs on to the end of its field: (first, step)
bool progression(const QList<int> &v, int hi, int *first, int *step)
{
    if (v.size() < 2) return false;
    const int st = v[1] - v[0];
    if (st < 2) return false;
    // Two values read better as a list ("9,17"), unless they halve the field ("*/30")
    if (v.size() == 2 && !(v[0] == 0 && 2 * st == hi + 1)) return false;
    for (int i = 2; i < v.size(); ++i)
        if (v[i] - v[i - 1] != st) return false;
    if (v.last() + st <= hi) return false;
    *first = v.first();
    *step = st;
    return true;
}

// Runs of three or more neighbours as a..b, the rest one by one
QString runs(const QList<int> &v, const QString &dots, const std::function<QString(int)> &fmt)
{
    QStringList out;
    for (int i = 0; i < v.size();) {
        int j = i;
        while (j + 1 < v.size() && v[j + 1] == v[j] + 1) ++j;
        if (j - i >= 2) out << fmt(v[i]) + dots + fmt(v[j]);
        else for (int k = i; k <= j; ++k) out << fmt(v[k]);
        i = j + 1;
    }
    return out.join(QLatin1Char(','));
}

const char *const kDayShort[] = {"", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};

QString two(int v) { return QStringLiteral("%1").arg(v, 2, 10, QLatin1Char('0')); }

// ---------------------------------------------------------------- cron text
int cronValue(const QString &s, const QHash<QString, int> &names, bool *ok)
{
    if (names.contains(s)) { *ok = true; return names.value(s); }
    return s.toInt(ok);
}

QList<int> cronField(const QString &field, int lo, int hi, const QHash<QString, int> &names, QString *err)
{
    QList<int> out;
    for (const QString &item : field.split(QLatin1Char(','))) {
        QString part = item;
        int step = 1;
        if (const int slash = part.indexOf(QLatin1Char('/')); slash >= 0) {
            bool ok = false;
            step = part.mid(slash + 1).toInt(&ok);
            if (!ok || step < 1) { *err = tr("“%1” has a step that isn’t a number.").arg(item); return {}; }
            part = part.left(slash);
        }
        int a = lo, b = hi;
        if (part == QLatin1String("*")) {
        } else if (const int dash = part.indexOf(QLatin1Char('-')); dash > 0) {
            bool ok1 = false, ok2 = false;
            a = cronValue(part.left(dash), names, &ok1);
            b = cronValue(part.mid(dash + 1), names, &ok2);
            if (!ok1 || !ok2) { *err = tr("“%1” isn’t a range cron knows.").arg(item); return {}; }
        } else {
            bool ok = false;
            a = cronValue(part, names, &ok);
            if (!ok) { *err = tr("“%1” isn’t a value cron knows.").arg(item); return {}; }
            b = (item.contains(QLatin1Char('/'))) ? hi : a;   // "5/15" means from 5 on
        }
        if (a < lo || b > hi || a > b) { *err = tr("“%1” is outside %2 to %3.").arg(item).arg(lo).arg(hi); return {}; }
        out << range(a, b, step);
    }
    return out;
}

// ----------------------------------------------------------- calendar text
QList<int> calField(const QString &field, int lo, int hi, const QHash<QString, int> &names, bool *ok)
{
    *ok = true;
    if (field == QLatin1String("*")) return {};
    QList<int> out;
    for (const QString &item : field.split(QLatin1Char(','))) {
        QString part = item;
        int step = 1;
        bool open = false;
        if (const int slash = part.indexOf(QLatin1Char('/')); slash >= 0) {
            step = part.mid(slash + 1).toInt(ok);
            if (!*ok || step < 1) { *ok = false; return {}; }
            part = part.left(slash);
            open = true;
        }
        int a, b;
        bool ok1 = true, ok2 = true;
        if (const int dots = part.indexOf(QLatin1String("..")); dots > 0) {
            a = cronValue(part.left(dots), names, &ok1);
            b = cronValue(part.mid(dots + 2), names, &ok2);
        } else if (part == QLatin1String("*")) {
            a = lo; b = hi;
        } else {
            a = cronValue(part, names, &ok1);
            b = open ? hi : a;
        }
        if (!ok1 || !ok2 || a < lo || b > hi || a > b) { *ok = false; return {}; }
        out << range(a, b, step);
    }
    return out;
}

const QHash<QString, int> &dayNames()
{
    static const QHash<QString, int> h{{"mon", 1}, {"tue", 2}, {"wed", 3}, {"thu", 4}, {"fri", 5}, {"sat", 6}, {"sun", 7},
                                       {"monday", 1}, {"tuesday", 2}, {"wednesday", 3}, {"thursday", 4}, {"friday", 5}, {"saturday", 6}, {"sunday", 7}};
    return h;
}
const QHash<QString, int> &monthNames()
{
    static const QHash<QString, int> h{{"jan", 1}, {"feb", 2}, {"mar", 3}, {"apr", 4}, {"may", 5}, {"jun", 6}, {"jul", 7}, {"aug", 8}, {"sep", 9}, {"oct", 10}, {"nov", 11}, {"dec", 12},
                                       {"january", 1}, {"february", 2}, {"march", 3}, {"april", 4}, {"june", 6}, {"july", 7}, {"august", 8}, {"september", 9}, {"sept", 9},
                                       {"october", 10}, {"november", 11}, {"december", 12}};
    return h;
}

bool calendarLine(const QString &line, Schedule *s)
{
    const QString t = line.trimmed().toLower();
    static const QHash<QString, QString> shorthand{{"minutely", "*-*-* *:*:00"}, {"hourly", "*-*-* *:00:00"}, {"daily", "*-*-* 00:00:00"},
                                                   {"weekly", "mon *-*-* 00:00:00"}, {"monthly", "*-*-01 00:00:00"}, {"yearly", "*-01-01 00:00:00"},
                                                   {"annually", "*-01-01 00:00:00"}};
    const QString expr = shorthand.value(t, t);
    QStringList tok = expr.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (tok.isEmpty() || tok.size() > 3) return false;
    Schedule out;
    bool ok = true;
    if (tok.first().contains(QRegularExpression(QStringLiteral("^[a-z]")))) {
        out.weekdays = tidy(calField(tok.takeFirst(), 1, 7, dayNames(), &ok), 1, 7);
        if (!ok) return false;
    }
    QString date = QStringLiteral("*-*-*"), time = QStringLiteral("00:00:00");
    for (const QString &x : tok) {
        if (x.contains(QLatin1Char(':'))) time = x;
        else if (x.contains(QLatin1Char('-'))) date = x;
        else return false;
    }
    QStringList dp = date.split(QLatin1Char('-'));
    if (dp.size() == 2) dp.prepend(QStringLiteral("*"));
    if (dp.size() != 3 || dp[0] != QLatin1String("*") || dp[2].contains(QLatin1Char('~'))) return false;
    out.months = tidy(calField(dp[1], 1, 12, monthNames(), &ok), 1, 12);
    if (!ok) return false;
    out.days = tidy(calField(dp[2], 1, 31, {}, &ok), 1, 31);
    if (!ok) return false;
    const QStringList tp = time.split(QLatin1Char(':'));
    if (tp.size() < 2 || tp.size() > 3) return false;
    if (tp.size() == 3 && tp[2] != QLatin1String("00") && tp[2] != QLatin1String("0")) return false;
    out.hours = tidy(calField(tp[0], 0, 23, {}, &ok), 0, 23);
    if (!ok) return false;
    out.minutes = tidy(calField(tp[1], 0, 59, {}, &ok), 0, 59);
    if (!ok) return false;
    out.bothDays = !out.days.isEmpty() && !out.weekdays.isEmpty();
    *s = out;
    return true;
}

// ---------------------------------------------------------------- words
QString join(const QStringList &l)
{
    if (l.isEmpty()) return {};
    if (l.size() == 1) return l.first();
    return QStringList(l.mid(0, l.size() - 1)).join(QStringLiteral(", ")) + tr(" and ") + l.last();
}

QString ordinal(int n)
{
    const int t = n % 100;
    if (t >= 11 && t <= 13) return tr("%1th").arg(n);
    switch (n % 10) {
    case 1: return tr("%1st").arg(n);
    case 2: return tr("%1nd").arg(n);
    case 3: return tr("%1rd").arg(n);
    default: return tr("%1th").arg(n);
    }
}

QString monthName(int m)
{
    static const char *const n[] = {"", "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    return m >= 1 && m <= 12 ? tr(n[m]) : QString();
}

QString weekdaysPhrase(const QList<int> &w)   // "every weekday", "every Monday", "Monday to Thursday"
{
    if (w == range(1, 5)) return tr("every weekday");
    if (w == QList<int>{6, 7}) return tr("every Saturday and Sunday");
    if (w.size() == 1) return tr("every %1").arg(weekdayName(w.first()));
    bool run = true;
    for (int i = 1; i < w.size(); ++i) run = run && w[i] == w[i - 1] + 1;
    if (run && w.size() >= 3) return tr("%1 to %2").arg(weekdayName(w.first()), weekdayName(w.last()));
    QStringList names;
    for (int d : w) names << weekdayName(d);
    return tr("every %1").arg(join(names));
}

QString daysPhrase(const QList<int> &days, const QList<int> &months)   // "on the 1st of every month"
{
    QStringList ds;
    for (int d : days) ds << tr("the %1").arg(ordinal(d));
    if (days.isEmpty()) {
        QStringList ms;
        for (int m : months) ms << monthName(m);
        return tr("every day in %1").arg(join(ms));
    }
    if (months.isEmpty()) return tr("on %1 of every month").arg(join(ds));
    QStringList ms;
    for (int m : months) ms << monthName(m);
    return tr("on %1 of %2").arg(join(ds), join(ms));
}

struct Interval
{
    int every = 0;     // 0: not an interval
    bool minutes = true;
};

}   // namespace

// =====================================================================

bool Schedule::operator==(const Schedule &o) const
{
    return kind == o.kind && minutes == o.minutes && hours == o.hours && days == o.days && months == o.months && weekdays == o.weekdays
        && bothDays == o.bothDays && raw == o.raw;
}

QString timeText(int hour, int minute) { return QStringLiteral("%1:%2").arg(hour).arg(two(minute)); }

QString weekdayName(int weekday)
{
    static const char *const n[] = {"", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
    return weekday >= 1 && weekday <= 7 ? tr(n[weekday]) : QString();
}

// ------------------------------------------------------------------ cron
Parsed parseCron(const QString &text)
{
    Parsed p;
    const QString t = text.simplified().toLower();
    if (t.isEmpty()) { p.error = tr("Type five cron fields, for example “0 9 * * 1-5”."); return p; }
    Schedule s;
    if (t.startsWith(QLatin1Char('@'))) {
        if (t == QLatin1String("@reboot")) s.kind = Schedule::Startup;
        else if (t == QLatin1String("@hourly")) s.minutes = {0};
        else if (t == QLatin1String("@daily") || t == QLatin1String("@midnight")) { s.minutes = {0}; s.hours = {0}; }
        else if (t == QLatin1String("@weekly")) { s.minutes = {0}; s.hours = {0}; s.weekdays = {7}; }
        else if (t == QLatin1String("@monthly")) { s.minutes = {0}; s.hours = {0}; s.days = {1}; }
        else if (t == QLatin1String("@yearly") || t == QLatin1String("@annually")) { s.minutes = {0}; s.hours = {0}; s.days = {1}; s.months = {1}; }
        else { p.error = tr("Cron doesn’t know “%1”. Try @hourly, @daily, @weekly, @monthly, @yearly or @reboot.").arg(text.trimmed()); return p; }
        p.ok = true;
        p.schedule = s;
        if (s.kind == Schedule::Startup) p.note = tr("Runs once Zirah starts your jobs: at start-up, or when you log in if they don’t run while you’re logged out.");
        return p;
    }
    const QStringList f = t.split(QLatin1Char(' '));
    if (f.size() != 5) {
        p.error = tr("Cron text has five parts: minute, hour, day of the month, month and weekday. This has %1.").arg(f.size());
        return p;
    }
    static const QHash<QString, int> dows{{"sun", 0}, {"mon", 1}, {"tue", 2}, {"wed", 3}, {"thu", 4}, {"fri", 5}, {"sat", 6}};
    QString err;
    const QList<int> m = cronField(f[0], 0, 59, {}, &err);
    if (!err.isEmpty()) { p.error = tr("Minute: %1").arg(err); return p; }
    const QList<int> h = cronField(f[1], 0, 23, {}, &err);
    if (!err.isEmpty()) { p.error = tr("Hour: %1").arg(err); return p; }
    const QList<int> d = cronField(f[2], 1, 31, {}, &err);
    if (!err.isEmpty()) { p.error = tr("Day: %1").arg(err); return p; }
    const QList<int> mo = cronField(f[3], 1, 12, monthNames(), &err);
    if (!err.isEmpty()) { p.error = tr("Month: %1").arg(err); return p; }
    QList<int> w = cronField(f[4], 0, 7, dows, &err);
    if (!err.isEmpty()) { p.error = tr("Weekday: %1").arg(err); return p; }
    for (int &x : w) if (x == 0) x = 7;
    s.minutes = tidy(m, 0, 59);
    s.hours = tidy(h, 0, 23);
    s.days = tidy(d, 1, 31);
    s.months = tidy(mo, 1, 12);
    s.weekdays = tidy(w, 1, 7);
    // cron's rule: with both day fields restricted, either day will do; a
    // field written with a leading * (like */2) counts as unrestricted, so
    // then both must match
    const bool dayStar = f[2].startsWith(QLatin1Char('*')), dowStar = f[4].startsWith(QLatin1Char('*'));
    s.bothDays = !s.days.isEmpty() && !s.weekdays.isEmpty() && (dayStar || dowStar);
    p.ok = true;
    p.schedule = s;
    if (s.eitherDay()) {
        QStringList ds;
        for (int x : s.days) ds << tr("the %1").arg(ordinal(x));
        p.note = tr("A day of the month and a weekday together mean either one: cron runs this on %1, and also %2.").arg(join(ds), weekdaysPhrase(s.weekdays));
    }
    return p;
}

Parsed parseCronLine(const QString &line, QString *command)
{
    const QString t = line.trimmed();
    Parsed p;
    if (t.startsWith(QLatin1Char('@'))) {
        const int sp = t.indexOf(QRegularExpression(QStringLiteral("\\s")));
        if (sp < 0) { p.error = tr("There’s no command after “%1”.").arg(t); return p; }
        p = parseCron(t.left(sp));
        if (command) *command = t.mid(sp).trimmed();
        return p;
    }
    static const QRegularExpression five(QStringLiteral("^(\\S+)\\s+(\\S+)\\s+(\\S+)\\s+(\\S+)\\s+(\\S+)\\s+(.+)$"));
    const auto m = five.match(t);
    if (!m.hasMatch()) { p.error = tr("A crontab line is five fields and then the command."); return p; }
    p = parseCron(QStringList{m.captured(1), m.captured(2), m.captured(3), m.captured(4), m.captured(5)}.join(QLatin1Char(' ')));
    if (command) {
        // cron's % means a new line (the rest goes to the command's input); kept as it is
        *command = m.captured(6).trimmed();
    }
    return p;
}

QString toCron(const Schedule &s)
{
    if (s.kind == Schedule::Startup) return QStringLiteral("@reboot");
    if (s.kind != Schedule::Calendar || s.isRaw()) return {};
    if (s.bothDays) return {};
    auto field = [](const QList<int> &v, int lo, int hi) -> QString {
        if (v.isEmpty()) return QStringLiteral("*");
        int first = 0, step = 0;
        if (lo == 0 && progression(v, hi, &first, &step)) return first == lo ? QStringLiteral("*/%1").arg(step) : QStringLiteral("%1-%2/%3").arg(first).arg(hi).arg(step);
        return runs(v, QStringLiteral("-"), [](int x) { return QString::number(x); });
    };
    QString dow = QStringLiteral("*");
    if (!s.weekdays.isEmpty()) {
        if (s.weekdays == QList<int>{7}) dow = QStringLiteral("0");
        else dow = runs(s.weekdays, QStringLiteral("-"), [](int x) { return QString::number(x); });
    }
    return QStringList{field(s.minutes, 0, 59), field(s.hours, 0, 23), field(s.days, 1, 31), field(s.months, 1, 12), dow}.join(QLatin1Char(' '));
}

// -------------------------------------------------------------- calendar
QStringList toCalendar(const Schedule &s)
{
    if (s.kind != Schedule::Calendar) return {};
    if (s.isRaw()) return s.raw;
    auto field = [](const QList<int> &v, int hi) -> QString {
        if (v.isEmpty()) return QStringLiteral("*");
        int first = 0, step = 0;
        if ((hi == 59 || hi == 23) && progression(v, hi, &first, &step)) return QStringLiteral("%1/%2").arg(two(first)).arg(step);
        return runs(v, QStringLiteral(".."), [](int x) { return two(x); });
    };
    const QString time = field(s.hours, 23) + QLatin1Char(':') + field(s.minutes, 59) + QStringLiteral(":00");
    const QString months = field(s.months, 12);
    auto date = [&](bool withDays) { return QStringLiteral("*-") + months + QLatin1Char('-') + (withDays ? field(s.days, 31) : QStringLiteral("*")); };
    const QString dow = runs(s.weekdays, QStringLiteral(".."), [](int x) { return QString::fromLatin1(kDayShort[x]); });
    if (s.eitherDay()) return {date(true) + QLatin1Char(' ') + time, dow + QLatin1Char(' ') + date(false) + QLatin1Char(' ') + time};
    return {(s.weekdays.isEmpty() ? QString() : dow + QLatin1Char(' ')) + date(true) + QLatin1Char(' ') + time};
}

Parsed parseCalendar(const QString &text)
{
    Parsed p;
    QStringList lines;
    for (const QString &l : text.split(QRegularExpression(QStringLiteral("[\\n;]")), Qt::SkipEmptyParts))
        if (!l.trimmed().isEmpty()) lines << l.trimmed();
    if (lines.isEmpty()) { p.error = tr("Type a systemd calendar, for example “Mon..Fri *-*-* 09:00:00”."); return p; }
    QList<Schedule> got;
    for (const QString &l : lines) {
        Schedule s;
        if (!calendarLine(l, &s)) { got.clear(); break; }
        got << s;
    }
    if (got.size() == 1) {
        p.ok = true;
        p.schedule = got.first();
        return p;
    }
    if (got.size() == 2) {
        // The two lines cron's "either day" makes: same times and months, one with days, one with weekdays
        Schedule a = got[0], b = got[1];
        if (!a.days.isEmpty() && a.weekdays.isEmpty() && b.days.isEmpty() && !b.weekdays.isEmpty())
            std::swap(a, b);
        if (a.days.isEmpty() && !a.weekdays.isEmpty() && !b.days.isEmpty() && b.weekdays.isEmpty() && a.minutes == b.minutes && a.hours == b.hours
            && a.months == b.months) {
            Schedule s = b;
            s.weekdays = a.weekdays;
            s.bothDays = false;
            p.ok = true;
            p.schedule = s;
            return p;
        }
    }
    // Kept as written; the caller checks it with systemd-analyze
    Schedule s;
    s.raw = lines;
    p.ok = true;
    p.schedule = s;
    p.note = tr("Kept as you wrote it. Zirah checks it with systemd.");
    return p;
}

// -------------------------------------------------------------- words
QString toWords(const Schedule &s)
{
    if (s.kind == Schedule::Startup) return tr("After start-up");
    if (s.kind == Schedule::Login) return tr("When you log in");
    if (s.isRaw()) return {};

    // The days part
    QString dayPart;          // "every weekday", "on the 1st of every month", ""
    bool everyDay = false;
    if (s.days.isEmpty() && s.weekdays.isEmpty() && s.months.isEmpty()) everyDay = true;
    else if (s.days.isEmpty() && s.months.isEmpty()) dayPart = weekdaysPhrase(s.weekdays);
    else if (s.weekdays.isEmpty()) dayPart = daysPhrase(s.days, s.months);
    else if (s.bothDays) dayPart = tr("%1, when it falls on %2").arg(daysPhrase(s.days, s.months), weekdaysPhrase(s.weekdays).replace(tr("every "), QString()));
    else if (s.months.isEmpty()) dayPart = tr("%1, and %2").arg(daysPhrase(s.days, {}).replace(tr("of every month"), tr("of each month")), weekdaysPhrase(s.weekdays));
    else dayPart = tr("%1, and %2 in %3").arg(daysPhrase(s.days, s.months), weekdaysPhrase(s.weekdays), [&] { QStringList ms; for (int m : s.months) ms << monthName(m); return join(ms); }());

    auto capital = [](QString x) { if (!x.isEmpty()) x[0] = x[0].toUpper(); return x; };
    auto hourSpan = [](const QList<int> &hours, int firstMin, int lastMin) -> QString {
        // contiguous hours as "9:00 to 17:45"; otherwise a list of hours
        bool run = hours.size() > 1;
        for (int i = 1; i < hours.size(); ++i) run = run && hours[i] == hours[i - 1] + 1;
        if (run) return tr("%1 to %2").arg(timeText(hours.first(), firstMin), timeText(hours.last(), lastMin));
        QStringList hs;
        for (int h : hours) hs << QString::number(h);
        return tr("in the hours %1").arg(join(hs));
    };
    auto withDays = [&](const QString &head) {   // "Every 15 minutes" + ", Monday to Friday"
        if (everyDay) return head;
        QString d = dayPart;
        if (d == tr("every weekday")) d = tr("Monday to Friday");
        return head + QStringLiteral(", ") + d;
    };

    // Every minute, every N minutes
    int first = 0, step = 0;
    const bool minuteRun = s.minutes.isEmpty() || progression(s.minutes, 59, &first, &step);
    if (minuteRun && (s.minutes.isEmpty() || s.minutes.size() > 1)) {
        const QString every = s.minutes.isEmpty() ? tr("Every minute") : (first == 0 ? tr("Every %1 minutes").arg(step) : tr("Every %1 minutes from :%2").arg(step).arg(two(first)));
        if (s.hours.isEmpty()) return withDays(every);
        const int lastMin = s.minutes.isEmpty() ? 59 : s.minutes.last();
        return withDays(every + QStringLiteral(", ") + hourSpan(s.hours, s.minutes.isEmpty() ? 0 : s.minutes.first(), lastMin));
    }
    // One minute past each hour, or every N hours
    if (s.minutes.size() == 1) {
        const int m = s.minutes.first();
        if (s.hours.isEmpty()) return withDays(m == 0 ? tr("Every hour") : tr("Every hour at :%1").arg(two(m)));
        int hf = 0, hs = 0;
        if (s.hours.size() > 1 && progression(s.hours, 23, &hf, &hs) && hf < hs) {
            QString head = tr("Every %1 hours").arg(hs);
            if (hf != 0 || m != 0) head += tr(", from %1").arg(timeText(hf, m));
            return withDays(head);
        }
        bool run = s.hours.size() >= 3;
        for (int i = 1; i < s.hours.size(); ++i) run = run && s.hours[i] == s.hours[i - 1] + 1;
        if (run) return withDays(tr("Every hour, %1").arg(hourSpan(s.hours, m, m)));
    }
    // Times of day: every hour × every minute listed (a short list)
    if (!s.hours.isEmpty() && s.hours.size() * std::max<qsizetype>(1, s.minutes.size()) <= 6 && !s.minutes.isEmpty()) {
        QStringList times;
        for (int h : s.hours)
            for (int m : s.minutes) times << timeText(h, m);
        const QString at = tr("at %1").arg(join(times));
        if (everyDay) return capital(tr("every day %1").arg(at));
        if (s.days.isEmpty() && s.months.isEmpty()) return capital(dayPart + QLatin1Char(' ') + at);
        return capital(at + QLatin1Char(' ') + dayPart);
    }
    // Anything else, said in cron's terms
    QStringList ms, hs;
    for (int m : s.minutes) ms << two(m);
    for (int h : s.hours) hs << QString::number(h);
    QString head = tr("At minute %1").arg(ms.isEmpty() ? tr("every") : join(ms));
    if (!hs.isEmpty()) head += tr(" of hours %1").arg(join(hs));
    return withDays(head);
}

// The words parser ------------------------------------------------------
namespace
{
struct Time { int h = 0, m = 0; };

bool readTime(const QString &hs, const QString &ms, const QString &ampm, Time *t)
{
    bool ok = false;
    int h = hs.toInt(&ok);
    if (!ok) return false;
    int m = ms.isEmpty() ? 0 : ms.toInt(&ok);
    if (!ok || m < 0 || m > 59) return false;
    if (!ampm.isEmpty()) {
        if (h < 1 || h > 12) return false;
        if (ampm == QLatin1String("am")) h = h == 12 ? 0 : h;
        else h = h == 12 ? 12 : h + 12;
    }
    if (h < 0 || h > 23) return false;
    t->h = h;
    t->m = m;
    return true;
}

int numberWord(const QString &w)
{
    static const QHash<QString, int> n{{"a", 1}, {"an", 1}, {"one", 1}, {"two", 2}, {"three", 3}, {"four", 4}, {"five", 5}, {"six", 6}, {"eight", 8},
                                       {"ten", 10}, {"twelve", 12}, {"fifteen", 15}, {"twenty", 20}, {"thirty", 30}, {"other", 2}};
    bool ok = false;
    const int v = w.toInt(&ok);
    return ok ? v : n.value(w, -1);
}
}

Parsed parseWords(const QString &input)
{
    Parsed p;
    QString t = input.toLower().simplified();
    t.replace(QChar(0x2013), QLatin1Char('-')).replace(QChar(0x2014), QLatin1Char('-')).replace(QChar(0x2019), QLatin1Char('\''));
    t.replace(QLatin1String("a.m."), QLatin1String("am")).replace(QLatin1String("p.m."), QLatin1String("pm"));
    t.remove(QRegularExpression(QStringLiteral("[.!?]+$")));
    t = t.simplified();
    if (t.isEmpty()) { p.error = tr("Say when it runs, for example “every weekday at 9:00”."); return p; }

    // At start-up, when I log in
    static const QRegularExpression startup(QStringLiteral("^(?:(?:after|at|on|when|whenever)\\s+)?(?:the\\s+)?(?:start-?up|boot(?:ing)?|(?:the\\s+)?computer\\s+starts?|zirah\\s+starts?|switch(?:ing)?\\s+on|turn(?:ing)?\\s+on)$"));
    static const QRegularExpression login(QStringLiteral("^(?:(?:after|at|on|when|whenever)\\s+)?(?:i\\s+|you\\s+)?(?:log(?:ging)?\\s*-?\\s*in|login|sign(?:ing)?\\s*-?\\s*in)$"));
    if (startup.match(t).hasMatch()) { p.ok = true; p.schedule.kind = Schedule::Startup; return p; }
    if (login.match(t).hasMatch()) { p.ok = true; p.schedule.kind = Schedule::Login; return p; }

    Schedule s;
    QString rest = t;
    auto take = [&rest](const QRegularExpression &re) {   // remove the first match, return it
        const auto m = re.match(rest);
        if (m.hasMatch()) rest.replace(m.capturedStart(), m.capturedLength(), QStringLiteral(" "));
        return m;
    };
    bool shorthandTime = false;

    // Shorthands: hourly, daily, weekly, monthly, yearly
    Interval iv;
    if (take(QRegularExpression(QStringLiteral("\\b(?:hourly|every\\s+hour|each\\s+hour)\\b"))).hasMatch()) iv = {1, false};
    if (take(QRegularExpression(QStringLiteral("\\bevery\\s+minute\\b"))).hasMatch()) iv = {1, true};
    if (take(QRegularExpression(QStringLiteral("\\bevery\\s+half\\s+(?:an\\s+)?hour\\b"))).hasMatch()) iv = {30, true};
    if (take(QRegularExpression(QStringLiteral("\\bevery\\s+quarter(?:\\s+of\\s+an)?(?:\\s+|-)hour\\b"))).hasMatch()) iv = {15, true};
    {
        const auto m = take(QRegularExpression(QStringLiteral("\\b(?:every|each)\\s+(\\d+|a|an|one|two|three|four|five|six|eight|ten|twelve|fifteen|twenty|thirty|other)\\s*(minutes?|mins?|hours?|hrs?|h|m)\\b")));
        if (m.hasMatch()) {
            const int n = numberWord(m.captured(1));
            const bool mins = m.captured(2).startsWith(QLatin1Char('m'));
            if (n < 1) { p.error = tr("“%1” isn’t a number Zirah knows.").arg(m.captured(1)); return p; }
            if (mins && n >= 60 && n % 60 == 0) iv = {n / 60, false};
            else iv = {n, mins};
        }
    }
    int everyDays = 0;
    {
        const auto m = take(QRegularExpression(QStringLiteral("\\bevery\\s+(\\d+|two|three|four|five|six|other)\\s+days\\b")));
        if (m.hasMatch()) everyDays = numberWord(m.captured(1));
    }
    if (take(QRegularExpression(QStringLiteral("\\b(?:daily|every\\s+day|each\\s+day|every\\s+night|nightly)\\b"))).hasMatch()) shorthandTime = true;
    bool weekly = take(QRegularExpression(QStringLiteral("\\b(?:weekly|every\\s+week|once\\s+a\\s+week)\\b"))).hasMatch();
    bool monthly = take(QRegularExpression(QStringLiteral("\\b(?:monthly|every\\s+month|each\\s+month|once\\s+a\\s+month)\\b"))).hasMatch();
    bool yearly = take(QRegularExpression(QStringLiteral("\\b(?:yearly|annually|every\\s+year|each\\s+year|once\\s+a\\s+year)\\b"))).hasMatch();
    if (take(QRegularExpression(QStringLiteral("\\bat\\s+midnight\\b|\\bmidnight\\b"))).hasMatch()) { s.hours = {0}; s.minutes = {0}; shorthandTime = true; }
    bool noon = take(QRegularExpression(QStringLiteral("\\b(?:at\\s+)?(?:noon|midday)\\b"))).hasMatch();

    // A span of the day: from 9:00 to 17:45, between 9 and 5pm
    static const QString time = QStringLiteral("(\\d{1,2})(?::(\\d{2}))?\\s*(am|pm)?");
    Time spanA, spanB;
    bool span = false;
    {
        const auto m = take(QRegularExpression(QStringLiteral("\\b(?:from|between)\\s+") + time + QStringLiteral("\\s*(?:to|and|until|till|-)\\s*") + time + QStringLiteral("\\b")));
        if (m.hasMatch()) {
            QString ap1 = m.captured(3), ap2 = m.captured(6);
            // "between 9 and 5pm": the first takes the second's am or pm, unless that puts it after the end
            if (ap1.isEmpty() && !ap2.isEmpty()) {
                Time a, b;
                ap1 = (readTime(m.captured(1), m.captured(2), ap2, &a) && readTime(m.captured(4), m.captured(5), ap2, &b) && a.h * 60 + a.m <= b.h * 60 + b.m) ? ap2 : QStringLiteral("am");
            }
            if (!readTime(m.captured(1), m.captured(2), ap1, &spanA) || !readTime(m.captured(4), m.captured(5), ap2, &spanB)) {
                p.error = tr("“%1” has a time Zirah can’t read.").arg(m.captured(0).trimmed());
                return p;
            }
            // "from 9 to 5": 5 in the afternoon
            if (ap1.isEmpty() && ap2.isEmpty() && m.captured(2).isEmpty() && m.captured(5).isEmpty() && spanB.h < spanA.h && spanB.h + 12 <= 23) spanB.h += 12;
            if (spanB.h * 60 + spanB.m < spanA.h * 60 + spanA.m) { p.error = tr("The span ends before it starts. Zirah jobs can’t run across midnight in one span."); return p; }
            span = true;
        }
    }

    // Days of the month: the 1st, the 1st and 15th, the first day
    QList<int> days;
    if (take(QRegularExpression(QStringLiteral("\\b(?:on\\s+)?(?:the\\s+)?first\\s+day(?:\\s+of\\s+(?:the|every|each)\\s+month)?\\b"))).hasMatch()) days << 1;
    if (QRegularExpression(QStringLiteral("\\blast\\s+day\\b")).match(rest).hasMatch()) {
        p.error = tr("Cron can’t say “the last day of the month”. Write it as systemd text: *-*~01 09:00:00");
        return p;
    }
    {
        static const QRegularExpression ord(QStringLiteral("\\b(?:on\\s+)?(?:the\\s+)?(\\d{1,2})(?:st|nd|rd|th)\\b"));
        for (;;) {
            const auto m = take(ord);
            if (!m.hasMatch()) break;
            const int d = m.captured(1).toInt();
            if (d < 1 || d > 31) { p.error = tr("There’s no %1 day in a month.").arg(m.captured(1)); return p; }
            days << d;
        }
    }
    {
        static const QRegularExpression word(QStringLiteral("\\b(?:on\\s+)?(?:the\\s+)?(first|second|third|fourth|fifth|tenth|fifteenth|twentieth)(?:\\s+day)?\\b"));
        static const QHash<QString, int> n{{"first", 1}, {"second", 2}, {"third", 3}, {"fourth", 4}, {"fifth", 5}, {"tenth", 10}, {"fifteenth", 15}, {"twentieth", 20}};
        for (;;) {
            const auto m = take(word);
            if (!m.hasMatch()) break;
            days << n.value(m.captured(1));
        }
    }
    rest.replace(QRegularExpression(QStringLiteral("\\bof\\s+(?:the|every|each)\\s+month\\b")), QStringLiteral(" "));

    // Months
    QList<int> months;
    {
        static const QRegularExpression mo(QStringLiteral("\\b(?:in\\s+|of\\s+)?(january|february|march|april|may|june|july|august|september|october|november|december|jan|feb|mar|apr|jun|jul|aug|sept?|oct|nov|dec)\\b"));
        for (;;) {
            const auto m = take(mo);
            if (!m.hasMatch()) break;
            months << monthNames().value(m.captured(1));
        }
    }

    // Weekdays
    QList<int> weekdays;
    if (take(QRegularExpression(QStringLiteral("\\b(?:on\\s+)?(?:every\\s+|each\\s+)?(?:weekdays?|workdays?|working\\s+days?|business\\s+days?)\\b"))).hasMatch()) weekdays << range(1, 5);
    if (take(QRegularExpression(QStringLiteral("\\b(?:on\\s+)?(?:every\\s+|each\\s+|the\\s+)?weekends?\\b"))).hasMatch()) weekdays << 6 << 7;
    {
        static const QString day = QStringLiteral("(monday|tuesday|wednesday|thursday|friday|saturday|sunday|mon|tues?|wed|thur?s?|fri|sat|sun)s?");
        static const QRegularExpression span(QStringLiteral("\\b") + day + QStringLiteral("\\s*(?:to|through|thru|-|until|till)\\s*") + day + QStringLiteral("\\b"));
        auto dayOf = [](QString n) {
            if (n.startsWith(QLatin1String("tue"))) n = QStringLiteral("tue");
            else if (n.startsWith(QLatin1String("thu"))) n = QStringLiteral("thu");
            return dayNames().value(n.left(3), 0);
        };
        for (;;) {
            const auto m = take(span);
            if (!m.hasMatch()) break;
            const int a = dayOf(m.captured(1)), b = dayOf(m.captured(2));
            if (a <= b) weekdays << range(a, b);
            else weekdays << range(a, 7) << range(1, b);
        }
        static const QRegularExpression one(QStringLiteral("\\b") + day + QStringLiteral("\\b"));
        for (;;) {
            const auto m = take(one);
            if (!m.hasMatch()) break;
            weekdays << dayOf(m.captured(1));
        }
    }

    // Times of day: at 9:00, 9am, 17:30 and 21:00
    QList<Time> times;
    if (noon) times << Time{12, 0};
    {
        static const QRegularExpression tm(QStringLiteral("(?:\\bat\\s+)?\\b(\\d{1,2})(?::(\\d{2}))?\\s*(am|pm)?\\b"));
        QString scan = rest;
        int at = 0;
        QString keep;
        auto it = tm.globalMatch(scan);
        while (it.hasNext()) {
            const auto m = it.next();
            const bool explicitTime = !m.captured(2).isEmpty() || !m.captured(3).isEmpty() || m.captured(0).trimmed().startsWith(QLatin1String("at"));
            keep += scan.mid(at, m.capturedStart() - at);
            at = m.capturedEnd();
            if (!explicitTime) {
                // A bare number after a time ("at 9 and 5") counts too
                if (times.isEmpty()) { keep += m.captured(0); continue; }
            }
            Time x;
            if (!readTime(m.captured(1), m.captured(2), m.captured(3), &x)) { p.error = tr("“%1” isn’t a time of day.").arg(m.captured(0).trimmed()); return p; }
            times << x;
        }
        keep += scan.mid(at);
        rest = keep;
    }
    if (!times.isEmpty() || span || iv.every) shorthandTime = true;

    // What's left must be small words
    static const QSet<QString> filler{"every", "each", "on", "at", "the", "of", "in", "and", "a", "an", "day", "days", "run", "it", "job", "please", "o'clock", "oclock",
                                      "morning", "evening", "afternoon", "night", "both", "also", "time", "times", "then", "&", "-", ",", "+", "starting", "once", "twice", "only"};
    QStringList unknown;
    for (const QString &w : rest.split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts))
        if (!filler.contains(w)) unknown << w;
    if (!unknown.isEmpty()) {
        p.error = tr("Zirah didn’t understand “%1”. Try “every weekday at 9:00”, “every 15 minutes”, or cron text.").arg(unknown.join(QLatin1Char(' ')));
        return p;
    }

    // Put it together -----------------------------------------------
    if (yearly) { if (months.isEmpty()) months << 1; if (days.isEmpty() && weekdays.isEmpty()) days << 1; }
    if (monthly && days.isEmpty() && weekdays.isEmpty()) days << 1;
    if (weekly && weekdays.isEmpty()) weekdays << 1;
    if (everyDays > 1) days << range(1, 31, everyDays);
    s.days = tidy(days, 1, 31);
    s.months = tidy(months, 1, 12);
    s.weekdays = tidy(weekdays, 1, 7);

    if (iv.every) {
        if (!times.isEmpty()) { p.error = tr("Say either how often (“every 15 minutes”) or when (“at 9:00”). For both, use “every 15 minutes from 9:00 to 17:00”."); return p; }
        if (iv.minutes) {
            if (iv.every >= 60) { p.error = tr("Use hours for that: “every %1 hours”.").arg(iv.every / 60.0); return p; }
            const int start = span ? spanA.m % iv.every : 0;
            s.minutes = tidy(range(start, 59, iv.every), 0, 59);
            if (span) {
                QList<int> hs = range(spanA.h, spanB.h);
                if (!s.minutes.isEmpty() && spanB.m < s.minutes.first() && hs.size() > 1) hs.removeLast();
                s.hours = tidy(hs, 0, 23);
            }
            if (60 % iv.every != 0) p.note = tr("Like cron, it starts again at the top of each hour, so the gap before :00 is shorter.");
        } else {
            if (iv.every > 23) { p.error = tr("For once a day or less, say the time: “every day at 3:00”."); return p; }
            const int h0 = span ? spanA.h : 0, h1 = span ? spanB.h : 23;
            s.minutes = {span ? spanA.m : 0};
            s.hours = tidy(range(h0, h1, iv.every), 0, 23);
            if (!span && 24 % iv.every != 0) p.note = tr("Like cron, it starts again at midnight, so the last gap of the day is shorter.");
        }
    } else if (span) {
        s.minutes = {spanA.m};
        QList<int> hs = range(spanA.h, spanB.h);
        if (spanB.m < spanA.m && hs.size() > 1) hs.removeLast();
        s.hours = tidy(hs, 0, 23);
    } else if (!times.isEmpty()) {
        QSet<int> mins, hrs;
        for (const Time &x : times) { mins.insert(x.m); hrs.insert(x.h); }
        if (mins.size() == 1) { s.minutes = {times.first().m}; for (const Time &x : times) s.hours << x.h; }
        else if (hrs.size() == 1) { s.hours = {times.first().h}; for (const Time &x : times) s.minutes << x.m; }
        else { p.error = tr("Different minutes at different hours need two jobs, for example one at 9:15 and one at 17:45."); return p; }
        s.minutes = tidy(s.minutes, 0, 59);
        s.hours = tidy(s.hours, 0, 23);
        if (s.minutes.isEmpty()) s.minutes = range(0, 59);   // can't happen, kept honest
    } else if (s.minutes.isEmpty() && s.hours.isEmpty()) {
        if (!shorthandTime && !weekly && !monthly && !yearly) {
            if (s.days.isEmpty() && s.weekdays.isEmpty() && s.months.isEmpty()) { p.error = tr("Say when it runs, for example “every weekday at 9:00”."); return p; }
            p.error = tr("At what time? For example “%1 at 9:00”.").arg(input.trimmed());
            return p;
        }
        s.minutes = {0};
        s.hours = {0};
    }
    if (s.minutes.isEmpty() && !iv.every) s.minutes = {0};
    p.ok = true;
    p.schedule = s;
    if (s.eitherDay() && p.note.isEmpty()) p.note = tr("Either day will do, as with cron: the days of the month and the weekdays.");
    return p;
}

// ---------------------------------------------------------------- runs
bool runsOnDay(const Schedule &s, const QDate &d)
{
    if (s.kind != Schedule::Calendar || s.isRaw()) return false;
    if (!s.months.isEmpty() && !s.months.contains(d.month())) return false;
    const bool dom = s.days.contains(d.day()), dow = s.weekdays.contains(d.dayOfWeek());
    if (s.days.isEmpty() && s.weekdays.isEmpty()) return true;
    if (s.days.isEmpty()) return dow;
    if (s.weekdays.isEmpty()) return dom;
    return s.bothDays ? (dom && dow) : (dom || dow);
}

QList<QDateTime> runsBetween(const Schedule &s, const QDateTime &from, const QDateTime &to, int limit)
{
    QList<QDateTime> out;
    if (s.kind != Schedule::Calendar || s.isRaw() || from >= to) return out;
    const QList<int> hours = s.hours.isEmpty() ? range(0, 23) : s.hours;
    const QList<int> minutes = s.minutes.isEmpty() ? range(0, 59) : s.minutes;
    for (QDate d = from.date(); d <= to.date() && out.size() < limit; d = d.addDays(1)) {
        if (!runsOnDay(s, d)) continue;
        for (int h : hours)
            for (int m : minutes) {
                const QDateTime at(d, QTime(h, m), from.timeZone());
                if (!at.isValid() || at <= from || at > to) continue;
                out << at;
                if (out.size() >= limit) return out;
            }
    }
    return out;
}

QList<QDateTime> nextRuns(const Schedule &s, const QDateTime &after, int count)
{
    QList<QDateTime> out;
    if (s.kind != Schedule::Calendar || s.isRaw() || count <= 0) return out;
    // Look ahead day by day; eight years covers every 29 February
    QDateTime from = after;
    for (int chunk = 0; chunk < 8 && out.size() < count; ++chunk) {
        const QDateTime to = from.addDays(366);
        out << runsBetween(s, from, to, count - int(out.size()));
        from = to;
    }
    return out;
}

// ---------------------------------------------------------------- JSON
QVariantMap toMap(const Schedule &s)
{
    auto list = [](const QList<int> &v) { QVariantList l; for (int x : v) l << x; return l; };
    QVariantMap m;
    m.insert(QStringLiteral("kind"), s.kind == Schedule::Startup ? QStringLiteral("startup") : s.kind == Schedule::Login ? QStringLiteral("login") : QStringLiteral("calendar"));
    if (s.kind != Schedule::Calendar) return m;
    if (s.isRaw()) { m.insert(QStringLiteral("raw"), s.raw); return m; }
    m.insert(QStringLiteral("minutes"), list(s.minutes));
    m.insert(QStringLiteral("hours"), list(s.hours));
    m.insert(QStringLiteral("days"), list(s.days));
    m.insert(QStringLiteral("months"), list(s.months));
    m.insert(QStringLiteral("weekdays"), list(s.weekdays));
    if (s.bothDays) m.insert(QStringLiteral("bothDays"), true);
    return m;
}

Schedule fromMap(const QVariantMap &m)
{
    auto list = [](const QVariant &v, int lo, int hi) { QList<int> l; for (const QVariant &x : v.toList()) l << x.toInt(); return tidy(l, lo, hi); };
    Schedule s;
    const QString kind = m.value(QStringLiteral("kind")).toString();
    if (kind == QLatin1String("startup")) { s.kind = Schedule::Startup; return s; }
    if (kind == QLatin1String("login")) { s.kind = Schedule::Login; return s; }
    s.raw = m.value(QStringLiteral("raw")).toStringList();
    s.minutes = list(m.value(QStringLiteral("minutes")), 0, 59);
    s.hours = list(m.value(QStringLiteral("hours")), 0, 23);
    s.days = list(m.value(QStringLiteral("days")), 1, 31);
    s.months = list(m.value(QStringLiteral("months")), 1, 12);
    s.weekdays = list(m.value(QStringLiteral("weekdays")), 1, 7);
    s.bothDays = m.value(QStringLiteral("bothDays")).toBool() && !s.days.isEmpty() && !s.weekdays.isEmpty();
    return s;
}

}
