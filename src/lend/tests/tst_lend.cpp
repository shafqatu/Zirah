// Lend it safely: the plan, the firewall's script, a child's sites, the PIN
// and the password's tries (make tests APP=lend).
#include "../client/foldername.h"
#include "../service/pamcheck.h"
#include "../service/plan.h"

#include <QFile>
#include <QTest>

using namespace lend;

class TestLend : public QObject
{
    Q_OBJECT

private slots:
    void kindsAndNames()
    {
        const qint64 now = 1798011912;
        QString why;
        QVERIFY(!Plan::from({{"kind", "stranger"}, {"name", "Alex"}}, now, &why).valid());
        QVERIFY(!why.isEmpty());
        QVERIFY(!Plan::from({{"kind", "friend"}, {"name", "  "}}, now, &why).valid());
        QVERIFY(!Plan::from({{"kind", "friend"}, {"name", "Alex:0:0"}}, now, &why).valid());
        QVERIFY(!Plan::from({{"kind", "friend"}, {"name", QString(41, u'a')}}, now, &why).valid());
        const Plan p = Plan::from({{"kind", "friend"}, {"name", "  Alex   Lee "}}, now, &why);
        QVERIFY(p.valid());
        QCOMPARE(p.name, QStringLiteral("Alex Lee"));
        QCOMPARE(firstName(QStringLiteral("Sam Lee")), QStringLiteral("Sam"));
        QCOMPARE(accountFor(59000), QStringLiteral("zlent0"));
        QCOMPARE(accountFor(59012), QStringLiteral("zlent12"));
        QVERIFY(isLentUid(59000) && isLentUid(59099) && !isLentUid(58999) && !isLentUid(59100));
        QVERIFY(isPerson(1000) && !isPerson(59000) && !isPerson(60001) && !isPerson(999));
    }

    void folderNames()
    {
        // As the Urdu translation gives it: isolates round the name, a right-to-left mark first
        const QString ur = QStringLiteral("\u200F\u2068Alex\u2069 کی چیزیں · 12 دسمبر");
        QCOMPARE(folderName(ur), QStringLiteral("Alex کی چیزیں · 12 دسمبر"));
        QCOMPARE(folderName(QStringLiteral("\u202EAlex\u202C’s things")), QStringLiteral("Alex’s things"));
        QCOMPARE(folderName(QStringLiteral("a/b\tc")), QStringLiteral("a-b c"));
        QCOMPARE(folderName(QStringLiteral("\u0645\u06CC\u200C\u06A9\u0648")), QStringLiteral("\u0645\u06CC\u200C\u06A9\u0648")); // a joiner stays
        QVERIFY(folderName(QStringLiteral(".hidden")).isEmpty());
        QVERIFY(folderName(QStringLiteral("\u2068\u2069")).isEmpty());
        QVERIFY(folderName(QString(101, u'a')).isEmpty());
    }

    void endTimes()
    {
        const qint64 now = 1798011912;
        QVERIFY(Plan::from({{"kind", "friend"}, {"name", "Alex"}, {"until", now + 3600}}, now, nullptr).valid());
        QVERIFY(Plan::from({{"kind", "friend"}, {"name", "Alex"}, {"until", 0}}, now, nullptr).valid());
        QVERIFY(!Plan::from({{"kind", "friend"}, {"name", "Alex"}, {"until", now - 10}}, now, nullptr).valid());
        QVERIFY(!Plan::from({{"kind", "friend"}, {"name", "Alex"}, {"until", now + 500LL * 86400}}, now, nullptr).valid());
    }

