// SPDX-License-Identifier: GPL-3.0-or-later
#include "feeds.h"

#include "clocksclient.h"
#include "language.h"
#include "launchtoken.h"
#include "memory.h"
#include "pimclient.h"
#include "wxforecast.h"

#include <QColor>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonObject>
#include <QMetaMethod>
#include <QMetaProperty>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTimeZone>
#include <QUrl>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace
{
Feeds *s_feeds = nullptr;

QByteArray slurp(const QString &path, qint64 most)
{
    QFile f(path);
    // /proc and /sys files report a size of 0: read up to MOST
    return f.open(QIODevice::ReadOnly) ? f.read(most) : QByteArray();
}

QString readLine(const QString &path) { return QString::fromLatin1(slurp(path, 256)).trimmed(); }

qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }

// "17:20" or "5:20 pm" in one (Feeds::clockTime and clockAmPm keep them apart)
QString clockFull(const QTime &t, bool h24) { return h24 ? Feeds::clockTime(t, true) : zirah::language::date(t, QStringLiteral("h:mm ap")); }

// "Today", "Tomorrow", "Yesterday", "Wednesday" (this week), else "4 January"
QString dayWord(const QDate &day, const QDate &today)
{
    const qint64 d = today.daysTo(day);
    if (d == 0) return Feeds::tr("Today");
    if (d == 1) return Feeds::tr("Tomorrow");
    if (d == -1) return Feeds::tr("Yesterday");
    if (d > 1 && d < 7) return zirah::language::date(day, QStringLiteral("dddd"));
    return zirah::language::date(day, QStringLiteral("d MMMM"));
}

QString dayAndTime(const QDate &day, const QDate &today, const QString &time)
{
    const qint64 d = today.daysTo(day);
    // Whole sentences, so a language can turn them round
    if (d == 0) return Feeds::tr("Today, %1").arg(time);
    if (d == 1) return Feeds::tr("Tomorrow, %1").arg(time);
    if (d == -1) return Feeds::tr("Yesterday, %1").arg(time);
    //: a day and a time: "Wednesday, 10:30"
    return Feeds::tr("%1, %2").arg(dayWord(day, today), time);
}

// Writes VALUE into the kit's WidgetFeed, whichever way it takes it: a writable
// property, or a setter (setBattery) taking QVariant, QVariantMap, QVariantList,
// QJsonObject or QJsonArray
bool writeInto(QObject *target, const char *name, const QVariant &value)
{
    if (!target) return false;
    const QMetaObject *mo = target->metaObject();
    const int pi = mo->indexOfProperty(name);
    if (pi >= 0 && mo->property(pi).isWritable()) return mo->property(pi).write(target, value);
    QByteArray setter = QByteArray("set") + name;
    setter[3] = char(std::toupper(uchar(setter[3])));
    for (int i = 0; i < mo->methodCount(); ++i) {
        const QMetaMethod m = mo->method(i);
        if (m.name() != setter || m.parameterCount() != 1) continue;
        const QMetaType want = m.parameterMetaType(0);
        QVariant arg = value;
        void *argv[] = {nullptr, nullptr};
        if (want == QMetaType::fromType<QVariant>()) argv[1] = &arg;
        else if (arg.convert(want)) argv[1] = arg.data();
        else continue;
        QMetaObject::metacall(target, QMetaObject::InvokeMetaMethod, i, argv);
        return true;
    }
    qWarning("zirah-widgets: WidgetFeed takes no %s", name);
    return false;
}

QVariant tempValue(double c, const wx::Units &u)
{
    if (!std::isfinite(c)) return QVariant();
    const long v = std::lround(u.temp == QLatin1String("F") ? c * 9 / 5 + 32 : c);
    return int(v == 0 ? 0 : v);   // never "−0"
}

bool timeTwentyFour() { return wx::timeTwentyFour(); }

void launch(const QStringList &argv, const QString &unitHint)
{
    // As the shell does (src/common/opener.cpp): its own unit, so it outlives this host
    const QString systemdRun = QStandardPaths::findExecutable(QStringLiteral("systemd-run"));
    if (!systemdRun.isEmpty()) {
        const QString unit = QStringLiteral("app-zirah-%1-%2").arg(unitHint).arg(QRandomGenerator::global()->bounded(100000, 999999));
        QStringList args{QStringLiteral("--user"), QStringLiteral("--quiet"), QStringLiteral("--collect"), QStringLiteral("--unit=") + unit,
                         QStringLiteral("--slice=app.slice"), QStringLiteral("--property=ExitType=cgroup")};
        // The person's click lets the app, or its running copy, come forward
        const QString token = zirah::launchToken();
        if (!token.isEmpty()) args << QStringLiteral("--setenv=XDG_ACTIVATION_TOKEN=") + token;
        args << QStringLiteral("--description=") + unitHint << QStringLiteral("--");
        if (QProcess::startDetached(systemdRun, args + argv)) return;
    }
    QProcess::startDetached(argv.first(), argv.mid(1));
}

