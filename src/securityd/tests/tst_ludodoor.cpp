// SPDX-License-Identifier: GPL-3.0-or-later
// Ludo's door (src/securityd/ludodoor.h): its port, the networks it opens on,
// how long "Open here for this game" lasts, and the network it's for when the
// computer has no way to the internet (localnet.h)
#include "../localnet.h"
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

    // No default route: the network of a Wi-Fi or Ethernet card's own
    // address (a Wi-Fi without internet, a hotspot this computer makes, a
    // cable between two computers). Ludo's waiting room stayed shut there
    // (0.9.13's check, 31 Dec 2026).
    void withoutInternet()
    {
        using zirah::localnet::Link;
        using zirah::localnet::choose;
        const auto ip = [](int a, int b, int c, int d) { return quint32(a) << 24 | quint32(b) << 16 | quint32(c) << 8 | quint32(d); };
        const Link wifi{QStringLiteral("wlan0"), true, true, {{ip(192, 168, 4, 23), 24}}};
        QCOMPARE(choose({wifi}), QStringLiteral("wlan0/local-192.168.4.0-24"));
        // Not like a network someone could have trusted (those are "<card>/<router>")
        QVERIFY(choose({wifi}).section(u'/', 1).startsWith(QLatin1String("local-")));
        // The same network whichever address this computer has on it
        QCOMPARE(choose({{QStringLiteral("wlan0"), true, true, {{ip(192, 168, 4, 99), 24}}}}), choose({wifi}));
        // A cable between two computers: addresses they gave themselves, if nothing better
        const Link cable{QStringLiteral("enp1s0"), true, true, {{ip(169, 254, 7, 9), 16}}};
        QCOMPARE(choose({cable}), QStringLiteral("enp1s0/local-169.254.0.0-16"));
        QCOMPARE(choose({cable, wifi}), choose({wifi}));
        QCOMPARE(choose({{QStringLiteral("enp1s0"), true, true, {{ip(169, 254, 7, 9), 16}, {ip(10, 0, 0, 2), 8}}}}), QStringLiteral("enp1s0/local-10.0.0.0-8"));
        // The first card that has one, as the kernel lists them
        const Link wired{QStringLiteral("enp1s0"), true, true, {{ip(10, 1, 2, 3), 23}}};
        QCOMPARE(choose({wired, wifi}), QStringLiteral("enp1s0/local-10.1.2.0-23"));
        // None of these: down or no carrier, not a card (a bridge, a VPN, the
        // tailnet, a container's), loopback, nobody beside it (/32), no address
        QCOMPARE(choose({{QStringLiteral("wlan0"), false, true, {{ip(192, 168, 4, 23), 24}}}}), QString());
        QCOMPARE(choose({{QStringLiteral("virbr0"), true, false, {{ip(192, 168, 122, 1), 24}}}}), QString());
        QCOMPARE(choose({{QStringLiteral("lo"), true, true, {{ip(127, 0, 0, 1), 8}}}}), QString());
        QCOMPARE(choose({{QStringLiteral("enp1s0"), true, true, {{ip(10, 1, 2, 3), 32}}}}), QString());
        QCOMPARE(choose({{QStringLiteral("enp1s0"), true, true, {}}}), QString());
        QCOMPARE(choose({{QStringLiteral("enp1s0"), true, true, {{ip(224, 0, 0, 5), 24}}}}), QString());
        QCOMPARE(choose({}), QString());
        // And Ludo's rules stay as they were on it: shut until "Open here for
        // this game" there, open on it while that lasts, never on another
        const qint64 now = 1000000;
        const QString local = choose({wifi});
        QVERIFY(!opens(local, false, {}, now));
        QVERIFY(opens(local, false, {local, now + 60}, now));
        QVERIFY(!opens(choose({{QStringLiteral("wlan0"), true, true, {{ip(192, 168, 5, 23), 24}}}}), false, {local, now + 60}, now));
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
