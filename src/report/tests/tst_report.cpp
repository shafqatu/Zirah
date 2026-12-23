// SPDX-License-Identifier: GPL-3.0-or-later
// The weekly report's counting (../CONTRACT.md): weeks and their borders, time
// zones and clock changes, days the computer was off, the first week, what's
// new, what's never written down, and what's forgotten when. And the security
// service's side of it: each person gets only their own apps' and the system's
// traffic. Sources are made-up files; nothing of this computer's is read.
#include "count.h"
#include "netfilter.h"
#include "traffic.h"
#include "words.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sys/xattr.h>
#include <unistd.h>

using namespace weekly;

static QList<QByteArray> g_conntrack;
namespace netfilter { QList<QByteArray> conntrack() { return g_conntrack; } }

static QDate D(const char *s) { return QDate::fromString(QLatin1String(s), Qt::ISODate); }
static QDateTime T(const char *s) { return QDateTime::fromString(QLatin1String(s), Qt::ISODate); }
static void zone(const char *tz) { ::setenv("TZ", tz, 1); ::tzset(); }

static QJsonObject site(const QString &host, const QString &ip, double bytes, int count = 1, int denied = 0, const QString &why = {}, double up = 0)
{
    return {{"host", host}, {"ip", ip}, {"port", 443}, {"proto", "tcp"}, {"bytes", bytes}, {"up", up}, {"count", count}, {"denied", denied}, {"why", why}};
}
static QJsonObject app(const QString &key, const QString &name, const QString &kind, const QJsonArray &sites)
{
    double bytes = 0;
    for (const QJsonValue &s : sites) bytes += s.toObject().value("bytes").toDouble();
    return {{"key", key}, {"name", name}, {"icon", ""}, {"kind", kind}, {"system", key == "system"}, {"bytes", bytes}, {"sites", sites}};
}

/** A made-up computer: a home folder and the records the counting reads. */
class Pretend
{
public:
    Pretend() : store(home.path()) { qputenv("ZIRAH_WEEKLY_SOURCES", sources.path().toLocal8Bit()); qputenv("ZIRAH_WEEKLY_HOME", home.path().toLocal8Bit()); }
    ~Pretend() { qunsetenv("ZIRAH_WEEKLY_SOURCES"); qunsetenv("ZIRAH_WEEKLY_HOME"); }
    void put(const QString &name, const QJsonDocument &d)
    {
        QFile f(sources.filePath(name));
        if (f.open(QIODevice::WriteOnly)) f.write(d.toJson());
    }
    void net(const QDate &d, const QJsonArray &apps) { put("net-" + d.toString(Qt::ISODate) + ".json", QJsonDocument(QJsonObject{{"date", d.toString(Qt::ISODate)}, {"known", true}, {"apps", apps}})); }
    Round run(const QString &when)
    {
        now.insert("now", when);
        if (!now.contains("boot")) now.insert("boot", "boot-1");
        put("now.json", QJsonDocument(now));
        Gather g;
        return count(store, g);
    }
    QString everything() const     // every file it wrote, as one text
    {
        QString all;
        QDirIterator it(home.path(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) { QFile f(it.next()); if (f.open(QIODevice::ReadOnly)) all += QString::fromUtf8(f.readAll()); }
        return all;
    }
    QTemporaryDir home, sources;
    Store store;
    QJsonObject now;
};

static QJsonObject appIn(const QJsonObject &sum, const QString &key)
{
    for (const QJsonValue &v : sum.value("net").toObject().value("apps").toArray()) if (v.toObject().value("key") == key) return v.toObject();
    return {};
}

class TestReport : public QObject
{
    Q_OBJECT
private slots:
    void init() { zone("Europe/Berlin"); }

    void weekBorders()
    {
        QCOMPARE(Week::of(D("2026-12-21")).key(), QStringLiteral("2026-W52"));
        QCOMPARE(Week::of(D("2026-12-27")).key(), QStringLiteral("2026-W52"));   // Sunday
        QCOMPARE(Week::of(D("2026-12-28")).key(), QStringLiteral("2026-W53"));   // Monday
        QCOMPARE(Week::of(D("2027-01-03")).key(), QStringLiteral("2026-W53"));   // the new year, the old week
        QCOMPARE(Week::of(D("2027-01-04")).key(), QStringLiteral("2027-W01"));
        QCOMPARE(Week::of(D("2024-12-30")).key(), QStringLiteral("2025-W01"));
        const Week w = Week::fromKey("2026-W53");
        QCOMPARE(w.monday(), D("2026-12-28"));
        QCOMPARE(w.sunday(), D("2027-01-03"));
        QCOMPARE(w.after().key(), QStringLiteral("2027-W01"));
        QCOMPARE(w.after().before().key(), w.key());
        for (QDate d = D("2020-01-01"); d < D("2032-01-01"); d = d.addDays(1)) {
            const Week x = Week::of(d);
            QVERIFY(x.monday() <= d && d <= x.sunday() && x.monday().dayOfWeek() == 1);
            QCOMPARE(Week::fromKey(x.key()).monday(), x.monday());
        }
        for (const char *bad : {"", "2027-W53", "2026-W00", "2026-W54", "2026-52", "../../x", "2026-W5x"}) QVERIFY2(!Week::fromKey(QLatin1String(bad)).valid(), bad);
        // On Monday the last week is the one that ended yesterday, all week long
        QCOMPARE(lastWeek(D("2026-12-28")).key(), QStringLiteral("2026-W52"));
        QCOMPARE(lastWeek(D("2027-01-03")).key(), QStringLiteral("2026-W52"));
        QCOMPARE(lastWeek(D("2027-01-04")).key(), QStringLiteral("2026-W53"));
    }

    void sites()
    {
        QCOMPARE(siteOf("files.quickshare.example"), QStringLiteral("quickshare.example"));
        QCOMPARE(siteOf("www.shop.co.uk"), QStringLiteral("shop.co.uk"));
        QCOMPARE(siteOf("someone.github.io"), QStringLiteral("someone.github.io"));
        QCOMPARE(siteOf("192.0.2.7"), QStringLiteral("192.0.2.7"));
        QCOMPARE(siteOf("2001:db8::1"), QStringLiteral("2001:db8::1"));
        QVERIFY(isMaker("news.tinytasks.example", "windows:tinytasks", "Tiny Tasks"));
        QVERIFY(isMaker("edge.slack.com", "flatpak:com.slack.Slack", "Slack"));
        QVERIFY(!isMaker("github.com", "flatpak:io.github.someone.Paint", "Paint"));
        QVERIFY(!isMaker("quickshare.example", "windows:tinytasks", "Tiny Tasks"));
        QVERIFY(!isMaker("192.0.2.7", "windows:tinytasks", "Tiny Tasks"));
    }

