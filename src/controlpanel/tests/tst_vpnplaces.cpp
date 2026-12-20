// SPDX-License-Identifier: GPL-3.0-or-later
// Where a VPN's server is, from the names providers give their files.
#include "../vpnplaces.h"
#include <QtTest>

class VpnPlacesTest : public QObject
{
    Q_OBJECT
private slots:
    void names_data()
    {
        QTest::addColumn<QString>("cc");
        QTest::addColumn<QString>("city");
        const auto row = [](const char *name, const char *cc, const char *city) { QTest::newRow(name) << QString::fromLatin1(cc) << QString::fromUtf8(city); };
        // NordVPN: a country and a number; the site's name isn't a city
        row("us9123.nordvpn.com.udp.ovpn", "us", "");
        row("ovpn_tcp/uk2101.nordvpn.com.tcp.ovpn", "gb", "");
        row("de1012.nordvpn.com.tcp443.ovpn", "de", "");
        // Surfshark
        row("us-nyc.prod.surfshark.com_udp.ovpn", "us", "New York");
        row("uk-lon.prod.surfshark.com_tcp.ovpn", "gb", "London");
        row("de-fra.conf", "de", "Frankfurt");
        // Proton VPN, and its way through another country
        row("wg-CH-12.conf", "ch", "");
        row("nl-free-01.protonvpn.udp.ovpn", "nl", "");
        row("ch-us-01.protonvpn.net.udp.ovpn", "us", "");
        // ExpressVPN
        row("my_expressvpn_usa_-_new_york_udp.ovpn", "us", "New York");
        row("my_expressvpn_germany_-_frankfurt_-_1_udp.ovpn", "de", "Frankfurt");
        row("my_expressvpn_japan_-_tokyo_udp.ovpn", "jp", "Tokyo");
        // Mullvad
        row("us-nyc-wg-301.conf", "us", "New York");
        row("se-mma-wg-001.conf", "se", "Malmö");
        // Private Internet Access, IVPN
        row("uk_london.ovpn", "gb", "London");
        row("Austria-Vienna.ovpn", "at", "Vienna");
        // Nothing to go by
        row("office.ovpn", "", "");
    }
    void names()
    {
        QFETCH(QString, cc);
        QFETCH(QString, city);
        QString c, t;
        places::whereIs(QString::fromUtf8(QTest::currentDataTag()), &c, &t);
        QCOMPARE(c, cc);
        QCOMPARE(t, city);
    }
    void whatFilesShare()
    {
        QString common;
        QStringList own;
        places::takeApart(QStringLiteral("# a remark\nclient\r\nremote 192.0.2.1 1194\nproto udp\n<ca>\nAAAA\n</ca>\n"), &common, &own);
        QCOMPARE(own, QStringList{QStringLiteral("remote 192.0.2.1 1194")});
        QCOMPARE(common, QStringLiteral("client\n@@0\nproto udp\n<ca>\nAAAA\n</ca>\n"));
    }
};

QTEST_GUILESS_MAIN(VpnPlacesTest)
#include "tst_vpnplaces.moc"