// ownwidgets.json's words, for lupdate (the .qm has no contexts: any translate() finds them)
[[maybe_unused]] const char *const kOwnWidgetWords[] = {
    QT_TRANSLATE_NOOP("Widgets", "Clock"), QT_TRANSLATE_NOOP("Widgets", "The time, and Zirah Clocks’ cities"),
    QT_TRANSLATE_NOOP("Widgets", "Weather"), QT_TRANSLATE_NOOP("Widgets", "Zirah’s weather"),
    QT_TRANSLATE_NOOP("Widgets", "Next events"), QT_TRANSLATE_NOOP("Widgets", "Reads your calendar"),
    QT_TRANSLATE_NOOP("Widgets", "This computer"), QT_TRANSLATE_NOOP("Widgets", "The processor and memory"),
    QT_TRANSLATE_NOOP("Widgets", "Battery"), QT_TRANSLATE_NOOP("Widgets", "The battery"),
    QT_TRANSLATE_NOOP("Widgets", "Notes"), QT_TRANSLATE_NOOP("Widgets", "Reads the note you wrote last"),
    QT_TRANSLATE_NOOP("Widgets", "World clocks"), QT_TRANSLATE_NOOP("Widgets", "Zirah Clocks’ cities"),
    QT_TRANSLATE_NOOP("Widgets", "Photo frame"), QT_TRANSLATE_NOOP("Widgets", "Reads your Pictures folder"),
    QT_TRANSLATE_NOOP("Widgets", "Next picture"),
};

const QStringList kPictureTypes{QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.png"), QStringLiteral("*.webp"),
                                QStringLiteral("*.JPG"), QStringLiteral("*.JPEG"), QStringLiteral("*.PNG"), QStringLiteral("*.WEBP")};
}

// ---- making and placing ------------------------------------------------------------

Feeds::Feeds(QObject *parent) : QObject(parent)
{
    if (!s_feeds) s_feeds = this;

    m_batteryTimer.setInterval(30 * 1000);
    connect(&m_batteryTimer, &QTimer::timeout, this, &Feeds::readBatteryNow);

    m_cpuTimer.setInterval(2000);
    connect(&m_cpuTimer, &QTimer::timeout, this, &Feeds::sampleComputer);

    m_weatherSoon.setSingleShot(true);
    m_weatherSoon.setInterval(400);
    connect(&m_weatherSoon, &QTimer::timeout, this, &Feeds::readWeather);
    m_weatherMinute.setInterval(60 * 1000);
    connect(&m_weatherMinute, &QTimer::timeout, this, &Feeds::readWeather);

    m_calendarTimer.setInterval(5 * 60 * 1000);
    connect(&m_calendarTimer, &QTimer::timeout, this, &Feeds::askCalendar);

    m_minute.setSingleShot(true);
    connect(&m_minute, &QTimer::timeout, this, &Feeds::tickClocks);

    m_notesSoon.setSingleShot(true);
    m_notesSoon.setInterval(500);
    connect(&m_notesSoon, &QTimer::timeout, this, &Feeds::readNotes);

    m_photoTimer.setInterval(10 * 60 * 1000);
    connect(&m_photoTimer, &QTimer::timeout, this, &Feeds::nextPhoto);
}

Feeds::~Feeds()
{
    if (s_feeds == this) s_feeds = nullptr;
}

Feeds *Feeds::instance()
{
    if (!s_feeds) new Feeds(nullptr);
    return s_feeds;
}

Feeds *Feeds::create(QQmlEngine *, QJSEngine *)
{
    Feeds *f = instance();
    QJSEngine::setObjectOwnership(f, QJSEngine::CppOwnership);
    return f;
}

void Feeds::setTarget(QObject *widgetFeed)
{
    m_target = widgetFeed;
    if (wants("battery")) push("battery", m_battery);
    if (wants("computer")) push("computer", m_computer);
    if (wants("weather")) push("weather", m_weather);
    if (wants("calendar")) push("calendar", m_calendar);
}

void Feeds::push(const char *name, const QVariant &value)
{
    if (m_target) writeInto(m_target, name, value);
}

