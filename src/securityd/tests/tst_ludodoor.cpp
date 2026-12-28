// SPDX-License-Identifier: GPL-3.0-or-later
// Ludo's door (src/securityd/ludodoor.h): its port, the networks it opens on,
// and how long "Open here for this game" lasts
#include "../ludodoor.h"

#include <QTest>

using namespace zirah::ludodoor;

class TestLudoDoor : public QObject
{
    Q_OBJECT

private slots:
    void port()
    {
        QVERIFY(isLudoPort(QStringLiteral("tcp"), 8150));
        QVERIFY(isLudoPort(QStringLiteral("udp"), 8150));
        QVERIFY(!isLudoPort(QStringLiteral("tcp"), 8151));
        QVERIFY(!isLudoPort(QStringLiteral("tcp"), 80));
        QVERIFY(!isLudoPort(QStringLiteral("raw"), 8150));
    }

    void networks()
    {
        const qint64 now = 1000000;
        // Trusted: open; no network: never
        QVERIFY(opens(QStringLiteral("wlan0/aa:bb"), true, {}, now));
        QVERIFY(!opens(QStringLiteral("none"), true, {}, now));
        QVERIFY(!opens(QString(), true, {}, now));
        // Not trusted: shut, unless opened here for this game
        QVERIFY(!opens(QStringLiteral("wlan0/aa:bb"), false, {}, now));
        QVERIFY(opens(QStringLiteral("wlan0/aa:bb"), false, {QStringLiteral("wlan0/aa:bb"), now + 60}, now));
        // Only on the network it was opened on
        QVERIFY(!opens(QStringLiteral("wlan0/cc:dd"), false, {QStringLiteral("wlan0/aa:bb"), now + 60}, now));
        // Not once it ran out
        QVERIFY(!opens(QStringLiteral("wlan0/aa:bb"), false, {QStringLiteral("wlan0/aa:bb"), now}, now));
        QVERIFY(!opens(QStringLiteral("wlan0/aa:bb"), false, {QStringLiteral("wlan0/aa:bb"), now - 1}, now));
        // An empty grant matches no network, even an empty one
        QVERIFY(!opens(QString(), false, {QString(), now + 60}, now));
    }

    void howLong()
    {
        QCOMPARE(hereSeconds(0), 60);
        QCOMPARE(hereSeconds(-5), 60);
        QCOMPARE(hereSeconds(600), 600);
        QCOMPARE(hereSeconds(4 * 3600), 4 * 3600);
        QCOMPARE(hereSeconds(1 << 30), 4 * 3600);
    }

    void forThisGame()
    {
        const qint64 now = 1000000;
        const Here here{QStringLiteral("wlan0/aa:bb"), now + 600};
        QVERIFY(keep(here, true, now));
        QVERIFY(!keep(here, false, now));   // the game's door closed: the grant goes
        QVERIFY(!keep({here.first, now}, true, now));
    }
};

QTEST_GUILESS_MAIN(TestLudoDoor)
#include "tst_ludodoor.moc"
