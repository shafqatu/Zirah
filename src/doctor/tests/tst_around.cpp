// SPDX-License-Identifier: GPL-3.0-or-later
// Safety, Updates and repair, Disk and battery, Internet: the reading and the
// deciding, fed made-up files (a folder that stands in for /, as
// ZIRAH_POWER_TEST_ROOT does for Control Panel › Power) and made-up answers.
#include "healthread.h"
#include "netcheck.h"
#include "repairread.h"
#include "safetyread.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

class TstAround : public QObject
{
    Q_OBJECT
    static void make(const QString &path, const QByteArray &bytes)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(bytes);
    }
    static QVariantMap byId(const QVariantList &findings, const QString &id)
    {
        for (const QVariant &v : findings)
            if (v.toMap().value("id").toString() == id) return v.toMap();
        return {};
    }
    static QString firstAction(const QVariantMap &f) { return f.value("actions").toList().value(0).toMap().value("id").toString(); }

private slots:
    // ---- Safety -----------------------------------------------------------------------

    void screenLock()
    {
        bool sleep = false;
        QCOMPARE(doctor::safety::lockSeconds("# by Security Center\n"
                                             "timeout 600 'wlopm --off \\*' resume 'wlopm --on \\*'\n"
                                             "timeout 300 'zirah-lock -f && zirah-shell --repaint'\n"
                                             "before-sleep 'zirah-lock -f && zirah-shell --repaint'\n"
                                             "lock 'zirah-lock -f'\n",
                                             &sleep),
                 300);
        QVERIFY(sleep);
        QCOMPARE(doctor::safety::lockSeconds("timeout 900 'wlopm --off \\*'\n", &sleep), -1);
        QVERIFY(!sleep);
    }

    void encryptedDns()
    {
        using doctor::safety::dnsOverTls;
        QCOMPARE(dnsOverTls({"[Resolve]\n#DNSOverTLS=yes\n"}), QString("no"));
        QCOMPARE(dnsOverTls({"[Resolve]\nDNS=9.9.9.9\n", "[Resolve]\nDNSOverTLS=opportunistic\n"}), QString("opportunistic"));
        // The last file read wins, and only in [Resolve]
        QCOMPARE(dnsOverTls({"[Resolve]\nDNSOverTLS=yes\n", "[Resolve]\nDNSOverTLS=no\n"}), QString("no"));
        QCOMPARE(dnsOverTls({"[Resolve]\nDNSOverTLS=yes\n", "[Other]\nDNSOverTLS=no\n"}), QString("yes"));
    }

    void safetyFromFiles()
    {
        QTemporaryDir root;
        const QString r = root.path();
        make(r + "/sys/module/apparmor/parameters/enabled", "Y\n");
        for (const char *p : {"zirah.files", "zirah.paint", "zirah.pdf"}) make(r + "/etc/apparmor.d/" + p, "profile x {}\n");
        make(r + "/etc/apparmor.d/usr.bin.other", "");
        make(r + "/run/zirah/disk.json", R"({"encrypted":true,"chip":true,"tpm":true,"hasPin":false,"hasPassword":false,"hasRecoveryKey":true})");
        make(r + "/etc/xdg/swayidle/config", "timeout 120 'zirah-lock -f'\nbefore-sleep 'zirah-lock -f'\n");
        make(r + "/etc/systemd/resolved.conf", "[Resolve]\n#DNSOverTLS=no\n");
        make(r + "/etc/systemd/resolved.conf.d/60-zirah-security.conf", "[Resolve]\nDNSOverTLS=yes\n");
        // /usr: the verified one under an add-on's overlay
        make(r + "/proc/self/mountinfo", "22 1 254:0 / / rw - ext4 /dev/mapper/root rw\n"
                                         "30 22 254:1 / /usr ro - erofs /dev/mapper/usr ro\n"
                                         "40 30 0:52 / /usr ro - overlay sysext ro\n");
        make(r + "/sys/dev/block/254:1/dm/uuid", "CRYPT-VERITY-0123abcd-usr\n");
        make(r + "/proc/cmdline", "quiet usrhash=abcdef0123 rw\n");

        doctor::safety::Facts f = doctor::safety::readFiles(r);
        QVERIFY(f.apparmor);
        QCOMPARE(f.profiles, 3);
        QCOMPARE(f.encrypted, 1);
        QCOMPARE(f.lockSeconds, 120);
        QVERIFY(f.lockOnSleep);
        QCOMPARE(f.dnsOverTls, QString("yes"));
        QVERIFY(f.sealed);
        QVERIFY(!f.dev);

        f.service = true;
        f.firewall = true;
        f.appFirewall = true;
        f.usbGuard = true;
        f.secureBoot = 1;
        const auto rows = doctor::safety::rows(f);
        int on = 0, of = 0;
        doctor::safety::count(rows, &on, &of);
        QCOMPARE(on, of);
        QCOMPARE(of, 8);
        QVERIFY(doctor::safety::findings(rows).isEmpty());
        const QVariantMap g = doctor::safety::glance(rows);
        QCOMPARE(g.value("tone").toString(), QString("ok"));
        QCOMPARE(g.value("items").toList().size(), 6);

        // The firewall off is for today; Encrypted DNS off is worth doing; a missing seal isn't counted
        f.firewall = false;
        f.dnsOverTls = "no";
        f.sealed = false;
        const auto rows2 = doctor::safety::rows(f);
        const QVariantList found = doctor::safety::findings(rows2);
        QCOMPARE(byId(found, "safety.firewall").value("tone").toString(), QString("bad"));
        QCOMPARE(byId(found, "safety.dns").value("tone").toString(), QString("warn"));
        QCOMPARE(firstAction(byId(found, "safety.dns")), QString("cp:security"));
        QVERIFY(byId(found, "safety.sealed").isEmpty());
        doctor::safety::count(rows2, &on, &of);
        QCOMPARE(of, 7);
        QCOMPARE(on, 5);
        QCOMPARE(doctor::safety::glance(rows2).value("tone").toString(), QString("bad"));
    }

    void safetyNotAnswering()
    {
        doctor::safety::Facts f;   // nothing read, the service silent
        const QVariantList found = doctor::safety::findings(doctor::safety::rows(f));
        QCOMPARE(byId(found, "safety.firewall").value("tone").toString(), QString("warn"));
        // Without Secure Boot in the firmware or encryption yet: not counted, not found
        QVERIFY(byId(found, "safety.secureboot").isEmpty());
        QVERIFY(byId(found, "safety.encryption").isEmpty());
    }

    // ---- Updates and repair -------------------------------------------------------------

    void updatesAndSlots()
    {
        const QJsonObject status = QJsonDocument::fromJson(R"({
            "Current":"0.9.7","Previous":"0.9.6","State":"idle","LastCheck":1766480000,
            "Slots":[{"letter":"A","version":"0.9.7","state":"in-use"},{"letter":"B","version":"0.9.6","state":"kept"}],
            "History":[{"version":"0.9.7","time":3000,"event":"updated","text":"Switched over from 0.9.6"},
                       {"version":"0.9.6","time":2000,"event":"updated","text":"Switched over from 0.9.5"},
                       {"version":"0.9.5","time":1000,"event":"installed"}]})").object();
        const auto u = doctor::repair::readUpdates(status);
        QVERIFY(u.here);
        QCOMPARE(u.copies.size(), 2);
        QCOMPARE(u.copies.at(1).state, QString("kept"));
        const auto was = doctor::repair::ran(u.history, "0.9.6");
        QCOMPARE(was.from, qint64(2000));
        QCOMPARE(was.to, qint64(3000));
        const auto now = doctor::repair::ran(u.history, "0.9.7");
        QCOMPARE(now.from, qint64(3000));
        QCOMPARE(now.to, qint64(0));
        QCOMPARE(doctor::repair::failedStarts("100 0.9.7 1 3 failed no-desktop\n200 0.9.7 2 3 ok\n300 0.9.6 1 3 failed x\n", "0.9.7"), 1);
    }

    void backupStatus()
    {
        QCOMPARE(doctor::repair::isoSeconds("2026-12-23T09:10:00Z"), QDateTime(QDate(2026, 12, 23), QTime(9, 10), QTimeZone::UTC).toSecsSinceEpoch());
        QCOMPARE(doctor::repair::isoSeconds("2026-12-23T09:10:00.123456789Z"), QDateTime(QDate(2026, 12, 23), QTime(9, 10), QTimeZone::UTC).toSecsSinceEpoch());
        QCOMPARE(doctor::repair::isoSeconds(""), qint64(0));
        const QJsonObject config{{"ready", true}, {"enabled", true}, {"repo", "/media/x/zirah-backup"},
                                 {"where", QJsonObject{{"kind", "drive"}, {"uuid", "1234"}, {"folder", "zirah-backup"}}}};
        const QJsonObject status{{"lastSuccess", "2026-12-01T08:00:00Z"}, {"lastErrorAt", "2026-12-20T08:00:00Z"}, {"lastError", "The drive isn’t plugged in."}};
        const auto b = doctor::repair::readBackup(config, status);
        QVERIFY(b.setUp);
        QCOMPARE(b.error, QString("The drive isn’t plugged in."));

        doctor::repair::Look l;
        l.backup = b;
        l.now = QDateTime(QDate(2026, 12, 23), QTime(12, 0)).toSecsSinceEpoch();
        const QVariantMap f = byId(doctor::repair::findings(l), "backup.old");
        QCOMPARE(f.value("tone").toString(), QString("warn"));
        QCOMPARE(f.value("text").toString(), QString("The drive isn’t plugged in."));
        QCOMPARE(firstAction(f), QString("do:repair:backup"));

        doctor::repair::Look none;
        none.now = l.now;
        QCOMPARE(firstAction(byId(doctor::repair::findings(none), "backup.none")), QString("cp:backup"));
    }

    void crashes()
    {
        const QByteArray json = R"([
            {"time":1766400000000000,"pid":411,"uid":1000,"gid":1000,"sig":11,"corefile":"present","exe":"/usr/bin/zirah-paint","size":1},
            {"time":1766480000000000,"pid":512,"sig":6,"corefile":"present","exe":"/usr/bin/zirah-paint"},
            {"time":1766490000000000,"pid":600,"sig":11,"corefile":"missing","exe":"/usr/lib/firefox/firefox"},
            {"time":1700000000000000,"pid":7,"sig":11,"corefile":"none","exe":"/usr/bin/old"}])";
        const auto all = doctor::repair::readCrashes(json, 1766000000);
        QCOMPARE(all.size(), 3);
        const auto groups = doctor::repair::byProgram(all);
        QCOMPARE(groups.size(), 2);
        QCOMPARE(groups.first().program, QString("zirah-paint"));
        QCOMPARE(groups.first().times, 2);
        QCOMPARE(groups.first().pid, 512);   // the newest
        QCOMPARE(groups.first().signal, 6);

        doctor::repair::Look l;
        l.crashes = groups;
        l.crashesRead = true;
        l.backupRead = false;
        l.now = 1766500000;
        const QVariantList found = doctor::repair::findings(l);
        const QVariantMap paint = byId(found, "updates.crash.zirah-paint");
        QCOMPARE(paint.value("tone").toString(), QString("info"));
        QVERIFY(paint.value("title").toString().contains("2 times"));
        QVERIFY(byId(found, "updates.crash.firefox").value("title").toString().endsWith("closed suddenly"));
        const QVariantList lines = doctor::repair::glance(l).value("lines").toList();
        QCOMPARE(lines.value(2).toMap().value("text").toString(), QString("3 crashes this week"));
    }

    void brokenShortcuts()
    {
        QTemporaryDir home;
        const QString apps = home.path() + "/apps", desk = home.path() + "/Desktop";
        make(apps + "/gone.desktop", "[Desktop Entry]\nType=Application\nName=Old chat\nExec=/opt/oldchat/chat %U\n");
        make(apps + "/here.desktop", "[Desktop Entry]\nType=Application\nName=Shell\nExec=sh -c true\n");
        make(apps + "/hidden.desktop", "[Desktop Entry]\nType=Application\nName=Hidden\nHidden=true\nExec=/nowhere\n");
        make(apps + "/pak.desktop", "[Desktop Entry]\nType=Application\nName=Pad tool\nExec=/usr/bin/flatpak run --branch=stable org.example.Pad\n");
        make(apps + "/pakhere.desktop", "[Desktop Entry]\nType=Application\nName=Draw\nExec=flatpak run org.example.Draw %F\n");
        make(apps + "/env.desktop", "[Desktop Entry]\nType=Application\nName=Env one\nExec=env GDK_BACKEND=wayland gone-prog %U\n");
        make(apps + "/try.desktop", "[Desktop Entry]\nType=Application\nName=Try\nTryExec=missing-tool\nExec=sh\n");
        make(apps + "/link.desktop", "[Desktop Entry]\nType=Link\nName=Site\nURL=https://example.org\n");
        make(desk + "/old.desktop", "[Desktop Entry]\nType=Application\nName=Old game\nExec=\"/home/someone/games/old game\"\n");
        QCOMPARE(doctor::repair::programOf("env A=1 B=2 prog --x"), QString("prog"));
        QCOMPARE(doctor::repair::flatpakOf("/usr/bin/flatpak run --command=x org.a.B %U"), QString("org.a.B"));
        const QSet<QString> programs{"sh"};
        const auto found = doctor::repair::brokenShortcuts(
            {apps, desk}, desk, [&programs](const QString &p) { return programs.contains(p); },
            [](const QString &id) { return id == QLatin1String("org.example.Draw"); });
        QStringList names;
        for (const auto &s : found) names << s.name;
        names.sort();
        QCOMPARE(names, QStringList({"Env one", "Old chat", "Old game", "Pad tool", "Try"}));
        for (const auto &s : found)
            if (s.name == QLatin1String("Old game")) QVERIFY(s.onDesktop);

        doctor::repair::Look l;
        l.shortcuts = found.mid(0, 1);
        l.backupRead = false;
        const QVariantMap one = byId(doctor::repair::findings(l), "updates.shortcuts");
        QCOMPARE(one.value("title").toString(), QString("A shortcut leads nowhere"));
        QCOMPARE(firstAction(one), QString("go:repair"));   // removing waits for a yes on the page
    }

    // ---- Disk and battery ---------------------------------------------------------------

    void disksWorstFirst()
    {
        const QJsonObject report = QJsonDocument::fromJson(R"({"drives":[
            {"key":"nvme-kestrel-1","kind":"nvme","system":true,"size":512000000000,"model":"Kestrel NVMe 512GB","level":"ok","used":6,"spare":100,"media":0,"hours":2140,"written":31000000000000},
            {"key":"usb-blue-2","kind":"usb","removable":true,"size":1000000000000,"model":"Blue drive","level":"warn","reasons":["errors-growing"],"bad":12,"badWeek":3}]})").object();
        const QVariantList d = doctor::health::disks(report);
        QCOMPARE(d.size(), 2);
        QCOMPARE(d.first().toMap().value("key").toString(), QString("usb-blue-2"));
        QCOMPARE(d.first().toMap().value("label").toString(), QString("Blue drive"));
        QCOMPARE(d.at(1).toMap().value("stats").toList().size(), 3);

        doctor::health::Look l;
        l.disks = d;
        l.reportRead = true;
        l.growthOf.insert("usb-blue-2", QJsonArray{0, 2, 0, 4, 3, 0, 0, 3});
        const QVariantList found = doctor::health::findings(l);
        const QVariantMap warn = byId(found, "disk.usb-blue-2");
        QCOMPARE(warn.value("tone").toString(), QString("warn"));
        QVERIFY(warn.value("title").toString().contains("Blue drive"));
        QVERIFY(warn.value("text").toString().contains("4 of the last 8 weeks"));
        QCOMPARE(firstAction(warn), QString("cp:backup"));   // nothing set up: a copy comes first
        l.backupSetUp = true;
        QCOMPARE(firstAction(byId(doctor::health::findings(l), "disk.usb-blue-2")), QString("do:health:backup"));
        QCOMPARE(doctor::health::glance(l).value("tone").toString(), QString("warn"));
        QCOMPARE(doctor::health::fine(l).size(), 1);
    }

    void diskHistory()
    {
        const QDate today(2026, 12, 23);
        QJsonArray days;
        for (int i = 60; i >= 0; --i) days.append(QJsonObject{{"d", today.addDays(-i).toString(Qt::ISODate)}, {"bad", i > 14 ? 4 : i > 3 ? 7 : 9}});
        const QJsonObject h{{"days", days}, {"since", "2026-10-24"}, {"temps", QJsonArray{QJsonArray{1, 40}, QJsonArray{2, 44}, QJsonArray{3, 0}}}};
        const QVariantList g = doctor::health::growth(h, "bad", 8, today);
        QCOMPARE(g.size(), 8);
        QCOMPARE(g.last().toDouble(), 2.0);   // 7 → 9 this week
        QCOMPARE(g.at(5).toDouble(), 3.0);    // 4 → 7 two weeks back
        QCOMPARE(doctor::health::warmth(h).size(), 2);
        QCOMPARE(doctor::health::historySince(h), QDate(2026, 10, 24));
    }

    void battery()
    {
        QTemporaryDir root;
        const QString ps = root.path() + "/sys/class/power_supply/";
        make(ps + "AC/type", "Mains\n");
        make(ps + "hid-mouse/type", "Battery\n");
        make(ps + "hid-mouse/scope", "Device\n");
        make(ps + "BAT0/type", "Battery\n");
        make(ps + "BAT0/status", "Discharging\n");
        make(ps + "BAT0/energy_now", "40000000\n");
        make(ps + "BAT0/energy_full", "54200000\n");
        make(ps + "BAT0/energy_full_design", "59600000\n");
        make(ps + "BAT0/capacity", "74\n");
        make(ps + "BAT0/cycle_count", "214\n");
        make(ps + "BAT0/charge_control_end_threshold", "100\n");
        const auto b = doctor::health::readBattery(root.path());
        QVERIFY(b.here);
        QCOMPARE(b.name, QString("BAT0"));
        QCOMPARE(b.health(), 91);
        QCOMPARE(b.cycles, 214);
        QVERIFY(b.limitSupported);
        QCOMPARE(b.limit, 100);
        QCOMPARE(doctor::health::capacityWords(b), QString("54.2 of 59.6 Wh"));

        // Doctor's own past: one a day, the same day replaced
        const QDate d(2026, 6, 1);
        QJsonArray past = doctor::health::remember({}, b, d);
        past = doctor::health::remember(past, b, d);
        QCOMPARE(past.size(), 1);
        doctor::health::Battery older = b;
        older.full = 59000000;   // 99%
        QJsonArray days{QJsonObject{{"d", "2026-01-10"}, {"health", 100}}, QJsonObject{{"d", "2026-01-31"}, {"health", 99}},
                        QJsonObject{{"d", "2026-06-01"}, {"health", 95}}, QJsonObject{{"d", "2026-12-20"}, {"health", 91}}};
        const QVariantList months = doctor::health::perMonth(days);
        QCOMPARE(months.size(), 3);
        QCOMPARE(months.first().toMap().value("health").toInt(), 99);
        const double wear = doctor::health::wearPerMonth(days);
        QVERIFY(wear > 0.7 && wear < 0.9);
        QCOMPARE(doctor::health::healthOn(days, QDate(2026, 3, 1)), 99);
        QCOMPARE(doctor::health::wearPerMonth(QJsonArray{days.at(2), days.at(2)}), -1.0);

        // Worn: worth a word, never "do it today"
        doctor::health::Look l;
        l.battery = b;
        l.battery.full = 26000000;   // 44%
        const QVariantMap f = byId(doctor::health::findings(l), "battery.worn");
        QCOMPARE(f.value("tone").toString(), QString("warn"));
        QVERIFY(f.value("text").toString().contains("80%"));
        l.battery = b;
        QVERIFY(doctor::health::findings(l).isEmpty());
        QCOMPARE(doctor::health::fine(l).size(), 1);
    }

    // ---- Internet ----------------------------------------------------------------------

    void routes()
    {
        using namespace doctor::net;
        QCOMPARE(hexIp("0101A8C0"), QString("192.168.1.1"));
        const QString route = "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n"
                              "eth0\t00000000\t0100000A\t0003\t0\t0\t100\t00000000\t0\t0\t0\n"
                              "wlan0\t00000000\t0101A8C0\t0003\t0\t0\t600\t00000000\t0\t0\t0\n"
                              "wlan0\t0001A8C0\t00000000\t0001\t0\t0\t600\t00FFFFFF\t0\t0\t0\n";
        const Route r = defaultRoute(route);
        QVERIFY(r.found);
        QCOMPARE(r.iface, QString("eth0"));
        QCOMPARE(r.gateway, QString("10.0.0.1"));
        const Route r6 = defaultRoute6("00000000000000000000000000000000 00 00000000000000000000000000000000 00 fe800000000000000000000000000001 00000400 00000001 00000000 00000003 wlan0\n"
                                       "00000000000000000000000000000000 00 00000000000000000000000000000000 00 00000000000000000000000000000000 ffffffff 00000001 00000000 00200200 lo\n");
        QCOMPARE(r6.gateway, QString("fe80::1"));
        QCOMPARE(r6.iface, QString("wlan0"));
        const QString arp = "IP address       HW type     Flags       HW address            Mask     Device\n"
                            "192.168.1.1      0x1         0x2         aa:bb:cc:dd:ee:ff     *        wlan0\n"
                            "192.168.1.7      0x1         0x0         00:00:00:00:00:00     *        wlan0\n";
        QCOMPARE(macFor(arp, "192.168.1.1"), QString("aa:bb:cc:dd:ee:ff"));
        QCOMPARE(macFor(arp, "192.168.1.7"), QString());
        QCOMPARE(wifiSignal("Inter-| sta-|   Quality        |   Discarded packets\n face | tus | link level noise |  nwid\n"
                            " wlan0: 0000   54.  -56.  -256        0      0      0      0     21        0\n", "wlan0"), -56);
        QCOMPARE(signalWords(-56), QString("strong"));
    }

    void linkFromFiles()
    {
        QTemporaryDir root;
        const QString n = root.path() + "/sys/class/net/";
        make(n + "lo/operstate", "unknown\n");
        make(n + "docker0/operstate", "up\n");
        make(n + "eth0/device/vendor", "0x8086\n");
        make(n + "eth0/operstate", "down\n");
        make(n + "eth0/carrier", "0\n");
        make(n + "wlan0/device/vendor", "0x14e4\n");
        make(n + "wlan0/wireless/x", "");
        make(n + "wlan0/operstate", "up\n");
        make(root.path() + "/proc/net/wireless", " wlan0: 0000   40.  -71.  -256        0      0      0      0     21        0\n");
        const auto l = doctor::net::readLink(root.path(), QString(), R"({"name":"Home 5G","metered":false})");
        QCOMPARE(l.iface, QString("wlan0"));
        QCOMPARE(l.kind, QString("wifi"));
        QVERIFY(l.up);
        QCOMPARE(l.name, QString("Home 5G"));
        QCOMPARE(l.signal, -71);
        const auto e = doctor::net::readLink(root.path(), "eth0", {});
        QCOMPARE(e.kind, QString("cable"));
        QVERIFY(!e.carrier);
    }

    void chainVerdict()
    {
        using namespace doctor::net;
        Facts f;
        f.link = Link{"wlan0", "wifi", true, false, "Home 5G", false, -56};
        f.gateway = "192.168.1.1";
        f.gatewayMac = "aa:bb:cc:dd:ee:ff";
        f.router = Probe{1, 3, "192.168.1.1:53", {}};
        f.internet = Probe{1, 18, "9.9.9.9:443", {}};
        f.names = Probe{0, -1, "zirah.org", "timed out"};
        Verdict v = judge(f);
        QCOMPARE(v.stuck, QString("names"));
        QCOMPARE(v.tone, QString("bad"));
        QCOMPARE(v.title, QString("Names don’t turn into addresses"));
        QStringList keys;
        for (const Node &n : v.nodes) keys << n.key;
        QCOMPARE(keys, QStringList({"computer", "link", "router", "internet", "names", "web"}));
        QCOMPARE(v.nodes.at(3).tone, QString("ok"));
        QCOMPARE(v.nodes.at(5).tone, QString("bad"));
        QCOMPARE(findings(v).first().toMap().value("id").toString(), QString("net.names"));
        QCOMPARE(glance(v).value("chain").toList().size(), 4);

        // The router silent: everything after it isn't checked
        f.gatewayMac.clear();
        f.router = Probe{0, -1, "192.168.1.1:53", "timed out"};
        v = judge(f);
        QCOMPARE(v.stuck, QString("router"));
        QCOMPARE(v.nodes.at(3).tone, QString("none"));

        // The router answers, the internet doesn't: at Strict, the app firewall may have held Doctor's knock
        f.gatewayMac = "aa:bb:cc:dd:ee:ff";
        f.router = Probe{1, 2, {}, {}};
        f.internet = Probe{0, -1, "9.9.9.9:443", "timed out"};
        v = judge(f);
        QCOMPARE(v.stuck, QString("internet"));
        QVERIFY(v.text.contains("provider"));
        QVERIFY(!v.text.contains("Strict"));
        f.strict = true;
        v = judge(f);
        QVERIFY(v.text.contains("Strict"));
        QCOMPARE(v.action, QString("cp:security"));
        f.strict = false;
        f.internet = Probe{1, 18, "9.9.9.9:443", {}};

        // A VPN's kill switch holding everything
        f.router = Probe{1, 2, {}, {}};
        f.vpnState = "off";
        f.vpnBlocked = true;
        v = judge(f);
        QCOMPARE(v.stuck, QString("vpn"));

        // All answers: fine, and nothing found
        f.vpnBlocked = false;
        f.names = Probe{1, 12, "zirah.org", {}};
        f.addresses = {"203.0.113.7"};
        v = judge(f);
        QCOMPARE(v.tone, QString("ok"));
        QVERIFY(findings(v).isEmpty());
        QCOMPARE(fine(v).size(), 1);

        // Not on any network: worth knowing, not a fault for today
        Facts off;
        off.link = Link{"wlan0", "wifi", false, false, {}, false, 0};
        v = judge(off);
        QCOMPARE(v.stuck, QString("link"));
        QCOMPARE(findings(v).first().toMap().value("tone").toString(), QString("info"));
    }

    void soundAndPrinters()
    {
        using namespace doctor::net;
        const QVariantList outs{QVariantMap{{"name", "alsa_output.speaker"}, {"desc", "Speakers"}, {"current", false}, {"volume", 60}},
                                QVariantMap{{"name", "bluez_output.x"}, {"desc", "Earbuds <Pro>"}, {"current", true}, {"volume", 40}, {"muted", true}}};
        const QVariantList ins{QVariantMap{{"desc", "Built-in microphone"}, {"current", true}}};
        QVariantMap s = soundWords(outs, ins);
        QCOMPARE(s.value("tone").toString(), QString("warn"));
        QCOMPARE(s.value("pill").toString(), QString("Muted"));
        QVERIFY(s.value("text").toString().contains("Earbuds &lt;Pro&gt;"));
        s = soundWords({}, {});
        QCOMPARE(s.value("pill").toString(), QString("No speakers"));

        const QString p = "printer Hall_printer disabled since Mon 21 Dec 2026 09:00:00 AM -\n"
                          "\tPaused\n"
                          "printer Office is idle.  enabled since Sun 20 Dec 2026 10:00:00 AM\n"
                          "system default destination: Office\n";
        const QString o = "Hall_printer-12  someone  1024  Mon 21 Dec 2026\nHall_printer-13  someone  2048  Mon 21 Dec 2026\n";
        const auto list = readPrinters(p, o);
        QCOMPARE(list.size(), 2);
        QCOMPARE(list.first().name, QString("Hall printer"));
        QCOMPARE(list.first().state, QString("paused"));
        QCOMPARE(list.first().jobs, 2);
        QCOMPARE(list.first().reason, QString("Paused"));
        QVERIFY(list.at(1).isDefault);
        const QVariantMap w = printerWords(list);
        QCOMPARE(w.value("pill").toString(), QString("Paused"));
        QVERIFY(w.value("text").toString().contains("2 things are waiting"));
        QCOMPARE(printerFindings(list).size(), 1);
        QCOMPARE(printerWords({}).value("tone").toString(), QString("none"));
    }
};

int run_around(int argc, char **argv)
{
    TstAround t;
    return QTest::qExec(&t, argc, argv);
}

#include "tst_around.moc"