void Feeds::want(const QStringList &reads)
{
    const QSet<QString> before = m_want;
    m_want = QSet<QString>(reads.begin(), reads.end());
    if (m_sample) return;
    auto started = [&](const char *r) { return wants(r) && !before.contains(QLatin1String(r)); };
    auto stopped = [&](const char *r) { return !wants(r) && before.contains(QLatin1String(r)); };

    if (started("battery")) { readBatteryNow(); m_batteryTimer.start(); }
    if (stopped("battery")) m_batteryTimer.stop();

    if (started("computer")) { m_cpuHistory.clear(); m_lastStat.clear(); sampleComputer(); m_cpuTimer.start(); }
    if (stopped("computer")) { m_cpuTimer.stop(); m_cpuHistory.clear(); m_lastStat.clear(); }

    if (started("weather")) {
        m_weatherWatch = new QFileSystemWatcher(this);
        connect(m_weatherWatch, &QFileSystemWatcher::directoryChanged, this, [this] { m_weatherSoon.start(); });
        connect(m_weatherWatch, &QFileSystemWatcher::fileChanged, this, [this] { m_weatherSoon.start(); });
        readWeather();
        m_weatherMinute.start();
    }
    if (stopped("weather")) { m_weatherMinute.stop(); delete m_weatherWatch; m_weatherWatch = nullptr; }

    if (started("calendar")) {
        m_pim = new PimClient(PimClient::Full, true, this);
        connect(m_pim, &PimClient::connectedChanged, this, &Feeds::askCalendar);
        connect(m_pim, &PimClient::changed, this, [this](const QString &what) {
            if (what == u"events" || what == u"calendars" || what == u"today" || what == u"connected" || what == u"accounts" || what == u"contacts")
                askCalendar();
        });
        askCalendar();
        m_calendarTimer.start();
    }
    if (stopped("calendar")) { m_calendarTimer.stop(); delete m_pim; m_pim = nullptr; m_calendarState.clear(); }

    if (started("clocks")) {
        m_clocksClient = new ClocksClient(this);
        connect(m_clocksClient, &ClocksClient::stateChanged, this, &Feeds::tickClocks);
        tickClocks();
    }
    if (stopped("clocks")) { m_minute.stop(); delete m_clocksClient; m_clocksClient = nullptr; }

    if (started("notes")) {
        m_notesWatch = new QFileSystemWatcher(this);
        connect(m_notesWatch, &QFileSystemWatcher::directoryChanged, this, [this] { m_notesSoon.start(); });
        connect(m_notesWatch, &QFileSystemWatcher::fileChanged, this, [this] { m_notesSoon.start(); });
        readNotes();
    }
    if (stopped("notes")) { delete m_notesWatch; m_notesWatch = nullptr; m_notesFolder.clear(); }

    if (started("photos")) { m_pictures.clear(); nextPhoto(); m_photoTimer.start(); }
    if (stopped("photos")) { m_photoTimer.stop(); m_pictures.clear(); }
}

void Feeds::open(const QString &widgetId)
{
    const QString id = widgetId.section(u'/', -1);
    if (id == u"clock") launch({QStringLiteral("zirah-clocks")}, QStringLiteral("org.zirah.Clocks"));
    else if (id == u"worldclocks") launch({QStringLiteral("zirah-clocks"), QStringLiteral("--page"), QStringLiteral("world")}, QStringLiteral("org.zirah.Clocks"));
    else if (id == u"weather") launch({QStringLiteral("zirah-weather")}, QStringLiteral("org.zirah.Weather"));
    else if (id == u"events") launch({QStringLiteral("zirah-calendar")}, QStringLiteral("org.zirah.Calendar"));
    else if (id == u"computer") launch({QStringLiteral("zirah-task-manager")}, QStringLiteral("org.zirah.TaskManager"));
    else if (id == u"battery") launch({QStringLiteral("zirah-control-panel"), QStringLiteral("--page"), QStringLiteral("power")}, QStringLiteral("org.zirah.ControlPanel"));
    else if (id == u"notes") {
        const QString path = m_notes.value(QStringLiteral("path")).toString();
        launch(path.isEmpty() ? QStringList{QStringLiteral("zirah-notes")} : QStringList{QStringLiteral("zirah-notes"), path}, QStringLiteral("org.zirah.Notes"));
    } else if (id == u"photo") {
        const QString path = m_photoPath;
        launch(path.isEmpty() ? QStringList{QStringLiteral("zirah-pictures")} : QStringList{QStringLiteral("zirah-pictures"), path}, QStringLiteral("org.zirah.Pictures"));
    }
}

// ---- battery ----------------------------------------------------------------------