    void kindsOfApps()
    {
        QCOMPARE(classOf("app:firefox-esr", "app", "Firefox", {}), QStringLiteral("browser"));
        QCOMPARE(classOf("flatpak:org.example.Orbit", "flatpak", "Orbit", {"Network", "WebBrowser"}), QStringLiteral("browser"));
        QCOMPARE(classOf("windows:chrome", "app", "Google Chrome", {}), QStringLiteral("browser"));
        QCOMPARE(classOf("exe:/opt/brave.com/brave/brave", "app", "Brave", {}), QStringLiteral("browser"));
        QCOMPARE(classOf("windows:operations", "app", "Operations", {}), QStringLiteral("app"));
        QCOMPARE(classOf("site:whatsapp", "site", "WhatsApp", {}), QStringLiteral("web"));
        QCOMPARE(classOf("app:org.zirah.Mail", "app", "Mail", {}), QStringLiteral("mail"));
        QCOMPARE(classOf("exe:/usr/bin/zirah-pim", "program", "zirah-pim", {}), QStringLiteral("mail"));
        QCOMPARE(classOf("app:org.zirah.Downloads", "app", "Downloads", {}), QStringLiteral("chosen"));
        QCOMPARE(classOf("container:/boxes/deb", "container", "Debian", {}), QStringLiteral("chosen"));
        QCOMPARE(classOf("tool:/usr/bin/curl", "program", "curl", {}), QStringLiteral("chosen"));
        QCOMPARE(classOf("windows-once:9/setup.exe", "once", "setup.exe", {}), QStringLiteral("chosen"));
        QCOMPARE(classOf("zirah:clouds", "app", "Files", {}), QStringLiteral("cloud"));
        QCOMPARE(classOf("system", "system", "Zirah", {}), QStringLiteral("zirah"));
        QCOMPARE(classOf("zirah:notes", "app", "Notes", {}), QStringLiteral("chosen"));
        QCOMPARE(classOf("windows:tinytasks", "app", "Tiny Tasks", {}), QStringLiteral("app"));
    }

    void usesAndClockChanges()
    {
        // One past midnight is split between its two days
        const QJsonArray over{QJsonObject{{"what", "mic"}, {"app", "Recorder"}, {"from", "2026-12-22T23:50:00"}, {"to", "2026-12-23T00:20:00"}}};
        auto a = usesOn(D("2026-12-22"), over, T("2026-12-24T09:00:00")), b = usesOn(D("2026-12-23"), over, T("2026-12-24T09:00:00"));
        QCOMPARE(a.size(), 1); QCOMPARE(a.first().secs, 600);
        QCOMPARE(b.size(), 1); QCOMPARE(b.first().secs, 1200);
        QVERIFY(usesOn(D("2026-12-24"), over, T("2026-12-24T09:00:00")).isEmpty());
        // Summer time ends on 25 October 2026 at 3:00: 02:50 to 02:10 is 20 minutes, not minus 40
        const QJsonArray back{QJsonObject{{"what", "camera"}, {"app", "Firefox"}, {"from", "2026-10-25T02:50:00"}, {"to", "2026-10-25T02:10:00"}}};
        a = usesOn(D("2026-10-25"), back, T("2026-10-26T09:00:00"));
        QCOMPARE(a.size(), 1); QCOMPARE(a.first().secs, 1200);
        // It begins on 29 March at 2:00: 01:50 to 03:10 is 20 minutes
        const QJsonArray on{QJsonObject{{"what", "camera"}, {"app", "Firefox"}, {"from", "2026-03-29T01:50:00"}, {"to", "2026-03-29T03:10:00"}}};
        a = usesOn(D("2026-03-29"), on, T("2026-03-30T09:00:00"));
        QCOMPARE(a.size(), 1); QCOMPARE(a.first().secs, 1200);
        // Nonsense (the clock was set back by a day) never counts below nothing
        const QJsonArray odd{QJsonObject{{"what", "mic"}, {"app", "Recorder"}, {"from", "2026-12-22T10:00:00"}, {"to", "2026-12-21T10:00:00"}}};
        a = usesOn(D("2026-12-22"), odd, T("2026-12-24T09:00:00"));
        QVERIFY(a.isEmpty() || a.first().secs == 0);
        // Still on: until the log was last written. Sounds aren't counted at all
        const QJsonArray going{QJsonObject{{"what", "screen"}, {"app", "Recorder"}, {"from", "2026-12-22T10:00:00"}, {"to", ""}},
                               QJsonObject{{"what", "sound"}, {"app", "Audio"}, {"from", "2026-12-22T10:00:00"}, {"to", ""}}};
        a = usesOn(D("2026-12-22"), going, T("2026-12-22T10:30:00"));
        QCOMPARE(a.size(), 1); QCOMPARE(a.first().secs, 1800);
        // Where summer time begins at midnight (Beirut, 29 March 2026), the day starts at 1:00
        zone("Asia/Beirut");
        const QJsonArray night{QJsonObject{{"what", "mic"}, {"app", "Recorder"}, {"from", "2026-03-28T23:50:00"}, {"to", "2026-03-29T01:10:00"}}};
        int all = 0;
        for (const char *d : {"2026-03-28", "2026-03-29"}) for (const Use &u : usesOn(D(d), night, T("2026-03-30T09:00:00"))) all += u.secs;
        QCOMPARE(all, 1200);
    }

    // "Used the camera for the first time" needs weeks to say it from
    void firstTime()
    {
        const Week w = Week::of(QDate(2026, 12, 21));
        auto with = [&](int before, const QSet<QString> &known = {}) {
            QHash<QDate, QJsonObject> days;
            for (int i = -before; i < 7; ++i) {
                QJsonArray used;
                if (i == 4) used.append(QJsonObject{{"what", "camera"}, {"app", "Firefox"}, {"from", "2026-12-25T15:02:00"}, {"secs", 2880}});
                const QDate d = w.monday().addDays(i);
                days.insert(d, QJsonObject{{"v", 1}, {"date", d.toString(Qt::ISODate)}, {"parts", QJsonArray{"used"}}, {"used", used}});
            }
            return sumWeek(w, days, 0, known).value("looks").toArray();
        };
        QCOMPARE(with(8).size(), 0);
        QCOMPARE(with(20).size(), 0);
        QCOMPARE(with(21).size(), 1);
        QCOMPARE(with(28).first().toObject().value("id").toString(), QString("used|Firefox"));
        QCOMPARE(with(28, {"camera|Firefox"}).size(), 0);      // it was on in the summer
    }