    void eachKindsSwitches()
    {
        const qint64 now = 1798011912;
        // A child: no installs, no home devices, whatever is asked
        Plan c = Plan::from({{"kind", "child"}, {"name", "Mia"}, {"installs", true}, {"homeDevices", true}, {"tests", true},
                             {"sites", QStringList{"https://www.YouTube.com/kids", "khanacademy.org", "not a site", "javascript:alert(1)"}}},
                            now, nullptr);
        QVERIFY(c.valid());
        QVERIFY(!c.sw.installs);
        QVERIFY(!c.sw.homeDevices);
        QVERIFY(!c.sw.tests);
        QCOMPARE(c.sites, (QStringList{"youtube.com", "khanacademy.org"}));
        // Partner: home devices and keeping by default; a folder must be a clean absolute path
        Plan p = Plan::from({{"kind", "partner"}, {"name", "Jo"}, {"share", "/home/sam/Pictures"}}, now, nullptr);
        QVERIFY(p.valid());
        QVERIFY(p.sw.homeDevices);
        QVERIFY(p.keep);
        QVERIFY(!Plan::from({{"kind", "partner"}, {"name", "Jo"}, {"share", "/home/sam/../root"}}, now, nullptr).valid());
        QVERIFY(!Plan::from({{"kind", "partner"}, {"name", "Jo"}, {"share", "Pictures"}}, now, nullptr).valid());
        QVERIFY(!Plan::from({{"kind", "partner"}, {"name", "Jo"}, {"keptId", "../../x"}}, now, nullptr).valid());
        // Others: the repair shop's preset turns the tools on; a friend never has them
        Plan r = Plan::from({{"kind", "others"}, {"name", "FixIt Repairs"}, {"preset", "repair"}, {"note", "Some keys stick.\u0007"}}, now, nullptr);
        QVERIFY(r.sw.tests && r.sw.addons && r.sw.firmware);
        QCOMPARE(r.note, QStringLiteral("Some keys stick."));
        Plan f = Plan::from({{"kind", "friend"}, {"name", "Alex"}, {"tests", true}, {"addons", true}, {"preset", "repair"}}, now, nullptr);
        QVERIFY(!f.sw.tests && !f.sw.addons && f.preset.isEmpty());
        // Through current.json and back
        const Plan again = Plan::fromJson(r.toJson());
        QCOMPARE(again.kind, r.kind);
        QCOMPARE(again.preset, r.preset);
        QCOMPARE(again.sw.firmware, true);
        QCOMPARE(again.note, r.note);
    }

    void sites()
    {
        const QStringList hosts = siteHosts({"youtube.com", "WIKIPEDIA.org/wiki/Cat", "user@scratch.mit.edu:443", "x", "a..b", "bad_host.com"});
        QVERIFY(hosts.contains("googlevideo.com"));
        QVERIFY(hosts.contains("wikimedia.org"));
        QVERIFY(hosts.contains("scratch.mit.edu"));
        QVERIFY(!hosts.contains("x"));
        QVERIFY(!hosts.contains("bad_host.com"));
        const QRegularExpression re(sitesRegexp({"youtube.com", "khanacademy.org"}));
        QVERIFY(re.isValid());
        QVERIFY(re.match("youtube.com").hasMatch());
        QVERIFY(re.match("m.youtube.com").hasMatch());
        QVERIFY(!re.match("youtube.com.evil.example").hasMatch());
        QVERIFY(!re.match("notyoutube.com").hasMatch());
        QVERIFY(sitesRegexp({}).isEmpty());
    }

