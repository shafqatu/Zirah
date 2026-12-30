// SPDX-License-Identifier: GPL-3.0-or-later
// What Task Manager reads, on made-up files (tmdata.h), and the note
// zirah-unplugged writes when the charger comes out: make tests APP=taskmanager
#include "tmdata.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

class TestTaskManager : public QObject
{
    Q_OBJECT

    static void write(const QString &path, const QByteArray &text)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(text);
    }
    static QByteArray read(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }

  private slots:
    void initTestCase() { QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom)); }

    // ---- cgroups and /proc ----
    void cgroupFiles()
    {
        QCOMPARE(tmd::cpuUsageUsec("usage_usec 123456789\nuser_usec 100\nsystem_usec 23\nnr_periods 0\n"), 123456789);
        QCOMPARE(tmd::cpuUsageUsec("user_usec 100\n"), -1);
        QCOMPARE(tmd::cpuUsageUsec(""), -1);
        // anon + shmem: what its programs hold themselves; files kept ready don't count
        QCOMPARE(tmd::cgroupPrivateMemory("anon 251658240\nfile 734003200\nkernel 4194304\nshmem 1048576\nfile_mapped 0\n"), 251658240 + 1048576);
        QCOMPARE(tmd::cgroupPrivateMemory("anon 4096\n"), 4096);
        QCOMPARE(tmd::cgroupPrivateMemory("file 4096\n"), -1);
        // memory.swap.current: a number; memory.swap.max can say "max"
        QCOMPARE(tmd::numberFile("125829120\n"), 125829120);
        QCOMPARE(tmd::numberFile("max\n"), -1);
        QCOMPARE(tmd::numberFile(""), -1);
    }
    void processStatus()
    {
        const tmd::Status s = tmd::procStatus("Name:\tzirah-versiond\nUmask:\t0022\nState:\tS (sleeping)\nUid:\t1000\t1000\t1000\t1000\n"
                                            "VmRSS:\t  245760 kB\nRssAnon:\t  204800 kB\nRssFile:\t   40960 kB\nRssShmem:\t    1024 kB\n"
                                            "VmSwap:\t  122880 kB\nThreads:\t4\n");
        QCOMPARE(s.uid, 1000u);
        QCOMPARE(s.mem, (204800 + 1024) * 1024LL);
        QCOMPARE(s.swap, 122880 * 1024LL);
        // a kernel thread or a zombie: no memory lines at all
        const tmd::Status z = tmd::procStatus("Name:\tkworker/0:1\nUid:\t0\t0\t0\t0\n");
        QCOMPARE(z.uid, 0u);
        QCOMPARE(z.mem, 0);
        QCOMPARE(z.swap, 0);
    }

    // ---- graphics ----
    void drmFdinfo()
    {
        const QByteArray before = "pos:\t0\nflags:\t02100002\nmnt_id:\t26\ndrm-driver:\ti915\ndrm-pdev:\t0000:00:02.0\ndrm-client-id:\t42\n"
                                  "drm-engine-render:\t1000000000 ns\ndrm-engine-copy:\t0 ns\ndrm-engine-video:\t500000000 ns\n"
                                  "drm-engine-capacity-video:\t2\n";
        const QByteArray after = "drm-driver:\ti915\ndrm-pdev:\t0000:00:02.0\ndrm-client-id:\t42\n"
                                 "drm-engine-render:\t1300000000 ns\ndrm-engine-copy:\t0 ns\ndrm-engine-video:\t1500000000 ns\n"
                                 "drm-engine-capacity-video:\t2\n";
        const tmd::DrmClient a = tmd::drmClient(before), b = tmd::drmClient(after);
        QVERIFY(a.valid());
        QCOMPARE(a.driver, QStringLiteral("i915"));
        QCOMPARE(a.key(), QStringLiteral("0000:00:02.0/42"));
        QCOMPARE(a.capacity.value(QStringLiteral("video")), 2);
        // over 2 s: render 0.3 s busy = 15%; video 1 s on two engines = 25%: the busiest engine counts
        QCOMPARE(qRound(tmd::drmBusy(a, b, 2000000000LL) * 100), 25);
        QCOMPARE(tmd::drmBusy(a, b, 0), 0.0);
        // started again (the counter went back): not counted
        QCOMPARE(tmd::drmBusy(b, a, 2000000000LL), 0.0);
        QCOMPARE(qRound(tmd::drmSeconds(b) * 100), 130);   // render 1.3 s > video 1.5 s / 2
        // a file of a card that tells nothing (no engines): not a client
        QVERIFY(!tmd::drmClient("drm-driver:\tsimpledrm\ndrm-client-id:\t3\n").valid());
    }

    // ---- the battery ----
    void battery()
    {
        QHash<QString, QByteArray> f{{"type", "Battery\n"}, {"present", "1\n"}, {"status", "Discharging\n"}, {"capacity", "74\n"},
                                     {"power_now", "12400000\n"}, {"energy_now", "37200000\n"}, {"energy_full", "50000000\n"}};
        tmd::Battery b = tmd::battery(f);
        QVERIFY(b.present);
        QVERIFY(b.discharging());
        QCOMPARE(b.percent, 74);
        QCOMPARE(qRound(b.watts * 10), 124);
        QCOMPARE(qRound(b.hoursLeft() * 10), 30);
        // µA × µV, µAh × µV (many laptops)
        f = {{"type", "Battery"}, {"status", "Discharging"}, {"current_now", "1000000"}, {"voltage_now", "12000000"},
             {"charge_now", "3000000"}, {"charge_full", "4000000"}};
        b = tmd::battery(f);
        QCOMPARE(qRound(b.watts), 12);
        QCOMPARE(qRound(b.energyWh), 36);
        QCOMPARE(b.percent, 75);   // from the charge, when it gives no capacity
        QCOMPARE(qRound(b.hoursLeft()), 3);
        // a mouse's battery, an empty bay, a charger: none of them is the computer's
        QVERIFY(!tmd::battery({{"type", "Battery"}, {"scope", "Device"}, {"capacity", "40"}}).present);
        QVERIFY(!tmd::battery({{"type", "Battery"}, {"present", "0"}}).present);
        QVERIFY(!tmd::battery({{"type", "Mains"}, {"online", "1"}}).present);
        // a misreading is no reading
        QCOMPARE(tmd::battery({{"type", "Battery"}, {"power_now", "900000000"}}).watts, -1.0);
        // on the charger: no hours left
        QCOMPARE(tmd::battery({{"type", "Battery"}, {"status", "Charging"}, {"power_now", "20000000"}, {"energy_now", "30000000"}}).hoursLeft(), -1.0);
    }
    void powerFolder()
    {
        QTemporaryDir dir;
        write(dir.filePath("BAT0/type"), "Battery\n");
        write(dir.filePath("BAT0/capacity"), "61\n");
        write(dir.filePath("BAT0/status"), "Discharging\n");
        const QHash<QString, QByteArray> files = tmd::powerFiles(dir.filePath("BAT0"));
        QCOMPARE(files.value("type").trimmed(), QByteArray("Battery"));
        QVERIFY(!files.contains("power_now"));
        QCOMPARE(tmd::battery(files).percent, 61);
    }

    // ---- swap and compressed memory ----
    void swap()
    {
        const QList<tmd::SwapArea> a = tmd::swapAreas("Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n"
                                                     "/var/swapfile                           file\t\t4194300\t\t80128\t\t-2\n"
                                                     "/dev/zram0                              partition\t8388604\t\t409600\t\t100\n"
                                                     "/mnt/my\\040disk/swap                    file\t\t1024\t\t0\t\t-3\n");
        QCOMPARE(a.size(), 3);
        QCOMPARE(a.at(0).name, QStringLiteral("/var/swapfile"));
        QCOMPARE(a.at(0).size, 4194300 * 1024LL);
        QCOMPARE(a.at(0).used, 80128 * 1024LL);
        QVERIFY(!a.at(0).zram());
        QVERIFY(a.at(1).zram());
        QCOMPARE(a.at(2).name, QStringLiteral("/mnt/my disk/swap"));
        QVERIFY(tmd::swapAreas("Filename\tType\tSize\tUsed\tPriority\n").isEmpty());
        // zram: what's in it as programs had it, and the memory that takes compressed
        const tmd::Zram z = tmd::zram("419430400 104857600 110100480 0 2097152 0 0 0 0\n", "8589930496\n");
        QVERIFY(z.valid());
        QCOMPARE(z.stored, 419430400);
        QCOMPARE(z.used, 110100480);
        QCOMPARE(z.size, 8589930496LL);
        QVERIFY(!tmd::zram("", "0\n").valid());
    }

    // ---- network per app: the security service's counts ----
    void securityNumbers()
    {
        const QByteArray json = R"({"apps":[
            {"key":"app:firefox-esr","name":"Firefox","kind":"app","uid":1000,"down":1120000,"up":60000,"bytes":1900000000,"state":"allowed","tries":0,"sites":[]},
            {"key":"system","name":"Zirah","kind":"system","uid":0,"down":2000,"up":100,"bytes":5000000},
            {"key":"system","name":"Zirah","kind":"system","uid":0,"down":1000,"up":0,"bytes":1000000},
            {"key":"container:debian-apps","name":"debian-apps","down":12000,"up":2000,"bytes":410000000},
            {"name":"no key"}]})";
        bool ok = false;
        const QHash<QString, tmd::NetApp> apps = tmd::netApps(json, &ok);
        QVERIFY(ok);
        QCOMPARE(apps.size(), 3);
        QCOMPARE(apps.value("app:firefox-esr").rate(), 1180000.0);
        QCOMPARE(apps.value("app:firefox-esr").bytes, 1900000000LL);
        // the same key twice (two people's): added up
        QCOMPARE(apps.value("system").rate(), 3100.0);
        QCOMPARE(apps.value("system").bytes, 6000000LL);
        tmd::netApps("not json", &ok);
        QVERIFY(!ok);
        tmd::netApps(R"({"error":"busy"})", &ok);
        QVERIFY(!ok);
    }
    void securityKeysToRows()
    {
        QCOMPARE(tmd::netTargets("system"), QStringList{"system"});
        QCOMPARE(tmd::netTargets("system:tailscale"), QStringList{"comm:tailscaled"});
        QCOMPARE(tmd::netTargets("system:rosenpass"), QStringList{"comm:rosenpass"});
        QCOMPARE(tmd::netTargets("app:org.zirah.Chat"), QStringList{"app:org.zirah.Chat"});
        QCOMPARE(tmd::netTargets("flatpak:org.gnome.Maps"), QStringList{"app:org.gnome.Maps"});
        QCOMPARE(tmd::netTargets("site:youtube"), QStringList{"app:org.zirah.Site.youtube"});
        QCOMPARE(tmd::netTargets("windows:notepad-plus-plus"), QStringList{"windows:notepad-plus-plus"});
        QCOMPARE(tmd::netTargets("container:debian-apps"), QStringList{"box:debian-apps"});
        QCOMPARE(tmd::netTargets("zirah:clouds"), (QStringList{"exe:/usr/libexec/zirah-clouds", "exe:/usr/libexec/zirah/zirah-rclone"}));
        QCOMPARE(tmd::netTargets("exe:/home/sam/bin/sync"), QStringList{"exe:/home/sam/bin/sync"});
        QCOMPARE(tmd::netTargets("tool:/usr/bin/curl|/usr/bin/zsh"), QStringList{"exe:/usr/bin/curl"});
        QCOMPARE(tmd::netTargets("script:/usr/bin/python3|typed"), QStringList{"interp:/usr/bin/python3"});
        QCOMPARE(tmd::netTargets("script:/usr/bin/python3|/home/sam/x.py"), QStringList{"interp:/usr/bin/python3"});
        QCOMPARE(tmd::netTargets("script:/home/sam/.venv/bin/python3.12|-m http.server"), QStringList{"interp:/home/sam/.venv/bin/python3.12"});
        QVERIFY(tmd::netTargets("script:/home/sam/x.py").isEmpty());
        QVERIFY(tmd::sameInterpreter("/usr/bin/python3.13", "/usr/bin/python3"));
        QVERIFY(tmd::sameInterpreter("/usr/bin/perl", "/usr/bin/perl"));
        QVERIFY(tmd::sameInterpreter("/usr/bin/perl5.40.1", "/usr/bin/perl"));
        QVERIFY(!tmd::sameInterpreter("/usr/bin/python3-config", "/usr/bin/python3"));
        QVERIFY(!tmd::sameInterpreter("/usr/bin/pythonista", "/usr/bin/python"));
        QVERIFY(!tmd::sameInterpreter("/usr/bin/python3.13", ""));
    }

    // ---- where a process belongs ----
    void places_data()
    {
        QTest::addColumn<QString>("cgroup");
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QString>("path");
        QTest::addColumn<QString>("unit");
        QTest::addColumn<uint>("uid");
        QTest::newRow("service") << "/system.slice/zirah-versiond.service" << "system" << "/system.slice/zirah-versiond.service" << "zirah-versiond.service" << 0u;
        // a service's own sub-groups count as the service
        QTest::newRow("service, inside") << "/system.slice/zirah-ai-engine.service/llama" << "system" << "/system.slice/zirah-ai-engine.service" << "zirah-ai-engine.service" << 0u;
        QTest::newRow("a template's") << "/system.slice/system-getty.slice/getty@tty1.service" << "system" << "/system.slice/system-getty.slice/getty@tty1.service" << "getty@tty1.service" << 0u;
        QTest::newRow("systemd") << "/init.scope" << "system" << "/init.scope" << "init.scope" << 0u;
        QTest::newRow("an app") << "/user.slice/user-1000.slice/user@1000.service/app.slice/app-zirah-org.zirah.Notes-482913.scope"
                                << "app" << "/user.slice/user-1000.slice/user@1000.service/app.slice/app-zirah-org.zirah.Notes-482913.scope"
                                << "app-zirah-org.zirah.Notes-482913.scope" << 1000u;
        QTest::newRow("a user service") << "/user.slice/user-1000.slice/user@1000.service/session.slice/pipewire.service"
                                        << "user" << "/user.slice/user-1000.slice/user@1000.service/session.slice/pipewire.service"
                                        << "pipewire.service" << 1000u;
        QTest::newRow("the desktop") << "/user.slice/user-1000.slice/session-2.scope" << "session" << "/user.slice/user-1000.slice/session-2.scope"
                                     << "session-2.scope" << 1000u;
        const QString id = QString(64, u'a');
        QTest::newRow("a box") << "/user.slice/user-1000.slice/user@1000.service/user.slice/libpod-" + id + ".scope/container"
                               << "box" << "/user.slice/user-1000.slice/user@1000.service/user.slice/libpod-" + id + ".scope"
                               << "libpod-" + id + ".scope" << 1000u;
        QTest::newRow("a box's watcher") << "/user.slice/user-1000.slice/user@1000.service/user.slice/libpod-conmon-" + id + ".scope"
                                         << "box" << "/user.slice/user-1000.slice/user@1000.service/user.slice/libpod-conmon-" + id + ".scope"
                                         << "libpod-conmon-" + id + ".scope" << 1000u;
        // what Podman keeps running for a box (pasta), in the unit zirah-locker-start makes
        QTest::newRow("a box's network") << "/user.slice/user-1000.slice/user@1000.service/user.slice/zirah-locker-debian-apps-1767139200123456789.scope"
                                         << "boxnet" << "/user.slice/user-1000.slice/user@1000.service/user.slice/zirah-locker-debian-apps-1767139200123456789.scope"
                                         << "zirah-locker-debian-apps-1767139200123456789.scope" << 1000u;
        QTest::newRow("a name ending in a number") << "/user.slice/user-1000.slice/user@1000.service/user.slice/zirah-locker-fedora-45-17671392.scope"
                                                   << "boxnet" << "/user.slice/user-1000.slice/user@1000.service/user.slice/zirah-locker-fedora-45-17671392.scope"
                                                   << "zirah-locker-fedora-45-17671392.scope" << 1000u;
        QTest::newRow("not the person's") << "/system.slice/zirah-locker-debian-apps-1.scope" << "system" << "/system.slice/zirah-locker-debian-apps-1.scope"
                                          << "zirah-locker-debian-apps-1.scope" << 0u;
        QTest::newRow("the service manager itself") << "/user.slice/user-1000.slice/user@1000.service/init.scope" << "user"
                                                    << "/user.slice/user-1000.slice/user@1000.service/init.scope" << "init.scope" << 1000u;
        QTest::newRow("nowhere") << "/" << "other" << "" << "" << 0u;
        QTest::newRow("a slice only") << "/user.slice/user-1001.slice" << "other" << "" << "" << 1001u;
    }
    void places()
    {
        QFETCH(QString, cgroup);
        QFETCH(QString, kind);
        QFETCH(QString, path);
        QFETCH(QString, unit);
        QFETCH(uint, uid);
        const tmd::Place p = tmd::placeOf(cgroup);
        QCOMPARE(p.kind, kind);
        QCOMPARE(p.path, path);
        QCOMPARE(p.unit, unit);
        QCOMPARE(p.uid, uid);
        if (kind == QLatin1String("box")) QCOMPARE(p.box, QString(64, u'a'));
        if (kind == QLatin1String("boxnet")) QCOMPARE(p.box, QString(QTest::currentDataTag()).contains(QLatin1String("number")) ? QStringLiteral("fedora-45") : QStringLiteral("debian-apps"));
    }
    void appIds_data()
    {
        QTest::addColumn<QString>("unit");
        QTest::addColumn<QString>("id");
        QTest::addColumn<bool>("autostart");
        QTest::newRow("Zirah's launcher") << "app-zirah-org.zirah.Notes-482913.scope" << "org.zirah.Notes" << false;
        QTest::newRow("a name with digits") << "app-zirah-firefox-esr-104233.scope" << "firefox-esr" << false;
        QTest::newRow("a Windows app's entry") << "app-zirah-zirah-windows-notepad-plus-plus-0-552301.scope" << "zirah-windows-notepad-plus-plus-0" << false;
        QTest::newRow("at sign-in") << "app-zirah-autostart-zirah-clouds-221001.service" << "zirah-clouds" << true;
        QTest::newRow("freedesktop, scope") << "app-gnome-org.gnome.Maps-3021.scope" << "org.gnome.Maps" << false;
        QTest::newRow("freedesktop, service") << "app-flatpak-org.gnome.Maps@a1b2c3.service" << "org.gnome.Maps" << false;
        QTest::newRow("escaped dash") << "app-org.example.My\\x2dApp-1a2b.scope" << "org.example.My-App" << false;
        QTest::newRow("no launcher") << "app-org.gnome.Maps-ffee.scope" << "org.gnome.Maps" << false;
        QTest::newRow("not an app") << "pipewire.service" << "" << false;
    }
    void appIds()
    {
        QFETCH(QString, unit);
        QFETCH(QString, id);
        QFETCH(bool, autostart);
        bool a = !autostart;
        QCOMPARE(tmd::appIdOf(unit, &a), id);
        QCOMPARE(a, autostart);
    }
    void boxNames()
    {
        const QString id = QString(64, u'b');
        const QHash<QString, QString> names = tmd::boxNames(("[{\"id\":\"" + id + "\",\"names\":[\"debian-apps\"],\"image\":\"x\"},"
                                                            "{\"id\":\"short\",\"names\":[\"no\"]},{\"id\":\"" + QString(64, u'c') + "\",\"names\":[]}]").toUtf8());
        QCOMPARE(names.size(), 1);
        QCOMPARE(names.value(id), QStringLiteral("debian-apps"));
        QVERIFY(tmd::boxNames("").isEmpty());
    }
    // A box's app, as zirah-box run told its programs (ZIRAH_BOX_APP)
    void boxApps_data()
    {
        QTest::addColumn<QString>("told");
        QTest::addColumn<QString>("box");
        QTest::addColumn<QString>("id");
        QTest::addColumn<bool>("autostart");
        QTest::newRow("VS Code, Debian apps box") << "zirah-box-debian-apps-code" << "debian-apps" << "zirah-box-debian-apps-code" << false;
        QTest::newRow("at sign-in") << "autostart-zirah-box-eda-org.kicad.kicad" << "eda" << "zirah-box-eda-org.kicad.kicad" << true;
        QTest::newRow("a name the launcher wrote again") << "zirah-box-my-box-code" << "my box" << "zirah-box-my-box-code" << false;
        QTest::newRow("another box's app") << "zirah-box-fedora-apps-code" << "debian-apps" << "" << false;
        QTest::newRow("not a box's app") << "org.zirah.Notes" << "debian-apps" << "" << false;
        QTest::newRow("only the box") << "zirah-box-debian-apps-" << "debian-apps" << "" << false;
        QTest::newRow("other characters") << "zirah-box-debian-apps-code;x" << "debian-apps" << "" << false;
        QTest::newRow("a box not known yet") << "zirah-box-debian-apps-code" << "" << "" << false;
        QTest::newRow("nothing told") << "" << "debian-apps" << "" << false;
    }
    void boxApps()
    {
        QFETCH(QString, told);
        QFETCH(QString, box);
        QFETCH(QString, id);
        QFETCH(bool, autostart);
        bool a = !autostart;
        QCOMPARE(tmd::boxAppOf(told, box, &a), id);
        QCOMPARE(a, autostart);
    }
    // What a box's cgroup holds, shared out between the box and its apps
    void shareOut()
    {
        constexpr qint64 GiB = 1024LL * 1024 * 1024;
        using L = QList<qint64>;
        QCOMPARE(tmd::shareOut(1000, L{100, 300}), (L{250, 750}));
        // pages two programs map count once: less than their programs' sum
        QCOMPARE(tmd::shareOut(1000, L{100, 1900}), (L{50, 950}));
        // what no program maps (the box's /dev/shm): more
        QCOMPARE(tmd::shareOut(1000, L{100, 100, 300}), (L{200, 200, 600}));
        // nothing to go by: the box's
        QCOMPARE(tmd::shareOut(1000, L{0, 0, 0}), (L{1000, 0, 0}));
        QCOMPARE(tmd::shareOut(0, L{0, 5}), (L{0, 0}));
        // no count of the cgroup's: each keeps its own
        QCOMPARE(tmd::shareOut(-1, L{7, 9}), (L{7, 9}));
        QVERIFY(tmd::shareOut(5, L{}).isEmpty());
        // the parts add up, whatever rounding does
        const L thirds = tmd::shareOut(1001, L{1, 1, 1});
        QCOMPARE(thirds.at(0) + thirds.at(1) + thirds.at(2), 1001);
        QCOMPARE(thirds.at(1), 333);
        // a laptop's sizes, without overflowing
        const L big = tmd::shareOut(1300 * 1024LL * 1024, L{70 * 1024LL * 1024, 1270 * 1024LL * 1024});
        QCOMPARE(big.at(0) + big.at(1), 1300 * 1024LL * 1024);
        QVERIFY(qAbs(big.at(0) - qint64(1300.0 * 70 / 1340 * 1024 * 1024)) < 2);
        const L huge = tmd::shareOut(30 * GiB, L{1 * GiB, 29 * GiB});
        QCOMPARE(huge, (L{1 * GiB, 29 * GiB}));
    }

    // ---- what systemd says ----
    void systemdShow()
    {
        const QList<QHash<QString, QString>> b = tmd::showBlocks("Id=zirah-printbox.service\nResult=start-limit-hit\nNRestarts=4\nStatusText=\n\n"
                                                                 "Id=zirah-versiond.service\nResult=success\nIPAddressDeny=0.0.0.0/0 ::/0\nIPAddressAllow=127.0.0.0/8 ::1/128\n");
        QCOMPARE(b.size(), 2);
        QCOMPARE(b.at(0).value("Id"), QStringLiteral("zirah-printbox.service"));
        QCOMPARE(b.at(0).value("NRestarts"), QStringLiteral("4"));
        QVERIFY(b.at(0).contains("StatusText"));
        QVERIFY(!tmd::walledOff(b.at(0)));
        QVERIFY(tmd::walledOff(b.at(1)));
        QVERIFY(tmd::walledOff({{"PrivateNetwork", "yes"}}));
        QVERIFY(tmd::walledOff({{"IPAddressDeny", "any"}, {"IPAddressAllow", "localhost link-local"}}));
        // one address out in the world: not walled off
        QVERIFY(!tmd::walledOff({{"IPAddressDeny", "any"}, {"IPAddressAllow", "localhost 192.168.1.20/32"}}));
        QVERIFY(!tmd::walledOff({{"IPAddressDeny", "0.0.0.0/0"}}));
        // sealed Zirah: "disabled", but its .wants link in /usr starts it every time
        QVERIFY(tmd::startsWithTarget({{"UnitFileState", "disabled"}, {"WantedBy", "multi-user.target"}}, false));
        QVERIFY(tmd::startsWithTarget({{"WantedBy", "zirah-disk-health.service graphical.target"}}, false));
        QVERIFY(tmd::startsWithTarget({{"RequiredBy", "boot-complete.target"}}, false));
        QVERIFY(tmd::startsWithTarget({{"WantedBy", "default.target pipewire-pulse.service"}}, true));
        QVERIFY(!tmd::startsWithTarget({{"WantedBy", "pipewire-pulse.service pipewire.service"}}, true));
        QVERIFY(!tmd::startsWithTarget({{"WantedBy", "bluetooth.target"}}, false));   // only with a Bluetooth adapter
        QVERIFY(!tmd::startsWithTarget({{"WantedBy", "multi-user.target"}}, true));    // not a session's target
        QVERIFY(!tmd::startsWithTarget({}, false));
    }
    void systemdTimes()
    {
        QCOMPARE(tmd::systemdTime("@1767081123"), 1767081123LL);
        QCOMPARE(tmd::systemdTime(""), 0LL);
        QCOMPARE(tmd::systemdTime("n/a"), 0LL);
        QCOMPARE(tmd::systemdTime("Wed 2026-12-30 14:22:00 PKT"), QDateTime::fromString("2026-12-30 14:22:00", "yyyy-MM-dd HH:mm:ss").toSecsSinceEpoch());
        QCOMPARE(tmd::systemdSpan("10000000"), 10.0);
        QCOMPARE(tmd::systemdSpan("1min 30s"), 90.0);
        QCOMPARE(tmd::systemdSpan("250ms"), 0.25);
        QCOMPARE(tmd::systemdSpan("infinity"), -1.0);
    }
    void journalTries()
    {
        auto exit = [](qint64 ms, const char *code, const char *status) {
            return QStringLiteral(R"({"__REALTIME_TIMESTAMP":"%1","MESSAGE_ID":"%2","EXIT_CODE":"%3","EXIT_STATUS":"%4"})")
                .arg(ms * 1000).arg(QLatin1String(tmd::kUnitProcessExit), QLatin1String(code), QLatin1String(status)).toUtf8();
        };
        auto failed = [](qint64 ms) {
            return QStringLiteral(R"({"__REALTIME_TIMESTAMP":"%1","MESSAGE_ID":"%2"})").arg(ms * 1000).arg(QLatin1String(tmd::kUnitFailureResult)).toUtf8();
        };
        const qint64 t0 = 1767081668000;   // 14:21:08
        QList<QByteArray> lines;
        lines << exit(t0 - 3600000, "exited", "0");   // an hour earlier: a run of its own
        for (int i = 0; i < 5; ++i) {
            lines << exit(t0 + i * 13000, "exited", "1");
            lines << failed(t0 + i * 13000 + 5);       // its "failed" right after the exit: the same try
        }
        const QList<tmd::Try> t = tmd::tries(lines.join('\n'));
        QCOMPARE(t.size(), 5);
        QCOMPARE(t.first().atMs, t0);
        QCOMPARE(t.last().atMs, t0 + 52000);
        QVERIFY(!t.first().ok);
        // failed with no program ending (a timeout): a try too
        const QList<tmd::Try> u = tmd::tries(failed(t0) + "\n" + failed(t0 + 60000));
        QCOMPARE(u.size(), 2);
        // never more than 12
        QList<QByteArray> many;
        for (int i = 0; i < 30; ++i) many << exit(t0 + i * 1000, "killed", "9");
        QCOMPARE(tmd::tries(many.join('\n')).size(), 12);
        QVERIFY(tmd::tries("").isEmpty());
    }
    void failureWords()
    {
        tmd::Failure f = tmd::failure({{"Result", "start-limit-hit"}}, 5);
        QCOMPARE(f.line, QStringLiteral("Stopped with an error 5 times in a row, so it isn’t started again."));
        QVERIFY(f.words.contains("5 times"));
        f = tmd::failure({{"Result", "exit-code"}, {"ExecMainStatus", "203"}}, 1);
        QCOMPARE(f.line, QStringLiteral("Stopped with an error (code 203)."));
        QCOMPARE(tmd::failure({{"Result", "oom-kill"}}, 1).line, QStringLiteral("Ran out of memory."));
        QCOMPARE(tmd::failure({{"Result", "core-dump"}}, 1).line, QStringLiteral("It crashed."));
        QCOMPARE(tmd::failure({{"Result", "timeout"}}, 1).line, QStringLiteral("Took too long to start or stop."));
        QCOMPARE(tmd::failure({{"Result", "something-new"}}, 1).line, QStringLiteral("It stopped working."));
    }

    // ---- heat, power, words ----
    void nameOrder()
    {
        // as a session in C.UTF-8 sorts: case left aside, numbers as numbers
        QLocale::setDefault(QLocale::c());
        QStringList names{"Zirah Search", "Zirah calendars and contacts", "Box 10", "Zirah keyring", "box 2", "Zirah Jobs"};
        const QCollator order = tmd::nameOrder();
        std::sort(names.begin(), names.end(), [&](const QString &a, const QString &b) { return order.compare(a, b) < 0; });
        QCOMPARE(names, (QStringList{"box 2", "Box 10", "Zirah calendars and contacts", "Zirah Jobs", "Zirah keyring", "Zirah Search"}));
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
    }
    void heat()
    {
        // 8 cores: red at a whole core (12.5% of the whole processor)
        QCOMPARE(tmd::cpuHeat(0.5, 8), 0);
        QCOMPARE(tmd::cpuHeat(1.6, 8), 1);
        QCOMPARE(tmd::cpuHeat(10.3, 8), 2);
        QCOMPARE(tmd::cpuHeat(12.5, 8), 3);
        QCOMPARE(tmd::cpuHeat(30, 2), 2);   // 2 cores: 30% is 60% of a core
        const qint64 gb16 = 16LL << 30;
        QCOMPARE(tmd::memHeat(240LL << 20, gb16), 0);
        QCOMPARE(tmd::memHeat(520LL << 20, gb16), 1);
        QCOMPARE(tmd::memHeat(2240LL << 20, gb16), 2);
        QCOMPARE(tmd::memHeat(3LL << 30, gb16), 3);
        QCOMPARE(tmd::memHeat(1, 0), 0);
        QCOMPARE(tmd::netHeat(6e3), 0);
        QCOMPARE(tmd::netHeat(95e3), 1);
        QCOMPARE(tmd::netHeat(1.2e6), 2);
        QCOMPARE(tmd::netHeat(2e6), 3);
        QCOMPARE(tmd::gpuHeat(0.5), 0);
        QCOMPARE(tmd::gpuHeat(7), 1);
        QCOMPARE(tmd::gpuHeat(25), 3);
    }
    void power()
    {
        // the design's Web browser: 5.6% + 0.6 × 7% + 1.5 × 1.18 MB/s
        const double web = tmd::powerPoints(5.6, 7, 1.18e6);
        QCOMPARE(qRound(web * 100), 1157);
        QCOMPARE(tmd::powerLevel(web), 3);
        QCOMPARE(tmd::powerWord(tmd::powerLevel(web)), QStringLiteral("High"));
        QCOMPARE(tmd::powerHeat(web), 2);
        QCOMPARE(tmd::powerBars(web), 4);
        QCOMPARE(tmd::powerWord(tmd::powerLevel(0.3)), QStringLiteral("Very low"));
        QCOMPARE(tmd::powerBars(0.3), 1);
        QCOMPARE(tmd::powerWord(tmd::powerLevel(20)), QStringLiteral("Very high"));
        QCOMPARE(tmd::powerHeat(20), 3);
        // graphics that can't be read (-1) adds nothing
        QCOMPARE(tmd::powerPoints(1, -1, 0), 1.0);
        // busiest: each against its red
        QCOMPARE(tmd::busyness(12.5, 8, 0, -1), 1.0);
        QCOMPARE(tmd::busyness(0, 8, 1e6, 0), 0.5);
        QCOMPARE(tmd::busyness(0, 8, 0, 50), 2.0);
    }
    void numbers()
    {
        QCOMPARE(tmd::percent(0), QStringLiteral("0%"));
        QCOMPARE(tmd::percent(0.04), QStringLiteral("<0.1%"));
        QCOMPARE(tmd::percent(5.63), QStringLiteral("5.6%"));
        QCOMPARE(tmd::percent(31.4), QStringLiteral("31%"));
        QCOMPARE(tmd::gpuPercent(-1), QStringLiteral("—"));
        QCOMPARE(tmd::gpuPercent(0.4), QStringLiteral("<1%"));
        QCOMPARE(tmd::gpuPercent(6.6), QStringLiteral("7%"));
        QCOMPARE(tmd::rate(100), QStringLiteral("0"));
        QCOMPARE(tmd::rate(14000), QStringLiteral("14 kB/s"));
        QCOMPARE(tmd::rate(1180000), QStringLiteral("1.2 MB/s"));
        QCOMPARE(tmd::amount(9000000), QStringLiteral("9 MB"));
        QCOMPARE(tmd::amount(1900000000), QStringLiteral("1.9 GB"));
        QCOMPARE(tmd::amount(500), QStringLiteral("0 MB"));
        QCOMPARE(tmd::cpuTime(40), QStringLiteral("40 s"));
        QCOMPARE(tmd::cpuTime(41 * 60), QStringLiteral("41 min"));
        QCOMPARE(tmd::cpuTime(5 * 3600 + 28 * 60), QStringLiteral("5 h 28 min"));
        QCOMPARE(tmd::cpuTime(51 * 3600), QStringLiteral("2 d 3 h"));
        QCOMPARE(tmd::aboutShare(0), QStringLiteral("none"));
        QCOMPARE(tmd::aboutShare(0.004), QStringLiteral("under 1%"));
        QCOMPARE(tmd::aboutShare(0.342), QStringLiteral("about 34%"));
    }

    // ---- the note from when the cable came out ----
    void unpluggedNote()
    {
        const QByteArray onBattery = R"({"v":1,"boot":"b-1","onBattery":true,"unplugged":{"at":1767071520,"percent":100,"energyWh":50.00,"usage":{"/":900000000,"/system.slice/zirah-versiond.service":120000000}}})";
        tmd::Unplugged u = tmd::unplugged(onBattery, "b-1");
        QVERIFY(u.known);
        QVERIFY(u.onBattery);
        QCOMPARE(u.out.at, 1767071520LL);
        QCOMPARE(u.out.percent, 100);
        QCOMPARE(u.out.usage.value("/system.slice/zirah-versiond.service"), 120000000LL);
        QVERIFY(!u.in.valid());
        // from an earlier start: says nothing about this one
        QVERIFY(!tmd::unplugged(onBattery, "b-2").known);
        QVERIFY(!tmd::unplugged("", "b-1").known);
        QVERIFY(!tmd::unplugged(R"({"v":2,"boot":"b-1","onBattery":true,"unplugged":{"at":5}})", "b-1").known);
        const QByteArray back = R"({"v":1,"boot":"b-1","onBattery":false,"unplugged":{"at":1767071520,"percent":100,"energyWh":50.00,"usage":{"/a.service":10}},"pluggedIn":{"at":1767078000,"percent":74,"energyWh":37.00,"usage":{"/a.service":70}}})";
        u = tmd::unplugged(back, "b-1");
        QVERIFY(u.known);
        QVERIFY(!u.onBattery);
        QCOMPARE(u.in.percent, 74);
        // a cgroup's time on battery: then to now; one made after the cable came out: all of it
        QCOMPARE(tmd::usageBetween("/a.service", u.in.usage.value("/a.service"), u.out), 60LL);
        QCOMPARE(tmd::usageBetween("/new.service", 25, u.out), 25LL);
        QCOMPARE(tmd::usageBetween("/a.service", 4, u.out), 4LL);   // started again since: its own count
    }

    // ---- zirah-unplugged itself, on a made-up /sys and /proc ----
    void unpluggedHelper()
    {
#ifndef ZIRAH_UNPLUGGED_BIN
        QSKIP("built without the helper");
#else
        QTemporaryDir root, run;
        QVERIFY(root.isValid() && run.isValid());
        const QString ps = root.filePath("sys/class/power_supply");
        write(ps + "/AC/type", "Mains\n");
        write(ps + "/AC/online", "1\n");
        write(ps + "/BAT0/type", "Battery\n");
        write(ps + "/BAT0/present", "1\n");
        write(ps + "/BAT0/status", "Charging\n");
        write(ps + "/BAT0/capacity", "100\n");
        write(ps + "/BAT0/energy_now", "50000000\n");
        // a mouse's battery: never the computer's
        write(ps + "/hid-mouse-battery/type", "Battery\n");
        write(ps + "/hid-mouse-battery/scope", "Device\n");
        write(ps + "/hid-mouse-battery/status", "Discharging\n");
        write(root.filePath("proc/sys/kernel/random/boot_id"), "8d1c6a8e-0000-4000-8000-000000000001\n");
        const QString cg = root.filePath("sys/fs/cgroup");
        write(cg + "/cpu.stat", "usage_usec 900000000\n");
        write(cg + "/system.slice/cpu.stat", "usage_usec 400000000\n");
        write(cg + "/system.slice/zirah-versiond.service/cpu.stat", "usage_usec 120000000\nuser_usec 1\n");
        write(cg + "/system.slice/zirah-versiond.service/memory.stat", "anon 1\n");
        auto runIt = [&]() {
            QProcess p;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert("ZIRAH_UNPLUGGED_TEST_ROOT", root.path());
            env.insert("RUNTIME_DIRECTORY", run.path());
            p.setProcessEnvironment(env);
            p.start(QStringLiteral(ZIRAH_UNPLUGGED_BIN), {});
            QVERIFY(p.waitForFinished(10000));
            QCOMPARE(p.exitCode(), 0);
        };
        const QString state = run.filePath("state.json");
        const QString boot = "8d1c6a8e-0000-4000-8000-000000000001";

        // On the charger from the start: nothing to note
        runIt();
        QVERIFY(!QFile::exists(state));

        // The cable comes out
        write(ps + "/AC/online", "0\n");
        write(ps + "/BAT0/status", "Discharging\n");
        runIt();
        QByteArray j = read(state);
        tmd::Unplugged u = tmd::unplugged(j, boot);
        QVERIFY2(u.known, j.constData());
        QVERIFY(u.onBattery);
        QCOMPARE(u.out.percent, 100);
        QCOMPARE(qRound(u.out.energyWh), 50);
        QCOMPARE(u.out.usage.value("/"), 900000000LL);
        QCOMPARE(u.out.usage.value("/system.slice/zirah-versiond.service"), 120000000LL);
        QVERIFY(!u.out.usage.contains("/system.slice/zirah-versiond.service/memory.stat"));
        QVERIFY(QFileInfo(state).permissions().testFlag(QFileDevice::ReadOther));
        const qint64 at = u.out.at;
        QVERIFY(qAbs(at - QDateTime::currentSecsSinceEpoch()) < 60);

        // Still on battery (another event of the battery's): the first moment stays
        write(cg + "/system.slice/zirah-versiond.service/cpu.stat", "usage_usec 150000000\n");
        write(ps + "/BAT0/capacity", "90\n");
        runIt();
        QCOMPARE(read(state), j);

        // Back on the charger: the stretch's end, beside its start
        write(ps + "/AC/online", "1\n");
        write(ps + "/BAT0/status", "Charging\n");
        write(ps + "/BAT0/capacity", "74\n");
        write(cg + "/system.slice/zirah-versiond.service/cpu.stat", "usage_usec 180000000\n");
        runIt();
        j = read(state);
        u = tmd::unplugged(j, boot);
        QVERIFY(u.known);
        QVERIFY(!u.onBattery);
        QCOMPARE(u.out.at, at);
        QCOMPARE(u.out.usage.value("/system.slice/zirah-versiond.service"), 120000000LL);
        QCOMPARE(u.in.percent, 74);
        QCOMPARE(u.in.usage.value("/system.slice/zirah-versiond.service"), 180000000LL);
        QCOMPARE(tmd::usageBetween("/system.slice/zirah-versiond.service", u.in.usage.value("/system.slice/zirah-versiond.service"), u.out),
                 60000000LL);

        // Full on the charger, the charger's own event again: no change
        write(ps + "/BAT0/status", "Full\n");
        runIt();
        QCOMPARE(read(state), j);

        // A new start of the computer, on battery: a note of its own, never the old one's
        write(root.filePath("proc/sys/kernel/random/boot_id"), "8d1c6a8e-0000-4000-8000-000000000002\n");
        write(ps + "/AC/online", "0\n");
        write(ps + "/BAT0/status", "Discharging\n");
        runIt();
        u = tmd::unplugged(read(state), "8d1c6a8e-0000-4000-8000-000000000002");
        QVERIFY(u.known);
        QVERIFY(u.onBattery);
        QVERIFY(!tmd::unplugged(read(state), boot).known);

        // A desktop (no battery): nothing at all
        QTemporaryDir desk, deskRun;
        write(desk.filePath("sys/class/power_supply/AC/type"), "Mains\n");
        write(desk.filePath("sys/class/power_supply/AC/online"), "1\n");
        QProcess p;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("ZIRAH_UNPLUGGED_TEST_ROOT", desk.path());
        env.insert("RUNTIME_DIRECTORY", deskRun.path());
        p.setProcessEnvironment(env);
        p.start(QStringLiteral(ZIRAH_UNPLUGGED_BIN), {});
        QVERIFY(p.waitForFinished(10000));
        QCOMPARE(p.exitCode(), 0);
        QVERIFY(!QFile::exists(deskRun.filePath("state.json")));
#endif
    }
};

QTEST_GUILESS_MAIN(TestTaskManager)
#include "tst_taskmanager.moc"