    void doctorsCheckUp()
    {
        // Zirah Doctor's monthly check-up only adds to "Worth a look", and only when it found something
        const Week w = Week::fromKey("2027-W01");
        auto weekWith = [&](const QJsonObject &doctor, const QJsonObject &before = {}) {
            DaySources s;
            s.day = w.monday().addDays(1); s.now = QDateTime(w.monday().addDays(8), QTime(9, 0)); s.over = true; s.parts = {"computer"};
            s.doctor = doctor;
            QHash<QDate, QJsonObject> days;
            days.insert(s.day, sumDay(s, before));
            for (const QJsonValue &v : sumWeek(w, days).value("looks").toArray())
                if (v.toObject().value("kind").toString() == "doctor") return v.toObject();
            return QJsonObject();
        };
        const QJsonObject found{{"n", 2}, {"titles", QJsonArray{"The disk is 95% full", "No backup for 23 days"}}};
        const QJsonObject look = weekWith(found);
        QCOMPARE(look.value("n").toInt(), 2);
        QCOMPARE(look.value("day").toInt(), 1);
        QCOMPARE(look.value("titles").toArray().size(), 2);
        QVERIFY(weekWith({{"n", 0}, {"titles", QJsonArray{}}}).isEmpty());   // all fixed since, or all fine
        QVERIFY(weekWith({}).isEmpty());                                       // no check-up that day
        // A later count of the same day keeps what the morning's count saw
        QCOMPARE(weekWith({}, {{"computer", QJsonObject{{"doctor", found}}}}).value("n").toInt(), 2);

        // From Doctor's own file: only the monthly one, less what was put off or fixed since
        Pretend p;
        QDir(p.sources.path()).mkpath("doctor");
        const qint64 at = QDateTime(D("2026-12-22"), QTime(11, 5)).toSecsSinceEpoch();
        const auto finding = [](const char *id, const char *title) { return QJsonObject{{"id", id}, {"title", title}, {"tone", "warn"}}; };
        p.put("doctor/checkups.json", QJsonDocument(QJsonObject{{"checkups", QJsonArray{
            QJsonObject{{"when", double(at + 3600)}, {"monthly", false}, {"findings", QJsonArray{finding("a", "Asked for by hand")}}},
            QJsonObject{{"when", double(at)}, {"monthly", true}, {"later", QJsonArray{"b"}}, {"fixed", QJsonArray{"c"}},
                        {"findings", QJsonArray{finding("a", "The disk is 95% full"), finding("b", "Put off"), finding("c", "Fixed"), finding("d", "No backup for 23 days")}}}}}}));
        for (QDate d = D("2026-12-14"); d <= D("2026-12-27"); d = d.addDays(1)) p.net(d, {});
        p.run("2026-12-20T18:00:00");                    // the first round: W52 is the first whole week
        p.run("2026-12-28T08:00:00");
        QJsonObject seen;
        for (const auto &k : p.store.weeks())
            for (const QJsonValue &v : p.store.week(k).value("looks").toArray())
                if (v.toObject().value("kind") == "doctor") seen = v.toObject();
        QCOMPARE(seen.value("n").toInt(), 2);
        QCOMPARE(seen.value("titles").toArray(), (QJsonArray{"The disk is 95% full", "No backup for 23 days"}));
        QCOMPARE(seen.value("id").toString(), QStringLiteral("doctor|2026-W52"));
        // And the words: its button opens Doctor's results
        QVariantMap strip;
        const Week w52 = Week::fromKey("2026-W52");
        for (const QVariant &v : Words::report(w52, p.store.week(w52), {}).value("strips").toList())
            if (v.toMap().value("open").toString().contains("org.zirah.Doctor")) strip = v.toMap();
        QCOMPARE(strip.value("open").toString(), QStringLiteral("app:org.zirah.Doctor --results"));
        QCOMPARE(strip.value("title").toString(), QStringLiteral("The monthly check-up found 2 things worth a look"));
        QVERIFY(strip.value("text").toString().startsWith("The disk is 95% full; No backup for 23 days."));
        QCOMPARE(strip.value("mark").toString(), QStringLiteral("steth"));
    }

    void backupsByLocalDay()
    {
        // The same moment is another day elsewhere
        DaySources s;
        s.day = D("2026-12-22"); s.now = T("2026-12-24T09:00:00"); s.over = true; s.parts = {"files"};
        const qint64 at = QDateTime(QDate(2026, 12, 22), QTime(23, 30), QTimeZone::utc()).toSecsSinceEpoch();
        s.backup = {{"on", true}, {"times", QJsonArray{at}}};
        zone("UTC");
        QCOMPARE(sumDay(s).value("files").toObject().value("backup").toString(), QStringLiteral("ok"));
        zone("Asia/Karachi");
        QCOMPARE(sumDay(s).value("files").toObject().value("backup").toString(), QStringLiteral("none"));
        s.day = D("2026-12-23");
        QCOMPARE(sumDay(s).value("files").toObject().value("backup").toString(), QStringLiteral("ok"));
        // The drive wasn't there: the backup's own note says so
        s.day = D("2026-12-21");
        s.backup.insert("missed", QJsonObject{{"2026-12-21", "away"}});
        QCOMPARE(sumDay(s).value("files").toObject().value("backup").toString(), QStringLiteral("away"));
        // One made and thinned away since was still made
        QCOMPARE(sumDay(s, {{"files", QJsonObject{{"backup", "ok"}}}}).value("files").toObject().value("backup").toString(), QStringLiteral("ok"));
    }

    void firstWeek()
    {
        Pretend p;
        // Installed on a Wednesday: that week isn't whole, the next one is
        for (QDate d = D("2026-12-09"); d <= D("2026-12-20"); d = d.addDays(1)) p.net(d, {app("app:firefox-esr", "Firefox", "app", {site("news.example", "192.0.2.1", 5e6)})});
        p.run("2026-12-09T18:00:00");
        QVERIFY(p.store.weeks().isEmpty());
        p.run("2026-12-14T08:00:00");                    // the first Monday: still nothing to tell
        QVERIFY(p.store.weeks().isEmpty());
        p.run("2026-12-20T23:30:00");
        QVERIFY(p.store.weeks().isEmpty());               // Sunday isn't over
        p.run("2026-12-21T07:00:00");
        QCOMPARE(p.store.weeks().size(), 1);
        QCOMPARE(p.store.weeks().first().key(), QStringLiteral("2026-W51"));
        const QJsonObject w = p.store.week(p.store.weeks().first());
        QCOMPARE(w.value("net").toObject().value("bytes").toDouble(), 35e6);
        // A quiet one: an app that only just came is never called odd
        QVERIFY(w.value("looks").toArray().isEmpty());
        // First counted on a Monday: that very week gets a report
        Pretend q;
        q.run("2026-12-14T10:00:00");
        q.run("2026-12-21T07:00:00");
        QCOMPARE(q.store.weeks().size(), 1);
    }

    void offOnMonday()
    {
        // The camera's log goes back 8 days. A call on Tuesday the 1st, its day counted as it
        // ended; then the computer is off from Saturday until Wednesday the 16th
        Pretend p;
        p.run("2026-11-30T08:00:00");
        p.put("privacy-log.json", QJsonDocument(QJsonArray{QJsonObject{{"what", "camera"}, {"app", "Firefox"}, {"from", "2026-12-01T10:00:00"}, {"to", "2026-12-01T10:48:00"}}}));
        p.net(D("2026-12-01"), {app("app:firefox-esr", "Firefox", "app", {site("call.example", "192.0.2.1", 9e8)})});
        p.run("2026-12-02T09:00:00");
        p.run("2026-12-04T22:00:00");
        p.put("privacy-log.json", QJsonDocument(QJsonArray()));      // the shell threw it away since
        p.run("2026-12-16T09:00:00");
        const QJsonObject w = p.store.week(Week::fromKey("2026-W49"));
        QVERIFY(!w.isEmpty());
        QCOMPARE(w.value("used").toObject().value("camera").toArray().at(1).toInt(), 2880);
        QCOMPARE(w.value("net").toObject().value("apps").toArray().size(), 1);
        // The days it was off are days without anything, not missing numbers
        QCOMPARE(w.value("days").toArray().at(1).toBool(), true);
        QCOMPARE(w.value("days").toArray().at(6).toBool(), false);
        // And the week it was off all along is there too, empty
        QVERIFY(!p.store.week(Week::fromKey("2026-W50")).isEmpty());
        QCOMPARE(p.store.week(Week::fromKey("2026-W50")).value("net").toObject().value("online").toInt(), 0);
        QVERIFY(p.store.week(Week::fromKey("2026-W51")).isEmpty());   // this week isn't over
    }