QVariantMap Feeds::readBattery(const QString &root)
{
    // As the shell's readBattery (src/shell/shell.cpp): several batteries weighed by what each holds
    QVariantMap bat{{"present", false}, {"percent", 0}, {"charging", false}};
    const QDir ps(root + QStringLiteral("/sys/class/power_supply"));
    int count = 0, percents = 0, charging = 0, full = 0, discharging = 0;
    bool plugged = false, measured = true;
    double now = 0, most = 0, rate = 0;
    for (const QString &name : ps.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString d = ps.filePath(name) + u'/';
        if (readLine(d + QStringLiteral("scope")) == u"Device") continue;   // a mouse's or a phone's
        if (readLine(d + QStringLiteral("type")) != u"Battery") {
            if (readLine(d + QStringLiteral("online")).toInt() > 0) plugged = true;
            continue;
        }
        if (readLine(d + QStringLiteral("present")) == u"0") continue;
        ++count;
        percents += readLine(d + QStringLiteral("capacity")).toInt();
        const QString st = readLine(d + QStringLiteral("status"));
        if (st == u"Charging") ++charging;
        if (st == u"Full") ++full;
        if (st == u"Discharging") ++discharging;
        double e = readLine(d + QStringLiteral("energy_now")).toDouble(), f = readLine(d + QStringLiteral("energy_full")).toDouble(),
               r = readLine(d + QStringLiteral("power_now")).toDouble();
        if (f <= 0) {
            e = readLine(d + QStringLiteral("charge_now")).toDouble();
            f = readLine(d + QStringLiteral("charge_full")).toDouble();
            r = readLine(d + QStringLiteral("current_now")).toDouble();
        }
        if (f <= 0) measured = false;
        now += e; most += f; rate += qAbs(r);
    }
    if (!count) return bat;
    bat[QStringLiteral("present")] = true;
    bat[QStringLiteral("percent")] = qBound(0, count == 1 || !measured || most <= 0 ? percents / count : qRound(100 * now / most), 100);
    bat[QStringLiteral("charging")] = charging > 0 || full == count;
    // Not in the contract's shape (WidgetFeed gets only the three above): for Zirah's own widget
    bat[QStringLiteral("full")] = full == count;
    bat[QStringLiteral("onBattery")] = !plugged && !charging && full < count;
    int minutes = -1;
    if (measured && rate > 0 && now > 0 && (charging || discharging)) minutes = int(60.0 * (charging ? most - now : now) / rate);
    QString left;
    if (minutes >= 0) {
        const QString t = minutes >= 60 ? tr("%1 h %2 min").arg(minutes / 60).arg(minutes % 60) : tr("%1 min").arg(minutes);
        left = charging ? tr("Full in %1").arg(t) : tr("%1 left").arg(t);
    }
    bat[QStringLiteral("left")] = zirah::language::digits(left);
    return bat;
}

void Feeds::readBatteryNow()
{
    static const QString root = qEnvironmentVariable("ZIRAH_POWER_TEST_ROOT");
    const QVariantMap b = readBattery(root);
    const QVariantMap shape{{"present", b.value("present")}, {"percent", b.value("percent")}, {"charging", b.value("charging")}};
    const QVariantMap more{{"full", b.value("full", false)}, {"onBattery", b.value("onBattery", false)}, {"left", b.value("left")}};
    if (shape == m_battery && more == m_power) return;
    m_battery = shape;
    m_power = more;
    emit batteryChanged();
    push("battery", m_battery);
}

// ---- this computer ----------------------------------------------------------------

int Feeds::cpuBusy(const QByteArray &before, const QByteArray &after)
{
    auto parse = [](const QByteArray &line, quint64 &total, quint64 &idle) {
        const QList<QByteArray> f = line.split('\n').value(0).simplified().split(' ');
        total = idle = 0;
        if (f.value(0) != "cpu") return false;
        for (int i = 1; i < f.size(); ++i) {
            const quint64 v = f[i].toULongLong();
            if (i <= 8) total += v;          // guest time is in user time already
            if (i == 4 || i == 5) idle += v; // idle and iowait
        }
        return total > 0;
    };
    quint64 t0, i0, t1, i1;
    if (!parse(before, t0, i0) || !parse(after, t1, i1) || t1 <= t0 || i1 < i0) return 0;
    return qBound(0, int(100.0 * (1.0 - double(i1 - i0) / double(t1 - t0)) + 0.5), 100);
}

void Feeds::sampleComputer()
{
    const QByteArray stat = slurp(QStringLiteral("/proc/stat"), 4096);
    if (!m_lastStat.isEmpty()) {
        m_cpuHistory << cpuBusy(m_lastStat, stat);
        while (m_cpuHistory.size() > 30) m_cpuHistory.removeFirst();
    }
    m_lastStat = stat;
    const zirah::Memory mem = zirah::memoryNow();
    QVariantList history;
    for (int v : std::as_const(m_cpuHistory)) history << v;
    const qint64 total = mem.installed > 0 ? mem.installed : mem.total;
    m_computer = {{"cpu", m_cpuHistory.isEmpty() ? 0 : m_cpuHistory.last()}, {"cpuHistory", history},
                  {"memoryUsed", double(mem.used)}, {"memoryTotal", double(total)}};
    emit computerChanged();
    push("computer", m_computer);
}

// ---- weather ----------------------------------------------------------------------