    void firewall()
    {
        WallSpec w;
        QByteArray s = nftScript(w);
        QVERIFY(s.contains("meta skuid 59000-59099 jump lent"));
        QVERIFY(s.contains("ip daddr @lan4 drop"));
        QVERIFY(s.contains("ip6 daddr @lan6 drop"));
        QVERIFY(s.contains("zirah-lend-lan: "));
        QVERIFY(s.contains("ct mark set 0x4c454e44"));
        QVERIFY(s.contains("127.0.0.53"));
        QVERIFY(!s.contains("dport 631"));
        QVERIFY(!s.contains("\n    counter name lend_off drop\n"));   // the internet stays on
        QVERIFY(s.contains("meta skuid @stopped counter name lend_off drop"));   // time's up
        QVERIFY(s.contains("64:ff9b::c0a8:0/112"));   // NAT64's way to 192.168/16
        QVERIFY(s.contains("auto-merge"));
        // Home devices: the local network and printing
        w.homeDevices = true;
        s = nftScript(w);
        QVERIFY(!s.contains("@lan4 drop"));
        QVERIFY(s.contains("tcp dport 631 accept"));
        // No internet: everything stops, the resolver too (no way out through names)
        w.internet = false;
        s = nftScript(w);
        QVERIFY(s.indexOf("\n    counter name lend_off drop\n") >= 0);
        QVERIFY(s.indexOf("\n    counter name lend_off drop\n") < s.indexOf("127.0.0.53"));
        // The networks this computer is on: public home networks and IPv6's /64 walled too
        w = WallSpec{};
        w.onLink4 = {"203.0.113.0/24", "10.1.2.0/24", "not a network", "203.0.113.7/24"};
        w.onLink6 = {"2001:db8:1:2::/64", "2001:db8:1:2::5/64", "fe80::/64", "::ffff:10.0.0.0/104", "192.168.1.0/24"};
        s = nftScript(w);
        QVERIFY(s.contains(", 203.0.113.0/24"));
        QVERIFY(s.contains(", 2001:db8:1:2::/64"));
        QVERIFY(!s.contains("not a network"));
        QVERIFY(!s.contains("::ffff:10.0.0.0/104"));
        QCOMPARE(cleanPrefix("203.0.113.7/24", false), QStringLiteral("203.0.113.0/24"));
        QCOMPARE(cleanPrefix("2001:db8:1:2::5/64", true), QStringLiteral("2001:db8:1:2::/64"));
        QCOMPARE(cleanPrefix("192.168.1.0/24", true), QString());
        QCOMPARE(cleanPrefix("2001:db8::1", true), QStringLiteral("2001:db8::1/128"));
        QCOMPARE(cleanPrefix("0.0.0.0/0", false), QString());
        // Not my Wi-Fi: its interfaces, never a name that could be anything else
        w = WallSpec{};
        w.wifi = false;
        w.wifiIfaces = {"wlan0", "wlp2s0", "bad\" name"};
        s = nftScript(w);
        QVERIFY(s.contains("oifname { \"wlan0\", \"wlp2s0\" } counter name lend_off drop"));
        QVERIFY(!s.contains("bad"));
        // For nft -c (a check without changing anything): ZIRAH_LEND_NFT=DIR writes each kind's script there
        if (const QByteArray dir = qgetenv("ZIRAH_LEND_NFT"); !dir.isEmpty()) {
            int n = 0;
            for (const bool internet : {true, false})
                for (const bool home : {false, true})
                    for (const bool wifi : {true, false}) {
                        WallSpec x;
                        x.internet = internet;
                        x.homeDevices = home;
                        x.wifi = wifi;
                        x.wifiIfaces = {"wlan0"};
                        x.onLink4 = {"192.168.1.0/24", "203.0.113.0/24"};
                        x.onLink6 = {"2001:db8:1:2::/64", "fd00:1::/64"};
                        QFile f(QString::fromLocal8Bit(dir) + QStringLiteral("/walls-%1.nft").arg(n++));
                        QVERIFY(f.open(QIODevice::WriteOnly));
                        f.write(nftScript(x));
                    }
        }
    }

    void pins()
    {
        QVERIFY(validPin(""));
        QVERIFY(validPin("1234"));
        QVERIFY(validPin("12345678"));
        QVERIFY(!validPin("123"));
        QVERIFY(!validPin("123456789"));
        QVERIFY(!validPin("12a4"));
    }

    void tries()
    {
        PasswordCheck c;
        qint64 wait = 0;
        const qint64 t = 1000;
        for (int i = 0; i < 4; ++i) QCOMPARE(c.count("sam", false, t, &wait), PasswordCheck::Result::Wrong);
        QVERIFY(!c.waiting("sam", t));
        c.count("sam", false, t, &wait);   // the fifth: a minute
        QVERIFY(c.waiting("sam", t + 30, &wait));
        QCOMPARE(wait, qint64(30));
        QVERIFY(!c.waiting("sam", t + 61));
        for (int i = 0; i < 5; ++i) c.count("sam", false, t + 100, &wait);   // the tenth: two minutes
        QVERIFY(c.waiting("sam", t + 100 + 119));
        QVERIFY(!c.waiting("sam", t + 100 + 121));
        QVERIFY(!c.waiting("jo", t + 100));   // one person's tries are theirs
        QCOMPARE(c.count("sam", true, t + 300), PasswordCheck::Result::Right);
        QVERIFY(!c.waiting("sam", t + 300));
    }
};

QTEST_GUILESS_MAIN(TestLend)
#include "tst_lend.moc"