    void serviceWasAway()
    {
        // A day the security service didn't answer is asked for again, for three days
        DaySources s;
        s.day = D("2026-12-22"); s.now = T("2026-12-23T09:00:00"); s.over = true; s.parts = {"went", "stopped"};
        QCOMPARE(sumDay(s).value("whole").toBool(), false);
        s.net = {{"date", "2026-12-22"}, {"apps", QJsonArray()}};
        QCOMPARE(sumDay(s).value("whole").toBool(), true);
        s.net = {}; s.now = T("2026-12-29T09:00:00");
        QCOMPARE(sumDay(s).value("whole").toBool(), true);
    }

    void newPlaces()
    {
        Pretend p;
        const QString tiny = "windows:tinytasks";
        auto usual = [&] { return QJsonArray{site("tinytasks.example", "192.0.2.1", 3e6), site("sync.tinytasks.example", "192.0.2.2", 4e4)}; };
        for (QDate d = D("2026-11-30"); d <= D("2026-12-27"); d = d.addDays(1)) {
            QJsonArray sites = usual();
            if (d >= D("2026-12-22")) {
                sites.append(site("files.quickshare.example", "192.0.2.9", 3.1e6, 4, 0, {}, 3e6));
                sites.append(site("news.tinytasks.example", "192.0.2.3", 4e4));
                for (int i = 0; i < 9; ++i) sites.append(site(QStringLiteral("t%1.ads%1.example").arg(i), "192.0.2.50", 0, 6, 6, "list:trackers"));
            }
            QJsonArray browser{site(QStringLiteral("day%1.example").arg(d.dayOfYear()), "192.0.2.7", 2e9), site("ads0.example", "192.0.2.50", 0, 100, 100, "list:trackers")};
            p.net(d, {app(tiny, "Tiny Tasks", "app", sites), app("app:firefox-esr", "Firefox", "app", browser)});
        }
        p.now.insert("changed", QJsonObject{{tiny, "2026-12-22"}});
        for (QDate d = D("2026-11-30"); d <= D("2026-12-28"); d = d.addDays(1)) p.run(d.toString(Qt::ISODate) + "T20:00:00");
        const Week w = Week::fromKey("2026-W52");
        const QJsonObject week = p.store.week(w);
        const QJsonArray looks = week.value("looks").toArray();
        QCOMPARE(looks.size(), 1);
        const QJsonObject look = looks.first().toObject();
        QCOMPARE(look.value("id").toString(), "places|" + tiny);
        QCOMPARE(look.value("fresh").toInt(), 11);
        QCOMPARE(look.value("stopped").toInt(), 9);
        QCOMPARE(look.value("companies").toInt(), 9);
        QCOMPARE(look.value("tries").toInt(), 9 * 6 * 6);
        QCOMPARE(look.value("unknown").toInt(), 1);
        QCOMPARE(look.value("unknownUp").toDouble(), 18e6);
        QCOMPARE(look.value("usual").toInt(), 2);
        QCOMPARE(look.value("since").toString(), QStringLiteral("2026-12-22"));
        QCOMPARE(look.value("updated").toString(), QStringLiteral("2026-12-22"));
        const QJsonArray rows = look.value("rows").toArray();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.first().toObject().value("host").toString(), QStringLiteral("files.quickshare.example"));
        QVERIFY(rows.at(1).toObject().value("maker").toBool());
        const QJsonArray chart = look.value("chart").toArray();
        QCOMPARE(chart.size(), 10);
        QCOMPARE(chart.at(0).toObject().value("same").toInt(), 2);
        QCOMPARE(chart.at(3).toObject().value("open").toInt(), 0);        // Monday
        QCOMPARE(chart.at(4).toObject().value("open").toInt(), 2);        // Tuesday
        QCOMPARE(chart.at(4).toObject().value("stopped").toInt(), 9);
        // Companies over the whole week: nine, and the browser's is one of them
        QCOMPARE(week.value("net").toObject().value("companies").toInt(), 9);
        QCOMPARE(week.value("net").toObject().value("stopped").toInt(), 700 + 9 * 36);
        QCOMPARE(week.value("net").toObject().value("usualStopped").toInt(), 700);
        // The next week the same places aren't new any more
        for (QDate d = D("2026-12-28"); d <= D("2027-01-03"); d = d.addDays(1)) p.net(d, {app(tiny, "Tiny Tasks", "app", {site("files.quickshare.example", "192.0.2.9", 3e6), site("tinytasks.example", "192.0.2.1", 3e6)})});
        for (QDate d = D("2026-12-29"); d <= D("2027-01-04"); d = d.addDays(1)) p.run(d.toString(Qt::ISODate) + "T20:00:00");
        QVERIFY(p.store.week(Week::fromKey("2026-W53")).value("looks").toArray().isEmpty());

        // "It's fine" is remembered for the app, not for the week
        QVERIFY(!quiet(week, {}));
        QVERIFY(quiet(week, {{"places|" + tiny, QJsonObject{{"since", "2026-12-28"}}}}));

        // The words: four lines, and the strip
        const QVariantMap card = Words::card(w, week, {}, T("2026-12-28T09:05:00"));
        QCOMPARE(card.value("hello").toString(), QStringLiteral("Good morning."));
        QVERIFY(card.value("rows").toList().size() <= 4);
        QCOMPARE(card.value("rows").toList().first().toMap().value("text").toString(), QStringLiteral("2 apps went online. One went to new places."));
        const QVariantMap report = Words::report(w, week, {});
        QCOMPARE(report.value("headline").toString(), QStringLiteral("A calm week, with one thing to look at"));
        QCOMPARE(report.value("strips").toList().first().toMap().value("title").toString(), QStringLiteral("Since its update on Tuesday, Tiny Tasks goes to 11 new places"));
        QCOMPARE(report.value("strips").toList().first().toMap().value("text").toString(), QStringLiteral("9 were stopped. One of the others isn’t known, and got 18 MB."));
        const QVariantMap page = Words::look(w, week, "places|" + tiny);
        QCOMPARE(page.value("target").toString(), QStringLiteral("files.quickshare.example"));
        QCOMPARE(Words::report(w, week, {{"places|" + tiny, true}}).value("headline").toString(), QStringLiteral("A quiet week"));
    }

    void whatIsntNews()
    {
        // One more well-known service, or one more site of its own maker: not worth a word
        Pretend p;
        const QString key = "flatpak:com.example.Paint";
        for (QDate d = D("2026-11-30"); d <= D("2026-12-27"); d = d.addDays(1)) {
            QJsonArray sites{site("paint.example", "192.0.2.1", 3e6)};
            if (d >= D("2026-12-23")) { sites.append(site("github.com", "192.0.2.4", 1e6)); sites.append(site("cdn.paint.example", "192.0.2.5", 1e6)); }
            p.net(d, {app(key, "Paint", "flatpak", sites)});
        }
        for (QDate d = D("2026-11-30"); d <= D("2026-12-28"); d = d.addDays(1)) p.run(d.toString(Qt::ISODate) + "T20:00:00");
        QVERIFY(p.store.week(Week::fromKey("2026-W52")).value("looks").toArray().isEmpty());
        // An app that came this week goes to new places, naturally
        Pretend q;
        for (QDate d = D("2026-12-23"); d <= D("2026-12-27"); d = d.addDays(1)) q.net(d, {app(key, "Paint", "flatpak", {site(QStringLiteral("p%1.example").arg(d.day()), "192.0.2.1", 3e6)})});
        for (QDate d = D("2026-11-30"); d <= D("2026-12-28"); d = d.addDays(1)) q.run(d.toString(Qt::ISODate) + "T20:00:00");
        QVERIFY(q.store.week(Week::fromKey("2026-W52")).value("looks").toArray().isEmpty());
    }