void Feeds::readWeather()
{
    if (m_weatherWatch) {
        // Watched once they're there: the fetcher makes the cache, Weather the places
        for (const QString &d : {wx::cacheDir(), wx::configDir()})
            if (QFileInfo(d).isDir() && !m_weatherWatch->directories().contains(d)) m_weatherWatch->addPath(d);
    }
    const QList<wx::Place> places = wx::loadPlaces();
    QVariantMap w;
    if (!places.isEmpty()) {
        const wx::Place &p = places.first();
        w.insert(QStringLiteral("place"), p.name);
        wx::Forecast f;
        if (f.load(p)) {
            const qint64 now = nowSecs();
            const wx::Units u = wx::unitsFor(wx::loadSettings());
            const bool h24 = timeTwentyFour();
            const wx::Step s = f.at(now);
            if (std::isfinite(s.temp)) w.insert(QStringLiteral("now"), tempValue(s.temp, u));
            w.insert(QStringLiteral("sky"), wx::wordsOf(s.sym));
            w.insert(QStringLiteral("glyph"), wx::kindOf(s.sym));
            const QList<wx::Day> days = f.days(now, 1);
            if (!days.isEmpty()) {
                if (std::isfinite(days.first().hi)) w.insert(QStringLiteral("high"), tempValue(days.first().hi, u));
                if (std::isfinite(days.first().lo)) w.insert(QStringLiteral("low"), tempValue(days.first().lo, u));
            }
            // The next five hours after this one, in the place's own time
            QVariantList hours;
            const QList<wx::Step> hs = f.hours(now, 6);
            for (int i = 1; i < hs.size(); ++i) {
                const QDateTime at = QDateTime::fromSecsSinceEpoch(hs[i].t, p.zone());
                hours << QVariantMap{{"hour", zirah::language::date(at, h24 ? QStringLiteral("HH") : QStringLiteral("h ap"))},
                                     {"temp", tempValue(hs[i].temp, u)}, {"glyph", wx::kindOf(hs[i].sym)}};
            }
            w.insert(QStringLiteral("hours"), hours);
        }
    }
    const bool hasPlace = !places.isEmpty();
    if (w == m_weather && hasPlace == m_weatherPlace) return;
    m_weather = w;
    m_weatherPlace = hasPlace;
    emit weatherChanged();
    push("weather", m_weather);
}

// ---- next events ------------------------------------------------------------------

// "17:20", or "5:20" with "pm" beside it; the person's digits. Qt's "h" is
// 0 to 23 unless the same format has "ap", so the 12-hour number is worked
// out here: "h:mm" alone wrote "22:13" beside "pm" (the combined check of 0.9.10 Beta)
QString Feeds::clockTime(const QTime &t, bool h24)
{
    if (h24) return zirah::language::date(t, QStringLiteral("HH:mm"));
    const int h = t.hour() % 12;
    return zirah::language::date(QTime(h == 0 ? 12 : h, t.minute()), QStringLiteral("H:mm"));
}

QString Feeds::clockAmPm(const QTime &t, bool h24) { return h24 ? QString() : zirah::language::date(t, QStringLiteral("ap")); }

QString Feeds::whenWords(const QVariantMap &o, const QDateTime &now, bool h24)
{
    const QDate today = now.date();
    if (o.value(QStringLiteral("allDay")).toBool()) {
        const QDate first = QDate::fromString(o.value(QStringLiteral("startDate")).toString(), Qt::ISODate);
        // Begun already (several days long): it's today's
        return dayWord(first.isValid() && first > today ? first : today, today);
    }
    const qint64 start = qint64(o.value(QStringLiteral("start")).toDouble()), end = qint64(o.value(QStringLiteral("end")).toDouble());
    const qint64 n = now.toSecsSinceEpoch();
    if (start <= n && n < end) {
        const QDateTime until = QDateTime::fromSecsSinceEpoch(end, now.timeZone());
        return until.date() == today ? tr("Now, until %1").arg(clockFull(until.time(), h24)) : tr("Now");
    }
    const QDateTime at = QDateTime::fromSecsSinceEpoch(start, now.timeZone());
    return dayAndTime(at.date(), today, clockFull(at.time(), h24));
}

