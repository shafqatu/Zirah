// Lockers' copies: grouping restic snapshots into copies, and the keeping
// rule (copy/copyplan.h). make tests APP=copyplan
#include "copyplan.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

using namespace lockers::copies;

namespace
{
QString hex(int n) { return QString::number(n, 16).rightJustified(64, u'0'); }

QJsonObject snap(int id, const QString &locker, const QString &part, const QDateTime &t, const QString &kind = QStringLiteral("box"))
{
    return QJsonObject{{"id", hex(id)}, {"time", t.toString(Qt::ISODateWithMs)},
                       {"paths", QJsonArray{QStringLiteral("/%1.%2").arg(locker, part)}},
                       {"tags", QJsonArray{"zirah-locker", "locker=" + locker, "part=" + part, "copy=" + idFor(t), "kind=" + kind}},
                       {"summary", QJsonObject{{"data_added", 10}, {"total_bytes_processed", 100}}}};
}

// A nightly copy at 2:00 local time for `nights` nights before `last`, each with a system, home and settings part
QByteArray nightly(int nights, const QDateTime &lastLocal, int *nextId, bool lastComplete = true)
{
    QJsonArray a;
    for (int i = nights - 1; i >= 0; --i) {
        const QDateTime t = lastLocal.addDays(-i).toUTC();
        a << snap((*nextId)++, "fedora", "system", t) << snap((*nextId)++, "fedora", "home", t);
        if (i > 0 || lastComplete) a << snap((*nextId)++, "fedora", "settings", t);
    }
    return QJsonDocument(a).toJson();
}
}

class TestCopyPlan : public QObject
{
    Q_OBJECT
private slots:

    void idsRoundTrip()
    {
        const QDateTime t(QDate(2026, 12, 13), QTime(21, 0, 0), QTimeZone::UTC);
        QCOMPARE(idFor(t), QStringLiteral("20261213T210000Z"));
        QCOMPARE(timeOf(idFor(t)), t);
        QVERIFY(!timeOf(QStringLiteral("nonsense")).isValid());
    }

    void groupsParts()
    {
        int id = 1;
        const QDateTime last(QDate(2026, 12, 13), QTime(2, 0, 0));
        const QList<Copy> copies = group(parseSnapshots(nightly(3, last, &id, false)));
        QCOMPARE(copies.size(), 3);
        QVERIFY(copies.at(0).complete());
        QVERIFY(copies.at(1).complete());
        QVERIFY(!copies.at(2).complete());   // no settings: didn't finish
        QCOMPARE(copies.at(0).parts.size(), 3);
        QCOMPARE(copies.at(0).added(), 30);
        QCOMPARE(copies.at(0).bytes(), 300);
        QVERIFY(copies.at(0).time < copies.at(2).time);
    }

    void othersAreIgnored()
    {
        // Zirah Backup's own snapshots (tag zirah) aren't copies
        QJsonArray a{QJsonObject{{"id", hex(1)}, {"time", "2026-12-13T02:00:00+05:00"}, {"tags", QJsonArray{"zirah"}}, {"paths", QJsonArray{"/home/u"}}}};
        QVERIFY(parseSnapshots(QJsonDocument(a).toJson()).isEmpty());
    }

    void keepsAMonthOfNights()
    {
        int id = 1;
        const QDateTime last(QDate(2026, 12, 13), QTime(2, 0, 0));
        const QList<Copy> copies = group(parseSnapshots(nightly(40, last, &id)));
        const Thinning t = thin(copies, last.addSecs(3600));
        // 30 nights kept; of the 10 before, the newest of each week stays
        QSet<QString> gone;
        for (const QString &d : t.dropped) gone.insert(d.section(u' ', 1));
        int kept = 0;
        for (const Copy &c : copies) kept += gone.contains(c.id) ? 0 : 1;
        QVERIFY(kept >= 30 && kept <= 32);
        QCOMPARE(t.forget.size(), (40 - kept) * 3);
        // the newest is always kept
        QVERIFY(!gone.contains(copies.last().id));
    }

    void twiceADayKeepsTheNewest()
    {
        QJsonArray a;
        int id = 1;
        const QDateTime morning(QDate(2026, 12, 12), QTime(2, 0, 0)), evening(QDate(2026, 12, 12), QTime(20, 0, 0));
        for (const QDateTime &t : {morning, evening})
            a << snap(id++, "pg", "data", t.toUTC(), "container") << snap(id++, "pg", "settings", t.toUTC(), "container");
        const Thinning t = thin(group(parseSnapshots(QJsonDocument(a).toJson())), evening.addDays(1));
        QCOMPARE(t.dropped, QStringList{QStringLiteral("pg ") + idFor(morning.toUTC())});
        QCOMPARE(t.forget.size(), 2);
    }

    void unfinishedGoAfterADay()
    {
        int id = 1;
        const QDateTime last(QDate(2026, 12, 13), QTime(2, 0, 0));
        const QList<Copy> copies = group(parseSnapshots(nightly(2, last, &id, false)));
        // An hour later the last one may still be being made
        QVERIFY(thin(copies, last.addSecs(3600)).forget.isEmpty());
        // A day and more later it goes
        const Thinning t = thin(copies, last.addSecs(26 * 3600));
        QCOMPARE(t.forget.size(), 2);
        QCOMPARE(t.dropped.size(), 1);
    }

    void onlyTheLockersNamed()
    {
        QJsonArray a;
        int id = 1;
        for (int d = 0; d < 3; ++d) {
            const QDateTime t = QDateTime(QDate(2026, 12, 10 + d), QTime(2, 0, 0)).toUTC();
            a << snap(id++, "a", "settings", t) << snap(id++, "b", "settings", t.addSecs(60));
        }
        // An unfinished one of b's, old: thinning only a leaves it
        a << snap(id++, "b", "system", QDateTime(QDate(2026, 11, 1), QTime(2, 0, 0)).toUTC());
        const QList<Copy> copies = group(parseSnapshots(QJsonDocument(a).toJson()));
        QVERIFY(thin(copies, QDateTime(QDate(2026, 12, 13), QTime(9, 0, 0)), {QStringLiteral("a")}).forget.isEmpty());
        QCOMPARE(thin(copies, QDateTime(QDate(2026, 12, 13), QTime(9, 0, 0)), {QStringLiteral("b")}).forget.size(), 1);
    }

    void listsNewestFirst()
    {
        int id = 1;
        const QJsonObject o = toJson(group(parseSnapshots(nightly(3, QDateTime(QDate(2026, 12, 13), QTime(2, 0, 0)), &id))));
        const QJsonArray lockers = o.value("lockers").toArray();
        QCOMPARE(lockers.size(), 1);
        const QJsonArray copies = lockers.first().toObject().value("copies").toArray();
        QCOMPARE(copies.size(), 3);
        QVERIFY(copies.at(0).toObject().value("id").toString() > copies.at(2).toObject().value("id").toString());
        QCOMPARE(lockers.first().toObject().value("kind").toString(), QStringLiteral("box"));
    }
};

QTEST_GUILESS_MAIN(TestCopyPlan)
#include "tst_copyplan.moc"