    void neverWhichSites()
    {
        // What was opened in a browser, fetched, read or typed is never written down
        Pretend p;
        const QStringList secret{"clinic", "dating", "mybank", "203.0.113"};
        for (QDate d = D("2026-12-14"); d <= D("2026-12-20"); d = d.addDays(1))
            p.net(d, {app("app:firefox-esr", "Firefox", "app", {site("clinic.example", "192.0.2.1", 5e6), site("ads.example", "192.0.2.2", 0, 3, 3, "list:trackers")}),
                      app("app:org.zirah.Downloads", "Downloads", "app", {site("dating.example", "192.0.2.3", 5e6)}),
                      app("app:org.zirah.Mail", "Mail", "app", {site("imap.mybank.example", "192.0.2.4", 5e6)}),
                      app("site:teams", "Teams", "site", {site("clinic.example", "192.0.2.4", 5e6)}),
                      app("container:/boxes/deb", "Debian", "container", {site("", "203.0.113.9", 5e6)})});
        for (QDate d = D("2026-12-14"); d <= D("2026-12-21"); d = d.addDays(1)) p.run(d.toString(Qt::ISODate) + "T20:00:00");
        const QString all = p.everything();
        QVERIFY(all.contains("Firefox"));
        for (const QString &s : secret) QVERIFY2(!all.contains(s), qPrintable(s));
        const QJsonObject w = p.store.week(Week::fromKey("2026-W51"));
        QCOMPARE(appIn(w, "app:firefox-esr").value("bytes").toDouble(), 35e6);
        QVERIFY(!appIn(w, "app:firefox-esr").contains("places"));
        QCOMPARE(w.value("net").toObject().value("stopped").toInt(), 21);
        // Nor does the AI get any
        QVERIFY(!QString::fromUtf8(QJsonDocument::fromVariant(Words::forAi(Week::fromKey("2026-W51"), w, {})).toJson()).contains("clinic"));
        // The files are the person's alone
        QCOMPARE(QFile::permissions(p.store.weeksFolder() + "/2026-W51.json") & (QFile::ReadGroup | QFile::ReadOther | QFile::WriteGroup | QFile::WriteOther), QFile::Permissions());
        QCOMPARE(QFile::permissions(p.store.folder()) & (QFile::ReadGroup | QFile::ReadOther | QFile::ExeOther), QFile::Permissions());
    }

    void forgetting()
    {
        Pretend p;
        for (QDate d = D("2026-11-02"); d <= D("2026-11-08"); d = d.addDays(1)) p.net(d, {app("windows:tinytasks", "Tiny Tasks", "app", {site("tinytasks.example", "192.0.2.1", 3e6)})});
        for (QDate d = D("2026-11-02"); d <= D("2026-12-09"); d = d.addDays(1)) p.run(d.toString(Qt::ISODate) + "T20:00:00");
        const Week w = Week::fromKey("2026-W45");
        auto place = [&] { return appIn(p.store.week(w), "windows:tinytasks").value("places").toArray().first().toObject(); };
        // Last seen on 8 November: 30 days later the name is there, the day after it isn't
        p.run("2026-12-08T20:00:00");
        // (it ran up to 9 December above)
        QVERIFY(!place().contains("host"));
        QVERIFY(place().value("gone").toBool());
        QCOMPARE(place().value("bytes").toDouble(), 21e6);
        QVERIFY(!p.everything().contains("tinytasks.example"));
        QCOMPARE(appIn(p.store.week(w), "windows:tinytasks").value("name").toString(), QStringLiteral("Tiny Tasks"));
        // Exactly: a sum last seen 30 days ago keeps its names, 31 days ago it doesn't
        QJsonObject sum{{"week", "x"}, {"net", QJsonObject{{"apps", QJsonArray{QJsonObject{{"key", "a"}, {"places", QJsonArray{QJsonObject{{"host", "a.example"}, {"last", "2026-12-01"}, {"bytes", 5}}}}}}}}}};
        QVERIFY(!dropNames(sum, D("2026-12-31")));
        QVERIFY(dropNames(sum, D("2027-01-01")));
        QVERIFY(!dropNames(sum, D("2027-01-02")));      // once
        // Clearing the firewall's history takes every name at once
        Pretend q;
        q.net(D("2026-12-14"), {app("windows:tinytasks", "Tiny Tasks", "app", {site("tinytasks.example", "192.0.2.1", 3e6)})});
        q.run("2026-12-14T20:00:00");
        QVERIFY(q.everything().contains("tinytasks.example"));
        q.store.forgetNames(D("2026-12-14"));
        QVERIFY(!q.everything().contains("tinytasks.example"));
    }

    void aYear()
    {
        Pretend p;
        for (QDate d = D("2026-01-05"); d <= D("2027-01-25"); d = d.addDays(1)) p.run(d.toString(Qt::ISODate) + "T20:00:00");
        const QList<Week> weeks = p.store.weeks();
        QCOMPARE(weeks.first().key(), QStringLiteral("2027-W03"));
        QVERIFY(weeks.contains(Week::fromKey("2026-W04")));
        QVERIFY(!weeks.contains(Week::fromKey("2026-W01")));
        QVERIFY(weeks.size() <= kWeeksKept + 1 && weeks.size() >= 52);
        QVERIFY(p.store.days().size() <= kDayFiles + 1);
        // A deleted week stays deleted
        p.store.removeWeek(Week::fromKey("2027-W03"));
        p.store.changeSeen([](QJsonObject &o) { o.insert("gone", QJsonArray{"2027-W03"}); });
        p.run("2027-01-26T20:00:00");
        QVERIFY(p.store.week(Week::fromKey("2027-W03")).isEmpty());
    }

    void wrongClock()
    {
        Pretend p;
        for (QDate d = D("2026-11-02"); d <= D("2026-11-10"); d = d.addDays(1)) p.run(d.toString(Qt::ISODate) + "T20:00:00");
        QCOMPARE(p.store.weeks().size(), 1);
        // The battery is flat: 2031, or 2016, and the internet wasn't asked yet
        p.now.insert("clockChecked", false);
        QCOMPARE(p.run("2031-01-01T00:00:10").why, QStringLiteral("clock"));
        QCOMPARE(p.run("2016-01-01T00:00:10").why, QStringLiteral("clock"));
        QCOMPARE(p.store.weeks().size(), 1);
        QVERIFY(p.store.days().size() > 8);
        // A computer that's never online still counts, as long as the clock makes sense
        QCOMPARE(p.run("2026-11-11T20:00:00").why, QString());
        p.now.insert("clockChecked", true);
        // Travelling west across the date line: a day comes twice, nothing breaks
        zone("Pacific/Auckland");
        p.run("2026-11-13T08:00:00");
        zone("Pacific/Honolulu");
        QCOMPARE(p.run("2026-11-12T09:00:00").why, QString());
    }