QVariantList Feeds::nextFive(const QVariantList &occurrences, const QDateTime &now, bool h24)
{
    const qint64 n = now.toSecsSinceEpoch();
    QList<QVariantMap> list;
    for (const QVariant &v : occurrences) {
        const QVariantMap o = v.toMap();
        if (o.value(QStringLiteral("status")).toString().compare(QLatin1String("cancelled"), Qt::CaseInsensitive) == 0) continue;
        if (o.value(QStringLiteral("myStatus")).toString() == u"declined") continue;
        qint64 end = qint64(o.value(QStringLiteral("end")).toDouble());
        if (o.value(QStringLiteral("allDay")).toBool()) {
            const QDate last = QDate::fromString(o.value(QStringLiteral("endDate")).toString(), Qt::ISODate);   // the day after
            if (last.isValid()) end = QDateTime(last, QTime(0, 0), now.timeZone()).toSecsSinceEpoch();
        }
        if (end <= n) continue;   // over
        list << o;
    }
    // Soonest first; on one day, the all-day ones first
    std::stable_sort(list.begin(), list.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a.value(QStringLiteral("start")).toDouble() < b.value(QStringLiteral("start")).toDouble();
    });
    QVariantList out;
    for (const QVariantMap &o : std::as_const(list)) {
        QString title = o.value(QStringLiteral("summary")).toString().simplified();
        if (title.isEmpty()) title = tr("(No title)");
        QString color = o.value(QStringLiteral("color")).toString();
        if (!QColor::isValidColorName(color)) color = QStringLiteral("#2563EB");
        out << QVariantMap{{"title", title}, {"when", whenWords(o, now, h24)}, {"color", color}};
        if (out.size() == 5) break;
    }
    return out;
}

void Feeds::askCalendar()
{
    if (!m_pim) return;
    const QDateTime now = QDateTime::currentDateTime();
    m_calendarDay = now.date();
    const qint64 from = QDateTime(now.date(), QTime(0, 0)).toSecsSinceEpoch();
    const qint64 to = from + 8 * 24 * 3600;
    QPointer<Feeds> self(this);
    m_pim->ask(QStringLiteral("occurrences"), QJsonObject{{"from", double(from)}, {"to", double(to)}}, [self](const QJsonObject &answer) {
        if (!self) return;
        const bool ready = !answer.contains(QStringLiteral("error"));
        const QVariantList list = ready ? nextFive(answer.value(QStringLiteral("occurrences")).toArray().toVariantList(), QDateTime::currentDateTime(), timeTwentyFour())
                                        : QVariantList();
        const QString state = ready ? QStringLiteral("ok") : QStringLiteral("off");
        if (list == self->m_calendar && state == self->m_calendarState) return;
        self->m_calendar = list;
        self->m_calendarState = state;
        emit self->calendarChanged();
        self->push("calendar", self->m_calendar);
    });
}

// ---- clocks -----------------------------------------------------------------------

void Feeds::tickClocks()
{
    const QDateTime now = QDateTime::currentDateTime();
    const bool h24 = timeTwentyFour();
    QVariantList world;
    if (m_clocksClient) {
        for (const QVariant &v : m_clocksClient->state().value(QStringLiteral("world")).toList()) {
            const QVariantMap p = v.toMap();
            if (p.value(QStringLiteral("panel")) == false) continue;
            const QTimeZone z(p.value(QStringLiteral("tz")).toString().toUtf8());
            const QDateTime there = z.isValid() ? now.toTimeZone(z) : now;
            const qint64 dayDiff = now.date().daysTo(there.date());
            const int rel = there.offsetFromUtc() - now.offsetFromUtc();
            QString relWords;
            if (rel) {
                const int a = qAbs(rel) / 60;
                const QString amount = a % 60 ? QStringLiteral("%1:%2").arg(a / 60).arg(a % 60, 2, 10, QLatin1Char('0')) : QString::number(a / 60);
                relWords = zirah::language::digits((rel > 0 ? tr("+%1 h") : tr("−%1 h")).arg(amount));
            }
            world << QVariantMap{{"name", p.value(QStringLiteral("name"))}, {"time", clockTime(there.time(), h24)}, {"ampm", clockAmPm(there.time(), h24)},
                                 {"day", dayDiff > 0 ? tr("Tomorrow") : dayDiff < 0 ? tr("Yesterday") : QString()}, {"rel", relWords}};
        }
    }
    m_clocks = {{"time", clockTime(now.time(), h24)}, {"ampm", clockAmPm(now.time(), h24)},
                {"date", zirah::language::date(now.date(), QStringLiteral("dddd d MMMM"))}, {"world", world}};
    emit clocksChanged();
    // On the next minute's turn
    const int msLeft = 60000 - (now.time().second() * 1000 + now.time().msec());
    m_minute.start(qMax(200, msLeft + 50));
    // The calendar's words ("Tomorrow") change at midnight too
    if (m_pim && m_calendarDay != now.date()) askCalendar();
}

// ---- notes ------------------------------------------------------------------------

QString Feeds::notesFolder()
{
    const QString conf = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/notes.conf");
    const QString f = QSettings(conf, QSettings::IniFormat).value(QStringLiteral("files/lastFolder")).toString();
    if (!f.isEmpty() && QFileInfo(f).isDir()) return f;
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QFileInfo(docs).isDir() ? docs : QDir::homePath();
}

