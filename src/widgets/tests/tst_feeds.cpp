// SPDX-License-Identifier: GPL-3.0-or-later
// What Zirah's own widgets are fed (src/widgets/host/zirah/feeds.cpp): the
// processor's share, the battery as the shell reads it, the next events in
// words, the newest note. No screen, no sockets.
#include "feeds.h"
#include "language.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

class TestFeeds : public QObject
{
    Q_OBJECT

    static void write(const QString &path, const QByteArray &text)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(text);
    }

  private slots:
    void processor()
    {
        // 150 ticks between the two, 50 of them idle or waiting: two thirds busy
        QCOMPARE(Feeds::cpuBusy("cpu  100 0 100 800 0 0 0 0 0 0\ncpu0 1 2 3", "cpu  150 0 150 850 0 0 0 0 0 0\n"), 67);
        QCOMPARE(Feeds::cpuBusy("cpu  100 0 100 800 0 0 0 0 0 0", "cpu  100 0 100 900 0 0 0 0 0 0"), 0);
        QCOMPARE(Feeds::cpuBusy("", "cpu  1 1 1 1"), 0);                       // the first look
        QCOMPARE(Feeds::cpuBusy("cpu  9 9 9 9", "cpu  1 1 1 1"), 0);           // never below nothing
    }

    void battery()
    {
        QTemporaryDir root;
        const QString ps = root.path() + "/sys/class/power_supply/";
        QVariantMap none = Feeds::readBattery(root.path());
        QCOMPARE(none.value("present").toBool(), false);

        write(ps + "AC/type", "Mains\n");
        write(ps + "AC/online", "0\n");
        write(ps + "BAT0/type", "Battery\n");
        write(ps + "BAT0/present", "1\n");
        write(ps + "BAT0/capacity", "76\n");
        write(ps + "BAT0/status", "Discharging\n");
        write(ps + "BAT0/energy_now", "38000000\n");
        write(ps + "BAT0/energy_full", "50000000\n");
        write(ps + "BAT0/power_now", "10000000\n");
        // A mouse's battery isn't the computer's
        write(ps + "hidpp_battery_0/type", "Battery\n");
        write(ps + "hidpp_battery_0/scope", "Device\n");
        write(ps + "hidpp_battery_0/capacity", "5\n");
        const QVariantMap b = Feeds::readBattery(root.path());
        QCOMPARE(b.value("present").toBool(), true);
        QCOMPARE(b.value("percent").toInt(), 76);
        QCOMPARE(b.value("charging").toBool(), false);
        QCOMPARE(b.value("onBattery").toBool(), true);
        QCOMPARE(b.value("left").toString(), QStringLiteral("3 h 48 min left"));   // 38 Wh at 10 W

        write(ps + "AC/online", "1\n");
        write(ps + "BAT0/status", "Charging\n");
        const QVariantMap c = Feeds::readBattery(root.path());
        QCOMPARE(c.value("charging").toBool(), true);
        QCOMPARE(c.value("onBattery").toBool(), false);
        QCOMPARE(c.value("left").toString(), QStringLiteral("Full in 1 h 12 min"));
    }

    void events()
    {
        // Monday 21 December 2026, 17:00
        const QTimeZone tz = QTimeZone::systemTimeZone();
        const QDateTime now(QDate(2026, 12, 21), QTime(17, 0), tz);
        auto at = [&](int day, int h, int m) { return double(QDateTime(QDate(2026, 12, day), QTime(h, m), tz).toSecsSinceEpoch()); };
        auto timed = [&](const QString &title, int day, int h, int m, int minutes, const QString &color = "#2563EB") {
            return QVariantMap{{"summary", title}, {"start", at(day, h, m)}, {"end", at(day, h, m) + minutes * 60}, {"allDay", false}, {"color", color}};
        };
        auto allDay = [&](const QString &title, int day, const QString &color) {
            return QVariantMap{{"summary", title}, {"start", at(day, 0, 0)}, {"end", at(day + 1, 0, 0)}, {"allDay", true},
                               {"startDate", QDate(2026, 12, day).toString(Qt::ISODate)}, {"endDate", QDate(2026, 12, day + 1).toString(Qt::ISODate)},
                               {"color", color}};
        };
        QVariantMap cancelled = timed("Called off", 22, 9, 0, 30);
        cancelled["status"] = "CANCELLED";
        const QVariantList all{
            allDay("Pay the electricity bill", 25, "#16A34A"),
            timed("Lunch", 21, 12, 0, 60),                 // over
            allDay("Ali’s birthday", 23, "#DB2777"),
            timed("Dentist", 22, 10, 30, 45),
            cancelled,
            timed("Call with Sara", 21, 16, 30, 90),       // going on now
            allDay("Today’s all day", 21, "not a colour"),
            timed("Later", 26, 9, 0, 60),
        };
        const QVariantList five = Feeds::nextFive(all, now, true);
        QCOMPARE(five.size(), 5);
        auto row = [&](int i) { return five.at(i).toMap(); };
        QCOMPARE(row(0).value("title").toString(), QStringLiteral("Today’s all day"));
        QCOMPARE(row(0).value("when").toString(), QStringLiteral("Today"));
        QCOMPARE(row(0).value("color").toString(), QStringLiteral("#2563EB"));     // a colour it can draw
        QCOMPARE(row(1).value("title").toString(), QStringLiteral("Call with Sara"));
        QCOMPARE(row(1).value("when").toString(), QStringLiteral("Now, until 18:00"));
        QCOMPARE(row(2).value("title").toString(), QStringLiteral("Dentist"));
        QCOMPARE(row(2).value("when").toString(), QStringLiteral("Tomorrow, 10:30"));
        QCOMPARE(row(3).value("title").toString(), QStringLiteral("Ali’s birthday"));
        QCOMPARE(row(3).value("when").toString(), QStringLiteral("Wednesday"));
        QCOMPARE(row(3).value("color").toString(), QStringLiteral("#DB2777"));
        QCOMPARE(row(4).value("title").toString(), QStringLiteral("Pay the electricity bill"));
        QCOMPARE(row(4).value("when").toString(), QStringLiteral("Friday"));
        // On a 12-hour clock
        QCOMPARE(Feeds::whenWords(timed("Dentist", 22, 10, 30, 45), now, false),
                 QStringLiteral("Tomorrow, ") + zirah::language::date(QTime(10, 30), QStringLiteral("h:mm ap")));
    }

    void clocks()
    {
        // A 12-hour clock: 1 to 12, with "am" or "pm" beside it (it said "22:13 pm")
        const QString pm = zirah::language::date(QTime(22, 13), QStringLiteral("ap"));
        QCOMPARE(Feeds::clockTime(QTime(22, 13), false), QStringLiteral("10:13"));
        QCOMPARE(Feeds::clockAmPm(QTime(22, 13), false), pm);
        QCOMPARE(Feeds::clockTime(QTime(0, 5), false), QStringLiteral("12:05"));
        QCOMPARE(Feeds::clockTime(QTime(12, 0), false), QStringLiteral("12:00"));
        QCOMPARE(Feeds::clockTime(QTime(9, 30), false), QStringLiteral("9:30"));
        QVERIFY(Feeds::clockAmPm(QTime(9, 30), false) != pm);
        // A 24-hour clock: as it is, nothing beside it
        QCOMPARE(Feeds::clockTime(QTime(22, 13), true), QStringLiteral("22:13"));
        QCOMPARE(Feeds::clockTime(QTime(9, 5), true), QStringLiteral("09:05"));
        QCOMPARE(Feeds::clockAmPm(QTime(22, 13), true), QString());
    }

    void notes()
    {
        QTemporaryDir dir;
        QVariantMap empty = Feeds::newestNote(dir.path(), QDateTime::currentDateTime(), true);
        QCOMPARE(empty.value("has").toBool(), false);

        write(dir.path() + "/Old.txt", "An old note\n");
        write(dir.path() + "/.hidden.md", "not this\n");
        write(dir.path() + "/Shopping list.md", "# Shopping list\n\n- Rice, 5 kg\n- [ ] Tea\n- [x] Milk\nLemons\n");
        write(dir.path() + "/picture.png", "not a note");
        const QDateTime now = QDateTime::currentDateTime();
        {
            QFile old(dir.path() + "/Old.txt");
            QVERIFY(old.open(QIODevice::ReadWrite));
            QVERIFY(old.setFileTime(now.addDays(-3), QFileDevice::FileModificationTime));
            QFile hidden(dir.path() + "/.hidden.md");
            QVERIFY(hidden.open(QIODevice::ReadWrite));
            QVERIFY(hidden.setFileTime(now.addSecs(60), QFileDevice::FileModificationTime));
            QFile png(dir.path() + "/picture.png");
            QVERIFY(png.open(QIODevice::ReadWrite));
            QVERIFY(png.setFileTime(now.addSecs(60), QFileDevice::FileModificationTime));
        }
        const QVariantMap n = Feeds::newestNote(dir.path(), now, true);
        QCOMPARE(n.value("has").toBool(), true);
        QCOMPARE(n.value("name").toString(), QStringLiteral("Shopping list"));
        // Its name isn't said twice, and Markdown's marks become what they mean
        QCOMPARE(n.value("text").toString(), QStringLiteral("• Rice, 5 kg\n☐ Tea\n☑ Milk\nLemons"));
        QVERIFY(n.value("when").toString().startsWith(QStringLiteral("Today, ")));
        QCOMPARE(QFileInfo(n.value("path").toString()).fileName(), QStringLiteral("Shopping list.md"));
    }

    void wantsOnlyWhatsPlaced()
    {
        // Nothing read for what isn't placed; a target gets the contract's shape only
        Feeds f(nullptr);
        QObject target;
        f.setTarget(&target);
        QSignalSpy battery(&f, &Feeds::batteryChanged);
        f.want({});
        QCOMPARE(battery.count(), 0);
        qputenv("ZIRAH_POWER_TEST_ROOT", "/nonexistent");
        f.want({"battery"});
        QCOMPARE(f.wanted(), QStringList{"battery"});
        QCOMPARE(f.battery().keys(), (QStringList{"charging", "percent", "present"}));
        f.want({});
        QVERIFY(f.wanted().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestFeeds)
#include "tst_feeds.moc"