    void choices()
    {
        // A part that's off isn't counted at all; "never" counts nothing
        Pretend p;
        p.store.saveSettings({"every", {"went", "used"}});
        p.net(D("2026-12-14"), {app("windows:tinytasks", "Tiny Tasks", "app", {site("tinytasks.example", "192.0.2.1", 3e6), site("ads.example", "192.0.2.2", 0, 5, 5, "list:trackers")})});
        p.put("privacy-log.json", QJsonDocument(QJsonArray{QJsonObject{{"what", "camera"}, {"app", "Firefox"}, {"from", "2026-12-14T10:00:00"}, {"to", "2026-12-14T10:48:00"}}}));
        p.run("2026-12-14T20:00:00");
        const QJsonObject day = p.store.day(D("2026-12-14"));
        QVERIFY(!day.contains("used"));
        QVERIFY(!p.everything().contains("tinytasks.example"));
        QVERIFY(!p.everything().contains("3000000"));
        QCOMPARE(appIn(day, "windows:tinytasks").value("stopped").toInt(), 5);
        Pretend q;
        q.store.saveSettings({"never", {}});
        q.net(D("2026-12-14"), {app("windows:tinytasks", "Tiny Tasks", "app", {site("tinytasks.example", "192.0.2.1", 3e6)})});
        QCOMPARE(q.run("2026-12-14T20:00:00").why, QStringLiteral("off"));
        QVERIFY(q.store.days().isEmpty());
        // Switched on again on a Thursday: the next whole week is the first
        q.store.saveSettings({"new", {}});
        q.run("2026-12-17T20:00:00");
        q.run("2026-12-21T20:00:00");
        QVERIFY(q.store.weeks().isEmpty());
        q.run("2026-12-28T20:00:00");
        QCOMPARE(q.store.weeks().size(), 1);
        QCOMPARE(q.store.settings().when, QStringLiteral("new"));
    }

    void backupGap()
    {
        Pretend p;
        QJsonArray times;
        QJsonObject missed;
        for (QDate d = D("2026-11-02"); d <= D("2026-11-12"); d = d.addDays(1)) times.append(QDateTime(d, QTime(12, 0)).toSecsSinceEpoch());
        for (QDate d = D("2026-11-13"); d <= D("2026-11-20"); d = d.addDays(1)) missed.insert(d.toString(Qt::ISODate), "away");
        times.append(QDateTime(D("2026-11-21"), QTime(12, 0)).toSecsSinceEpoch());
        p.put("backup-status.json", QJsonDocument(QJsonObject{{"settings", QJsonObject{{"ready", true}, {"enabled", true}}}, {"times", times}, {"missed", missed}}));
        int boot = 0;
        for (QDate d = D("2026-11-02"); d <= D("2026-11-23"); d = d.addDays(1)) { p.now.insert("boot", QStringLiteral("b%1").arg(++boot)); p.run(d.toString(Qt::ISODate) + "T20:00:00"); }
        const Week w = Week::fromKey("2026-W47");
        const QJsonObject week = p.store.week(w);
        const QJsonObject f = week.value("files").toObject();
        QCOMPARE(f.value("ok").toInt(), 1);
        QCOMPARE(f.value("gap").toInt(), 9);
        QCOMPARE(f.value("until").toString(), QStringLiteral("2026-11-21"));
        QCOMPARE(Words::notebook(w, week).value("name").toString(), QStringLiteral("The week the backup drive stayed in the drawer"));
        QCOMPARE(week.value("computer").toObject().value("starts").toInt(), 7);
        // The week before had five of seven: nothing to look at
        QVERIFY(p.store.week(Week::fromKey("2026-W46")).value("looks").toArray().isEmpty());
        // Nor is a trip (travel mode): used every day, the backup's password at home
        Pretend t;
        QJsonObject trip;
        for (QDate d = D("2026-11-13"); d <= D("2026-11-20"); d = d.addDays(1)) trip.insert(d.toString(Qt::ISODate), "travelling");
        t.put("backup-status.json", QJsonDocument(QJsonObject{{"settings", QJsonObject{{"ready", true}, {"enabled", true}}}, {"times", times}, {"missed", trip}}));
        for (QDate d = D("2026-11-02"); d <= D("2026-11-23"); d = d.addDays(1)) { t.now.insert("boot", QStringLiteral("t%1").arg(++boot)); t.run(d.toString(Qt::ISODate) + "T20:00:00"); }
        const QJsonObject away = t.store.week(w);
        QCOMPARE(away.value("files").toObject().value("days").toArray().at(0).toString(), QStringLiteral("travelling"));
        QVERIFY(!away.value("files").toObject().contains("gap"));
        QVERIFY(away.value("looks").toArray().isEmpty());
        // A holiday isn't a gap: off for ten days, no backups, nothing said
        Pretend q;
        q.put("backup-status.json", QJsonDocument(QJsonObject{{"settings", QJsonObject{{"ready", true}, {"enabled", true}}}, {"times", QJsonArray{QDateTime(D("2026-11-13"), QTime(12, 0)).toSecsSinceEpoch()}}}));
        for (const char *d : {"2026-11-02", "2026-11-03", "2026-11-04", "2026-11-05", "2026-11-06", "2026-11-09", "2026-11-13", "2026-11-23"}) { q.now.insert("boot", QLatin1String(d)); q.run(QLatin1String(d) + QStringLiteral("T20:00:00")); }
        QVERIFY(q.store.week(Week::fromKey("2026-W47")).value("looks").toArray().isEmpty());
        QCOMPARE(q.store.week(Week::fromKey("2026-W47")).value("files").toObject().value("days").toArray().first().toString(), QStringLiteral("asleep"));
    }

    void restOfTheComputer()
    {
        Pretend p;
        p.put("updates.json", QJsonDocument(QJsonArray{QJsonObject{{"version", "0.9.3"}, {"event", "updated"}, {"time", double(T("2026-12-15T09:00:00").toSecsSinceEpoch())}}}));
        p.now.insert("appsUpdated", QJsonObject{{"2026-12-15", 4}});
        p.now.insert("total", 500e9);
        p.now.insert("health", "ok");
        p.now.insert("versions", 212);
        for (QDate d = D("2026-12-07"); d <= D("2026-12-21"); d = d.addDays(1)) { p.now.insert("used", 190e9 + 12e9 * (d >= D("2026-12-14")) + 1e6 * d.day()); p.run(d.toString(Qt::ISODate) + "T20:00:00"); }
        const Week w = Week::fromKey("2026-W51");
        const QVariantMap r = Words::report(w, p.store.week(w), {});
        const QVariantList c = r.value("computer").toList();
        QCOMPARE(c.size(), 3);
        QCOMPARE(c.at(0).toMap().value("title").toString(), QStringLiteral("Updated on Tuesday"));
        QCOMPARE(c.at(0).toMap().value("text").toString(), QStringLiteral("Zirah and 4 apps"));
        QCOMPARE(c.at(1).toMap().value("title").toString(), QStringLiteral("Nothing stopped by itself"));
        QCOMPARE(c.at(2).toMap().value("title").toString(), QStringLiteral("Disk 40% full"));
        QCOMPARE(c.at(2).toMap().value("text").toString(), QStringLiteral("Healthy, 12 GB more than last week"));
        QVERIFY(r.value("files").toMap().value("text").toString().contains("212 older versions kept."));
        // An update that went back, a full disk, a program that keeps stopping
        Pretend q;
        q.put("updates.json", QJsonDocument(QJsonArray{QJsonObject{{"version", "0.9.4"}, {"event", "went-back"}, {"time", double(T("2026-12-16T09:00:00").toSecsSinceEpoch())}}}));
        q.now.insert("used", 470e9); q.now.insert("total", 500e9); q.now.insert("health", "warn");
        q.now.insert("crashes", QJsonObject{{"2026-12-17", QJsonObject{{"orbit", 4}}}});
        for (QDate d = D("2026-12-14"); d <= D("2026-12-21"); d = d.addDays(1)) q.run(d.toString(Qt::ISODate) + "T20:00:00");
        QStringList kinds;
        for (const QJsonValue &v : q.store.week(w).value("looks").toArray()) kinds << v.toObject().value("kind").toString();
        QCOMPARE(kinds, (QStringList{"back", "disk", "full", "crash"}));
        const QVariantMap card = Words::card(w, q.store.week(w), {}, T("2026-12-23T14:00:00"));
        QCOMPARE(card.value("rows").toList().size(), 4);
        QCOMPARE(card.value("hello").toString(), QStringLiteral("Good afternoon."));
        QVERIFY(card.value("foot").toString().endsWith("once a week"));
    }

