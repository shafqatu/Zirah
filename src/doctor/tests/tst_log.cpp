// SPDX-License-Identifier: GPL-3.0-or-later
// The Doctor's log (held things come back, the Trash's own come back, 30 days
// then let go), the check-ups kept, and when the monthly one is due.
#include "checkups.h"
#include "doctorlog.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QTest>

class TstLog : public QObject
{
    Q_OBJECT
    static void make(const QString &path, const QByteArray &bytes)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(bytes);
    }

private slots:
    void holdAndUndo()
    {
        QTemporaryDir home;
        doctor::Log log(home.path() + "/log");
        const QString left = home.path() + "/.var/app/org.example.Gone";
        make(left + "/config/settings.ini", QByteArray(5000, 'x'));
        make(left + "/data/big.bin", QByteArray(20000, 'y'));
        QJsonObject item;
        QString why;
        const QString id = "e1";
        QVERIFY2(log.hold(id, left, item, &why), qPrintable(why));
        QVERIFY(!QFileInfo::exists(left));
        QCOMPARE(item.value("state").toString(), QString("held"));
        QCOMPARE(qint64(item.value("bytes").toDouble()), qint64(25000));
        QVERIFY(QFileInfo::exists(item.value("kept").toString() + "/data/big.bin"));
        log.add(QJsonObject{{"id", id}, {"title", "Leftovers"}, {"items", QJsonArray{item}}, {"undo", QJsonObject{{"kind", "items"}}}});
        QCOMPARE(log.heldBytes(), qint64(25000));
        QCOMPARE(log.undoItems(id, &why), 1);
        QVERIFY(QFileInfo::exists(left + "/data/big.bin"));
        QCOMPARE(log.heldBytes(), qint64(0));
        QVERIFY(log.entry(id).contains("undone"));
        QCOMPARE(log.entry(id).value("items").toArray().first().toObject().value("state").toString(), QString("back"));
    }

    void undoRefusesWhenTaken()
    {
        QTemporaryDir home;
        doctor::Log log(home.path() + "/log");
        const QString f = home.path() + "/old.txt";
        make(f, "first");
        QJsonObject item;
        QVERIFY(log.hold("e2", f, item, nullptr));
        log.add(QJsonObject{{"id", "e2"}, {"items", QJsonArray{item}}, {"undo", QJsonObject{{"kind", "items"}}}});
        make(f, "something new in its place");
        QString why;
        QCOMPARE(log.undoItems("e2", &why), 0);
        QVERIFY(!why.isEmpty());
        QFile in(f);
        QVERIFY(in.open(QIODevice::ReadOnly));
        QCOMPARE(in.readAll(), QByteArray("something new in its place"));   // never overwritten
    }

    void letGoAfterThirtyDays()
    {
        QTemporaryDir home;
        doctor::Log log(home.path() + "/log");
        const QString f = home.path() + "/settings";
        make(f + "/a", QByteArray(1000, 'a'));
        QJsonObject item;
        QVERIFY(log.hold("e3", f, item, nullptr));
        const QDateTime then = QDateTime::currentDateTime().addDays(-31);
        log.add(QJsonObject{{"id", "e3"}, {"items", QJsonArray{item}}, {"undo", QJsonObject{{"kind", "items"}}}}, then);
        // Not yet: 29 days
        doctor::Log fresh(home.path() + "/log2");
        const QString g = home.path() + "/other";
        make(g + "/b", QByteArray(500, 'b'));
        QJsonObject item2;
        QVERIFY(fresh.hold("e4", g, item2, nullptr));
        fresh.add(QJsonObject{{"id", "e4"}, {"items", QJsonArray{item2}}, {"undo", QJsonObject{{"kind", "items"}}}}, QDateTime::currentDateTime().addDays(-29));
        QCOMPARE(fresh.letGo(), qint64(0));
        QCOMPARE(fresh.heldBytes(), qint64(500));

        QCOMPARE(log.letGo(), qint64(1000));
        QVERIFY(!QFileInfo::exists(item.value("kept").toString()));
        QCOMPARE(log.heldBytes(), qint64(0));
        // It says so in the log, newest first
        QVERIFY(log.entries().first().toObject().value("title").toString().contains("Let go"));
        QString why;
        QCOMPARE(log.undoItems("e3", &why), 0);
    }

    void letGoOnlyInsideTheLog()
    {
        QTemporaryDir home;
        doctor::Log log(home.path() + "/log");
        const QString outside = home.path() + "/mine.txt";
        make(outside, "keep me");
        // A made-up entry that claims to hold a file outside the log's folder
        log.add(QJsonObject{{"id", "e5"}, {"items", QJsonArray{QJsonObject{{"state", "held"}, {"kept", outside}, {"path", outside}, {"bytes", 7}}}}},
                QDateTime::currentDateTime().addDays(-40));
        log.letGo(QDateTime::currentDateTime(), true);
        QVERIFY(QFileInfo::exists(outside));
    }

    void checkupsKept()
    {
        QTemporaryDir dir;
        doctor::Checkups c(dir.path());
        QCOMPARE(c.lastMonthly(), qint64(0));
        for (int i = 0; i < 30; ++i) c.add(QJsonObject{{"when", 1000 + i}, {"monthly", i == 3}});
        QCOMPARE(c.all().size(), doctor::Checkups::kKeep);
        QCOMPARE(qint64(c.latest().value("when").toDouble()), qint64(1029));
        QCOMPARE(c.lastMonthly(), qint64(0));   // the monthly one was the 4th, long gone
        c.add(QJsonObject{{"when", 2000}, {"monthly", true}});
        QCOMPARE(c.lastMonthly(), qint64(2000));
    }

    void monthlyDays()
    {
        QCOMPARE(doctor::monthlyDay(QDate(2027, 1, 20), "monday"), QDate(2027, 1, 4));
        QCOMPARE(doctor::monthlyDay(QDate(2027, 1, 20), "saturday"), QDate(2027, 1, 2));
        QCOMPARE(doctor::monthlyDay(QDate(2027, 2, 9), "first"), QDate(2027, 2, 1));
        QCOMPARE(doctor::monthlyDay(QDate(2026, 12, 1), "monday"), QDate(2026, 12, 7));
    }

    void monthlyDue()
    {
        doctor::MonthlyPlan plan;    // the first Monday, 11:00
        const auto at = [](int y, int m, int d, int h) { return QDateTime(QDate(y, m, d), QTime(h, 5)); };
        // 4 Jan 2027 is the first Monday
        QVERIFY(!doctor::monthlyDue(at(2027, 1, 4, 9), 0, plan));       // before its hour
        QVERIFY(doctor::monthlyDue(at(2027, 1, 4, 11), 0, plan));
        QVERIFY(!doctor::monthlyDue(at(2027, 1, 3, 17), 0, plan));      // before its day
        QVERIFY(doctor::monthlyDue(at(2027, 1, 12, 9), 0, plan));       // missed: made up later
        const qint64 done = at(2027, 1, 4, 11).toSecsSinceEpoch();
        QVERIFY(!doctor::monthlyDue(at(2027, 1, 4, 14), done, plan));   // not twice in a month
        QVERIFY(!doctor::monthlyDue(at(2027, 1, 25, 14), done, plan));
        QVERIFY(doctor::monthlyDue(at(2027, 2, 1, 11), done, plan));    // 1 Feb is the first Monday
        // Made up late in a month: not again a few days later in the next
        const qint64 late = at(2027, 1, 30, 9).toSecsSinceEpoch();
        QVERIFY(!doctor::monthlyDue(at(2027, 2, 1, 11), late, plan));
        QVERIFY(doctor::monthlyDue(at(2027, 2, 15, 11), late, plan));
        // Turned on after this month's day: the first comes next month, not at the next hour
        plan.since = at(2027, 1, 20, 10).toSecsSinceEpoch();
        QVERIFY(!doctor::monthlyDue(at(2027, 1, 20, 11), 0, plan));
        QVERIFY(!doctor::monthlyDue(at(2027, 1, 31, 17), 0, plan));
        QVERIFY(doctor::monthlyDue(at(2027, 2, 1, 11), 0, plan));
        QVERIFY(doctor::monthlyDue(at(2027, 2, 9, 9), 0, plan));         // that one missed: made up later
        // Turned on on the day, after its hour: next month's (1 Mar 2027 is a Monday)
        plan.since = at(2027, 3, 1, 12).toSecsSinceEpoch();
        QVERIFY(!doctor::monthlyDue(at(2027, 3, 1, 14), 0, plan));
        QVERIFY(doctor::monthlyDue(at(2027, 4, 5, 11), 0, plan));
        // Turned on before this month's day: the first is this month's
        plan.since = at(2027, 2, 28, 9).toSecsSinceEpoch();
        QVERIFY(!doctor::monthlyDue(at(2027, 3, 1, 9), 0, plan));
        QVERIFY(doctor::monthlyDue(at(2027, 3, 1, 11), 0, plan));
        // Turned off and on again late in a month, long after the last: next month's, not the next hour
        plan.since = at(2027, 6, 20, 10).toSecsSinceEpoch();
        QVERIFY(!doctor::monthlyDue(at(2027, 6, 20, 11), done, plan));
        QCOMPARE(doctor::firstMonthly(plan), QDateTime(QDate(2027, 7, 5), QTime(11, 0)));
        QVERIFY(doctor::monthlyDue(at(2027, 7, 5, 11), done, plan));
        // and once that one ran, the usual rule again
        const qint64 july = at(2027, 7, 5, 11).toSecsSinceEpoch();
        QVERIFY(!doctor::monthlyDue(at(2027, 7, 20, 11), july, plan));
        QVERIFY(doctor::monthlyDue(at(2027, 8, 2, 11), july, plan));
    }

    void planReadWrite()
    {
        QTemporaryDir dir;
        const QString file = dir.path() + "/zirah/doctor.json";
        doctor::MonthlyPlan p;
        p.day = "saturday";
        p.hour = 17;
        p.mainsOnly = false;
        QVERIFY(p.write(file));
        const doctor::MonthlyPlan q = doctor::MonthlyPlan::read(file);
        QCOMPARE(q.day, QString("saturday"));
        QCOMPARE(q.hour, 17);
        QCOMPARE(q.mainsOnly, false);
        QCOMPARE(q.since, qint64(0));
        p.since = 1798000000;
        QVERIFY(p.write(file));
        QCOMPARE(doctor::MonthlyPlan::read(file).since, qint64(1798000000));
        // Nonsense falls back to the defaults
        make(file, R"({"monthly":{"day":"sunday","hour":3}})");
        const doctor::MonthlyPlan r = doctor::MonthlyPlan::read(file);
        QCOMPARE(r.day, QString("monday"));
        QCOMPARE(r.hour, 11);
        QCOMPARE(r.mainsOnly, true);
    }
};

int run_log(int argc, char **argv)
{
    TstLog t;
    return QTest::qExec(&t, argc, argv);
}

#include "tst_log.moc"
