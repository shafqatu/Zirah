// Zirah Remote's covered screen: when a sign-in covers this computer, its
// password field, and the twins left out of this computer's own screens
#include "remotecoverrules.h"
#include "screens.h"

#include <QTest>

using zirah::cover::Way;

class TestRemoteCover : public QObject
{
    Q_OBJECT
private slots:
    void when()
    {
        using zirah::cover::way;
        // In use here (unlocked, touched in the last 5 minutes): as in 0.9.12
        QCOMPARE(way(false, false, false, false, 0), Way::AsBefore);
        QCOMPARE(way(false, false, false, false, 299), Way::AsBefore);
        // Nobody here for 5 minutes, or locked: covered
        QCOMPARE(way(false, false, false, false, 300), Way::Cover);
        QCOMPARE(way(false, false, false, true, 0), Way::Cover);
        // Covered for someone already: theirs too (opened again if it locked meanwhile)
        QCOMPARE(way(false, true, false, false, 0), Way::Share);
        QCOMPARE(way(false, true, false, true, 900), Way::ShareUnlock);
        // Covered by a shell that went: covered again by this one
        QCOMPARE(way(false, true, true, true, 900), Way::Cover);
        // Lent: Lend's own rules, never covered, never opened
        QCOMPARE(way(true, false, false, false, 900), Way::AsBefore);
        QCOMPARE(way(true, false, false, true, 900), Way::StaysLocked);
        QCOMPARE(way(true, true, false, true, 900), Way::StaysLocked);
        // Someone in already, uncovered (it was in use here when they came): as
        // before for the next one too, or the first would see the cover
        QCOMPARE(way(false, false, false, false, 900, true), Way::AsBefore);
        QCOMPARE(way(false, false, false, true, 900, true), Way::AsBefore);
    }

    void lockedByItself()
    {
        using zirah::cover::lockedByItself;
        // Covered, someone in, the lock up: theirs end
        QVERIFY(lockedByItself(true, true, true, false));
        // Not covered (in use here when they came: the lock screen in the app), nobody in, not locked
        QVERIFY(!lockedByItself(false, true, true, false));
        QVERIFY(!lockedByItself(true, false, true, false));
        QVERIFY(!lockedByItself(true, true, false, false));
        // The lock while someone's let in, opened for them, locked to be uncovered, or someone here came back
        QVERIFY(!lockedByItself(true, true, true, true));
    }

    void field()
    {
        using zirah::cover::edit;
        QString t;
        QVERIFY(edit(t, "text", "a", 8));
        QVERIFY(edit(t, "text", QString::fromUtf8("é"), 8));
        QVERIFY(edit(t, "text", QString::fromUtf8("😀"), 8));   // two UTF-16 halves
        QCOMPARE(t, QString::fromUtf8("aé😀"));
        QVERIFY(edit(t, "back", {}, 8));                          // the whole emoji
        QCOMPARE(t, QString::fromUtf8("aé"));
        QVERIFY(edit(t, "back", {}, 8));
        QCOMPARE(t, QStringLiteral("a"));
        // Not past the most
        QVERIFY(edit(t, "text", "bcdefgh", 8));
        QVERIFY(!edit(t, "text", "i", 8));
        QCOMPARE(t.size(), 8);
        QVERIFY(!edit(t, "text", {}, 8));
        QVERIFY(!edit(t, "tab", {}, 8));
        // Esc empties it; then nothing more to do
        QVERIFY(edit(t, "escape", {}, 8));
        QVERIFY(t.isEmpty());
        QVERIFY(!edit(t, "escape", {}, 8));
        QVERIFY(!edit(t, "back", {}, 8));
    }

    void twinsAreNotThisComputersScreens()
    {
        const QByteArray two = R"([{"name":"Virtual-1","enabled":true,"position":{"x":0,"y":0},"scale":1.0,"modes":[]},
                                   {"name":"HEADLESS-1","enabled":true,"position":{"x":1440,"y":0},"scale":1.0,"modes":[]}])";
        const QList<zirah::screens::Output> mine = zirah::screens::parse(two);
        QCOMPARE(mine.size(), 1);
        QCOMPARE(mine.front().name, QStringLiteral("Virtual-1"));
        QCOMPARE(zirah::screens::parseAll(two).size(), 2);
        // A compositor with headless outputs only (a test's) keeps them
        const QByteArray only = R"([{"name":"HEADLESS-1","enabled":true,"position":{"x":0,"y":0},"scale":1.0,"modes":[]}])";
        QCOMPARE(zirah::screens::parse(only).size(), 1);
    }
};

QTEST_GUILESS_MAIN(TestRemoteCover)
#include "tst_remotecover.moc"