    // Windows apps leave no crash file: the locker diary tells of theirs, and of theirs only
    void windowsApps()
    {
        const Week w = Week::fromKey("2026-W51");
        auto crashed = [](const char *key, const char *name, const char *icon, std::initializer_list<std::pair<const char *, int>> days) {
            QJsonArray d;
            for (const auto &[day, n] : days) d.append(QJsonObject{{"day", day}, {"minutes", 10}, {"crashes", n}});
            return QJsonObject{{"key", key}, {"name", name}, {"icon", icon}, {"days", d}};
        };
        auto week = [](Pretend &p, const char *from = "2026-12-14") {
            for (QDate d = D(from); d <= D("2026-12-21"); d = d.addDays(1)) p.run(d.toString(Qt::ISODate) + "T20:00:00");
            return p.store.week(Week::fromKey("2026-W51"));
        };
        auto tile = [&w](const QJsonObject &o) { return Words::report(w, o, {}).value("computer").toList().at(1).toMap().value("title").toString(); };
        auto put = [](Pretend &p, const QJsonArray &apps, const QJsonObject &settings = {{"days", 30}}) { p.put("diary.json", QJsonDocument(QJsonObject{{"apps", apps}, {"settings", settings}})); };
        const QJsonObject tiny = crashed("windows:tinytasks-1a2b", "Tiny Tasks", "tinytasks", {{"2026-12-14", 0}, {"2026-12-15", 1}, {"2026-12-17", 2}});

        // Three times in a week: worth a look, by its name, with the way to its diary
        Pretend p;
        put(p, {tiny, crashed("flatpak:org.example.Orbit", "Orbit", "orbit", {{"2026-12-16", 5}}), crashed("box:debian:nedit.desktop", "NEdit", "nedit", {{"2026-12-16", 5}})});
        const QJsonObject o = week(p);
        QCOMPARE(tile(o), QStringLiteral("Tiny Tasks stopped by itself 3 times"));
        const QVariantList strips = Words::report(w, o, {}).value("strips").toList();
        QCOMPARE(strips.size(), 1);
        const QVariantMap s = strips.first().toMap();
        QCOMPARE(s.value("title").toString(), QStringLiteral("Tiny Tasks stopped by itself 3 times"));
        QCOMPARE(s.value("app").toString(), QStringLiteral("Tiny Tasks"));
        QCOMPARE(s.value("icon").toString(), QStringLiteral("tinytasks"));
        QCOMPARE(s.value("key").toString(), QStringLiteral("windows:tinytasks-1a2b"));
        QCOMPARE(s.value("button").toString(), QStringLiteral("See its diary"));
        QCOMPARE(s.value("open").toString(), QStringLiteral("page:security/diary/windows:tinytasks-1a2b/2026-12-17"));
        QVERIFY(!s.value("text").toString().contains("Console"));
        QCOMPARE(Words::notebook(w, o).value("name").toString(), QStringLiteral("The week Tiny Tasks kept stopping"));
        for (const QString &text : {QString::fromUtf8(QJsonDocument::fromVariant(Words::card(w, o, {}, T("2026-12-21T08:40:00")).value("rows")).toJson()), QString::fromUtf8(QJsonDocument::fromVariant(Words::forAi(w, o, {})).toJson())}) {
            QVERIFY2(text.contains("Tiny Tasks stopped by itself 3 times"), qPrintable(text));
            QVERIFY(!text.contains("windows:") && !text.contains("rbit"));
        }
        QVERIFY(looks(o, {{"crash|windows:tinytasks-1a2b", QJsonObject()}}).isEmpty());
        // Once: said, and nothing to look at
        Pretend once;
        put(once, {crashed("windows:tinytasks-1a2b", "Tiny Tasks", "", {{"2026-12-17", 1}})});
        const QJsonObject o1 = week(once);
        QCOMPARE(tile(o1), QStringLiteral("Tiny Tasks stopped by itself once"));
        QVERIFY(o1.value("looks").toArray().isEmpty());

        // None, and no diary at all
        Pretend none;
        put(none, {crashed("windows:tinytasks-1a2b", "Tiny Tasks", "", {{"2026-12-17", 0}})});
        QCOMPARE(tile(week(none)), QStringLiteral("Nothing stopped by itself"));
        Pretend without;
        without.now.insert("crashes", QJsonObject{{"2026-12-17", QJsonObject{{"orbit", 1}}}});
        const QJsonObject o2 = week(without);
        QCOMPARE(tile(o2), QStringLiteral("Orbit stopped by itself once"));
        QVERIFY(without.store.day(D("2026-12-17")).value("whole").toBool());
        // It stops answering in the middle of the week: what it said is kept
        Pretend quiet;
        put(quiet, {tiny});
        quiet.run("2026-12-14T20:00:00"); quiet.run("2026-12-15T20:00:00"); quiet.run("2026-12-17T20:00:00");
        QVERIFY(QFile::remove(quiet.sources.filePath("diary.json")));
        QCOMPARE(tile(week(quiet, "2026-12-18")), QStringLiteral("Tiny Tasks stopped by itself 3 times"));

        // Left out, or the diary switched off: not counted, nor what it said earlier in the week
        for (const QJsonObject &settings : {QJsonObject{{"days", 30}, {"leftOut", QJsonArray{"windows:tinytasks-1a2b"}}}, QJsonObject{{"days", 30}, {"files", false}, {"sites", false}, {"devices", false}, {"passwords", false}}}) {
            Pretend l;
            put(l, {tiny});
            l.run("2026-12-14T20:00:00"); l.run("2026-12-15T20:00:00"); l.run("2026-12-17T20:00:00"); l.run("2026-12-18T20:00:00");
            QVERIFY(l.everything().contains("Tiny Tasks"));
            put(l, {tiny}, settings);
            QCOMPARE(tile(week(l, "2026-12-19")), QStringLiteral("Nothing stopped by itself"));
            QVERIFY(!l.everything().contains("Tiny Tasks"));
        }
        // It keeps seven days only: an older day keeps what was counted on it
        Pretend away;
        put(away, {tiny}, {{"days", 7}});
        away.run("2026-12-14T20:00:00"); away.run("2026-12-15T20:00:00"); away.run("2026-12-17T20:00:00");
        put(away, {}, {{"days", 7}});
        away.run("2026-12-30T20:00:00");
        QCOMPARE(tile(away.store.week(w)), QStringLiteral("Tiny Tasks stopped by itself 3 times"));

        // It's there and too slow: that day is counted once more, not for ever
        DaySources late;
        late.day = D("2026-12-17"); late.now = T("2026-12-18T00:05:00"); late.over = true; late.parts = QStringList{"computer"}; late.diaryLate = true;
        QVERIFY(!sumDay(late).value("whole").toBool());
        late.now = T("2026-12-22T00:05:00");
        QVERIFY(sumDay(late).value("whole").toBool());
    }