QVariantMap Feeds::newestNote(const QString &folder, const QDateTime &now, bool h24)
{
    QDir dir(folder);
    const QFileInfoList files = dir.entryInfoList({QStringLiteral("*.txt"), QStringLiteral("*.md"), QStringLiteral("*.TXT"), QStringLiteral("*.MD")},
                                                  QDir::Files | QDir::Readable, QDir::Time);
    QVariantMap note{{"has", false}, {"folder", dir.dirName()}};
    for (const QFileInfo &fi : files) {
        if (fi.fileName().startsWith(u'.') || fi.size() > (8 << 20)) continue;
        const QString name = fi.completeBaseName();
        const bool md = fi.suffix().compare(QLatin1String("md"), Qt::CaseInsensitive) == 0;
        // Its first lines, as they'd be read: no Markdown marks in front
        QStringList lines;
        const QStringList all = QString::fromUtf8(slurp(fi.filePath(), 4096)).split(u'\n');
        for (int i = 0; i < all.size() && lines.size() < 6; ++i) {
            QString l = all[i];
            if (i == all.size() - 1 && all.size() > 1 && fi.size() > 4096) break;   // cut off mid-line
            l = l.trimmed();
            if (md) {
                static const QRegularExpression heading(QStringLiteral("^#{1,6}\\s+"));
                l.remove(heading);
                if (l.startsWith(QLatin1String("- [ ] ")) || l.startsWith(QLatin1String("* [ ] "))) l = QStringLiteral("☐ ") + l.mid(6);
                else if (l.startsWith(QLatin1String("- [x] ")) || l.startsWith(QLatin1String("- [X] "))) l = QStringLiteral("☑ ") + l.mid(6);
                else if (l.startsWith(QLatin1String("- ")) || l.startsWith(QLatin1String("* "))) l = QStringLiteral("• ") + l.mid(2);
            }
            if (l.isEmpty() && lines.isEmpty()) continue;
            if (lines.isEmpty() && l.compare(name, Qt::CaseInsensitive) == 0) continue;   // its name again
            lines << l;
        }
        while (!lines.isEmpty() && lines.last().isEmpty()) lines.removeLast();
        const QDateTime changed = fi.lastModified();
        note = {{"has", true}, {"name", name}, {"text", lines.join(u'\n')}, {"path", fi.absoluteFilePath()}, {"folder", dir.dirName()},
                {"when", changed.date() == now.date() || changed.date().daysTo(now.date()) == 1
                             ? dayAndTime(changed.date(), now.date(), clockFull(changed.time(), h24)) : dayWord(changed.date(), now.date())}};
        break;
    }
    return note;
}

void Feeds::readNotes()
{
    if (!m_notesWatch) return;
    const QString folder = notesFolder();
    const QString conf = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/notes.conf");
    const QVariantMap n = newestNote(folder, QDateTime::currentDateTime(), timeTwentyFour());
    // Watched: the folder (new, removed, saved by renaming), the note itself (written in place), Notes' settings (another folder)
    if (!m_notesWatch->files().isEmpty()) m_notesWatch->removePaths(m_notesWatch->files());
    if (!m_notesWatch->directories().isEmpty()) m_notesWatch->removePaths(m_notesWatch->directories());
    m_notesWatch->addPath(folder);
    if (QFileInfo::exists(conf)) m_notesWatch->addPath(conf);
    const QString path = n.value(QStringLiteral("path")).toString();
    if (!path.isEmpty()) m_notesWatch->addPath(path);
    m_notesFolder = folder;
    if (n == m_notes) return;
    m_notes = n;
    emit notesChanged();
}

// ---- the photo frame --------------------------------------------------------------