    // One crash in two records is one crash
    void noCrashTwice()
    {
        Pretend p;
        const QString folder = p.sources.filePath("coredump"), me = QString::number(::getuid()), boot(32, u'a');
        QVERIFY(QDir().mkpath(folder));
        const qint64 noon = QDateTime(D("2026-12-17"), QTime(12, 0)).toSecsSinceEpoch();
        bool marked = true;
        auto file = [&](const QString &name, const QString &uid, int pid, const char *exe) {
            const QString path = folder + QStringLiteral("/core.%1.%2.%3.%4.%5000000.zst").arg(name, uid, boot).arg(pid).arg(noon + pid);
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.close();
            marked &= ::setxattr(QFile::encodeName(path).constData(), "user.coredump.exe", exe, ::strlen(exe), 0) == 0;
        };
        file("orbit", me, 1, "/app/bin/orbit");                                      // a Store app: the diary has it from this file
        file("nedit", me, 2, "/usr/bin/nedit");                                      // an app of a Linux box: the same
        file("TinyTasks.exe", me, 3, "/usr/lib/zirah/windows/bin/wine-preloader");  // a Windows app that did leave one
        file("wineserver", me, 4, "/usr/lib/zirah/windows/bin/wineserver");
        file("orbit", me + "1", 5, "/app/bin/orbit");                                // someone else's
        if (marked) file("LongNamedTasks", me, 6, "/usr/lib/zirah/windows/bin/wine-preloader");   // (its name is cut at 15 letters)
        const QHash<QString, Crash> files = Gather::crashFiles(folder, ::getuid(), D("2026-12-17"));
        QCOMPARE(files.size(), 2);
        QCOMPARE(files.value("orbit").n, 1);
        QCOMPARE(files.value("nedit").n, 1);
        QVERIFY(Gather::crashFiles(folder, ::getuid(), D("2026-12-18")).isEmpty());

        auto one = [](const char *key, const char *name) { return QJsonObject{{"key", key}, {"name", name}, {"icon", ""}, {"days", QJsonArray{QJsonObject{{"day", "2026-12-17"}, {"crashes", 1}}}}}; };
        p.put("diary.json", QJsonDocument(QJsonObject{{"apps", QJsonArray{one("windows:tinytasks", "Tiny Tasks"), one("flatpak:org.example.Orbit", "Orbit"), one("box:debian:nedit.desktop", "NEdit")}}, {"settings", QJsonObject{{"days", 30}}}}));
        for (int again = 0; again < 3; ++again) p.run("2026-12-17T20:00:00");
        const QJsonObject c = p.store.day(D("2026-12-17")).value("computer").toObject().value("crashes").toObject();
        QCOMPARE(c.keys(), (QStringList{"nedit", "orbit", "windows:tinytasks"}));
        QCOMPARE(c.value("nedit").toInt(), 1);
        QCOMPARE(c.value("orbit").toInt(), 1);
        QCOMPARE(c.value("windows:tinytasks").toObject().value("n").toInt(), 1);
    }

    void onlyYourOwn()
    {
        // The security service's Day(): one account never sees another's
        Traffic t;
        auto who = [](const char *key, uint uid) { Identity i; i.key = QLatin1String(key); i.name = QLatin1String(key); i.kind = QStringLiteral("app"); i.uid = uid; return i; };
        const qint64 now = QDateTime(D("2026-12-22"), QTime(12, 0)).toMSecsSinceEpoch();
        const bool secs = [&] { Traffic x; x.seen(who("a", 1000), {"tcp", "10.0.0.2", "192.0.2.1", "a.example", 4000, 443}, "allow", "builtin", now); return x.day(D("2026-12-22"), 1000).value("apps").toArray().isEmpty(); }();
        const qint64 at = secs ? now / 1000 : now;
        auto go = [&](const char *key, uint uid, const char *host, quint16 port, const char *action, const char *why) {
            t.seen(who(key, uid), {"tcp", "10.0.0.2", "192.0.2.1", QLatin1String(host), port, 443}, QLatin1String(action), QLatin1String(why), at);
        };
        go("mine", 1000, "mine.example", 4001, "allow", "builtin");
        go("mine", 1000, "ads.example", 4002, "deny", "list:trackers");
        go("theirs", 1001, "theirs.example", 4003, "allow", "you");
        go("system", 0, "updates.example", 4004, "allow", "system");
        go("_apt", 42, "deb.example", 4005, "allow", "system");
        auto keys = [&](uint caller) { QStringList k; for (const QJsonValue &v : t.day(D("2026-12-22"), caller).value("apps").toArray()) k << v.toObject().value("key").toString(); k.sort(); return k; };
        QCOMPARE(keys(1000), (QStringList{"_apt", "mine", "system"}));
        QCOMPARE(keys(1001), (QStringList{"_apt", "system", "theirs"}));
        QCOMPARE(keys(1002), (QStringList{"_apt", "system"}));
        QCOMPARE(keys(0), (QStringList{"_apt", "system"}));          // root reads nobody's
        QVERIFY(!QString::fromUtf8(QJsonDocument(t.day(D("2026-12-22"), 1000)).toJson()).contains("theirs"));
        QVERIFY(t.day(D("2026-12-21"), 1000).value("apps").toArray().isEmpty());
        const QJsonArray sites = t.day(D("2026-12-22"), 1000).value("apps").toArray();
        int denied = 0, count = 0;
        for (const QJsonValue &a : sites) if (a.toObject().value("key") == "mine") for (const QJsonValue &s : a.toObject().value("sites").toArray()) { denied += s.toObject().value("denied").toInt(); count += s.toObject().value("count").toInt(); }
        QCOMPARE(denied, 1);
        QCOMPARE(count, 2);
        // Nor whose app it is, when a place is to be blocked
        QVERIFY(t.known("mine", 1000).valid());
        QVERIFY(!t.known("theirs", 1000).valid());
    }

    // The only test that needs the country lists (two data files of tor-geoipdb,
    // as the image carries them). Every other one does without.
    void countries()
    {
        bool here = false;
        for (const QString &dir : {qEnvironmentVariable("ZIRAH_NETMON_GEOIP"), QStringLiteral("/usr/share/zirah/geoip"), QStringLiteral("/usr/share/tor")})
            here |= !dir.isEmpty() && QFile::exists(dir + "/geoip");
        if (!here) QSKIP("the country lists aren't on this computer (/usr/share/zirah/geoip): countries not tested");
        QCOMPARE(lookUp("cloud.home.example", "88.198.10.4").country, QString("DE"));
        QCOMPARE(lookUp("files.quickshare.example", "128.199.80.12").country, QString("SG"));
        QCOMPARE(lookUp("nas.local", "192.168.1.20").country, QString("LAN"));
        // An address without a name is remembered by its country only
        Pretend p;
        p.net(D("2026-12-22"), QJsonArray{app("windows:t", "T", "app", QJsonArray{site("128.199.80.12", "128.199.80.12", 5000)})});
        p.run("2026-12-23T09:00:00");
        QVERIFY(!p.everything().contains("128.199"));
        QVERIFY(p.everything().contains("\"SG\""));
    }
};

QTEST_GUILESS_MAIN(TestReport)
#include "tst_report.moc"