void Feeds::scanPictures()
{
    m_pictures.clear();
    m_picturesScanned = QDateTime::currentDateTimeUtc();
    const QString root = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (root.isEmpty() || !QFileInfo(root).isDir()) return;
    QDirIterator it(root, kPictureTypes, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
    int looked = 0;
    while (it.hasNext() && looked < 20000 && m_pictures.size() < 4000) {
        const QString path = it.next();
        ++looked;
        const QString rel = path.mid(root.size());
        // Not hidden folders, not screenshots (Zirah Screenshot keeps them in Pictures/Screenshots)
        if (rel.contains(QLatin1String("/.")) || rel.startsWith(QLatin1String("/Screenshots/"))) continue;
        if (it.fileInfo().size() < 20 * 1024) continue;   // icons and thumbnails
        m_pictures << path;
    }
}

void Feeds::nextPhoto()
{
    if (!wants("photos")) return;
    if (m_pictures.isEmpty() || m_picturesScanned.secsTo(QDateTime::currentDateTimeUtc()) > 3600) scanPictures();
    QString pick;
    for (int tries = 0; tries < 8 && !m_pictures.isEmpty(); ++tries) {
        pick = m_pictures.at(QRandomGenerator::global()->bounded(qsizetype(m_pictures.size())));
        if (pick != m_photoPath && QFileInfo::exists(pick)) break;
    }
    QVariantMap p{{"has", false}};
    if (!pick.isEmpty() && QFileInfo::exists(pick)) {
        const QString root = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
        const QFileInfo fi(pick);
        // In a folder of its own: the folder's name ("Hunza, last summer"); else the file's
        const bool inFolder = QDir(fi.absolutePath()) != QDir(root);
        p = {{"has", true}, {"url", QUrl::fromLocalFile(pick).toString()}, {"caption", inFolder ? fi.dir().dirName() : fi.completeBaseName()}};
    }
    m_photoPath = p.value(QStringLiteral("has")).toBool() ? pick : QString();
    if (p == m_photo) return;
    m_photo = p;
    emit photoChanged();
}

// ---- pictures ---------------------------------------------------------------------

void Feeds::sample(const QString &photo)
{
    m_sample = true;
    m_batteryTimer.stop(); m_cpuTimer.stop(); m_calendarTimer.stop(); m_minute.stop(); m_photoTimer.stop();
    auto n = [](const QString &s) { return zirah::language::digits(s); };
    m_battery = {{"present", true}, {"percent", 64}, {"charging", false}};
    m_power = {{"full", false}, {"onBattery", true}, {"left", n(tr("%1 left").arg(tr("%1 h %2 min").arg(3).arg(12)))}};
    QVariantList history;
    for (int v : {12, 18, 9, 22, 35, 28, 14, 11, 19, 42, 38, 24, 16, 13, 21, 30, 26, 17, 12, 15, 23, 19, 14, 27, 33, 25, 18, 14, 16, 14}) history << v;
    m_computer = {{"cpu", 14}, {"cpuHistory", history}, {"memoryUsed", 3.1e9}, {"memoryTotal", 8.0e9}};
    QVariantList hours;
    const char *glyphs[] = {"sun", "sun", "partly", "night", "night"};
    for (int i = 0; i < 5; ++i)
        hours << QVariantMap{{"hour", n(QStringLiteral("%1").arg(14 + i))}, {"temp", 21 - i}, {"glyph", QString::fromLatin1(glyphs[i])}};
    m_weather = {{"place", QStringLiteral("Lahore")}, {"now", 21}, {"sky", wx::wordsOf(QStringLiteral("clearsky_day"))}, {"high", 24}, {"low", 11},
                 {"glyph", QStringLiteral("sun")}, {"hours", hours}};
    m_weatherPlace = true;
    m_calendar = {QVariantMap{{"title", QStringLiteral("Dentist")}, {"when", n(tr("Today, %1").arg(QStringLiteral("16:30")))}, {"color", QStringLiteral("#e5484d")}},
                  QVariantMap{{"title", QStringLiteral("Cricket with Ali")}, {"when", tr("Tomorrow")}, {"color", QStringLiteral("#30a46c")}},
                  QVariantMap{{"title", QStringLiteral("Rent")}, {"when", QStringLiteral("Wednesday, 9:00")}, {"color", QStringLiteral("#3e63dd")}}};
    m_calendarState = QStringLiteral("ok");
    QVariantList world{QVariantMap{{"name", QStringLiteral("London")}, {"time", n(QStringLiteral("13:42"))}, {"ampm", QString()}, {"day", QString()}, {"rel", n(tr("−%1 h").arg(5))}},
                       QVariantMap{{"name", QStringLiteral("Tokyo")}, {"time", n(QStringLiteral("22:42"))}, {"ampm", QString()}, {"day", QString()}, {"rel", n(tr("+%1 h").arg(4))}}};
    m_clocks = {{"time", n(QStringLiteral("18:42"))}, {"ampm", QString()},
                {"date", zirah::language::date(QDate(2026, 12, 21), QStringLiteral("dddd d MMMM"))}, {"world", world}};
    m_notes = {{"has", true}, {"name", QStringLiteral("Shopping")}, {"text", QStringLiteral("☐ Milk\n☐ Bread\n☑ Tea\n• Call the plumber")},
               {"folder", QStringLiteral("Notes")}, {"when", n(tr("Today, %1").arg(QStringLiteral("17:05")))}};
    m_photo = photo.isEmpty() ? QVariantMap{{"has", false}}
                              : QVariantMap{{"has", true}, {"url", QUrl::fromLocalFile(photo).toString()}, {"caption", QStringLiteral("Hunza, last summer")}};
    emit batteryChanged(); emit computerChanged(); emit weatherChanged(); emit calendarChanged();
    emit clocksChanged(); emit notesChanged(); emit photoChanged();
    push("battery", m_battery); push("computer", m_computer); push("weather", m_weather); push("calendar", m_calendar);
}
