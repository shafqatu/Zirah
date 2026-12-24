// SPDX-License-Identifier: GPL-3.0-or-later
// Speed and Start-up (core/speedread.h, core/starts.h): the kernel's and
// systemd's texts, a made-up computer's /proc and /sys, the causes and their
// words, /etc/fstab's network drives, and the starts kept. Every name and
// number is made up; nothing of this computer's is read.
#include "speedread.h"
#include "starts.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>

#include <unistd.h>

using namespace doctor;

namespace
{
void put(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(text);
}

QByteArray meminfo(qint64 totalKb, qint64 availKb, qint64 swapTotalKb, qint64 swapFreeKb)
{
    return QStringLiteral("MemTotal: %1 kB\nMemFree: %2 kB\nMemAvailable: %2 kB\nBuffers: 0 kB\nCached: 0 kB\nSReclaimable: 0 kB\n"
                          "Shmem: 0 kB\nSwapTotal: %3 kB\nSwapFree: %4 kB\n")
        .arg(totalKb).arg(availKb).arg(swapTotalKb).arg(swapFreeKb).toUtf8();
}

QByteArray procStat(int pid, const char *comm, quint64 utime, quint64 stime, quint64 flags = 0)
{
    // pid (comm) state ppid pgrp session tty tpgid flags minflt cminflt majflt cmajflt utime stime cutime cstime prio nice threads itreal start
    return QStringLiteral("%1 (%2) S 1 %1 %1 0 -1 %3 0 0 0 0 %4 %5 0 0 20 0 1 0 1234 0 0").arg(pid).arg(QLatin1String(comm)).arg(flags).arg(utime).arg(stime).toUtf8();
}

/** A made-up computer: its /proc and /sys, changed between two readings */
struct Pretend
{
    QTemporaryDir dir;
    QString root() const { return dir.path(); }
    void proc(int pid, const char *comm, const QString &cgroup, qint64 memKb, quint64 ticks, uint uid = getuid())
    {
        const QString p = root() + QStringLiteral("/proc/%1/").arg(pid);
        put(p + "stat", procStat(pid, comm, ticks, 0));
        put(p + "status", QStringLiteral("Name:\t%1\nUid:\t%2\t%2\t%2\t%2\nRssAnon:\t%3 kB\nRssFile:\t999 kB\nRssShmem:\t0 kB\n").arg(QLatin1String(comm)).arg(uid).arg(memKb).toUtf8());
        put(p + "cgroup", ("0::" + cgroup + "\n").toUtf8());
    }
    void cpu(quint64 busy, quint64 idle) { put(root() + "/proc/stat", QStringLiteral("cpu  %1 0 0 %2 0 0 0 0 0 0\ncpu0 1 2 3 4\n").arg(busy).arg(idle).toUtf8()); }
    void pressure(const char *which, quint64 someTotal, double avg10 = 0)
    {
        put(root() + "/proc/pressure/" + which, QStringLiteral("some avg10=%1 avg60=0.00 avg300=0.00 total=%2\nfull avg10=0.00 avg60=0.00 avg300=0.00 total=0\n")
                                                     .arg(avg10, 0, 'f', 2).arg(someTotal).toUtf8());
    }
    void zone(int n, const char *type, int milli, int passiveMilli = 0)
    {
        const QString z = root() + QStringLiteral("/sys/class/thermal/thermal_zone%1/").arg(n);
        put(z + "type", QByteArray(type) + "\n");
        put(z + "temp", QByteArray::number(milli) + "\n");
        if (passiveMilli) { put(z + "trip_point_0_type", "passive\n"); put(z + "trip_point_0_temp", QByteArray::number(passiveMilli) + "\n"); }
    }
};

const QString kBox = QStringLiteral("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
}

class TstSpeed : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        // No real battery: an empty made-up /sys (powerstate.h)
        qputenv("ZIRAH_POWER_TEST_ROOT", m_power.path().toLocal8Bit());
        qputenv("XDG_STATE_HOME", m_state.path().toLocal8Bit());
    }

    // ---- the kernel's texts ----

    void stat()
    {
        const speed::CpuTimes a = speed::parseStat("cpu  100 0 100 700 100 0 0 0 0 0\ncpu0 1 1 1 1\n");
        QCOMPARE(a.total, quint64(1000));
        QCOMPARE(a.idle, quint64(800));
        const speed::CpuTimes b = speed::parseStat("cpu  400 0 100 1100 100 0 0 0 0 0\n");
        QCOMPARE(speed::busyPercent(a, b), 300.0 / 700.0 * 100.0);
        QCOMPARE(speed::busyPercent(b, a), 0.0);              // went backwards: nothing
        QCOMPARE(speed::parseStat("intr 1 2 3").total, quint64(0));
    }

    void pressure()
    {
        const speed::Pressure p = speed::parsePressure("some avg10=12.50 avg60=4.00 avg300=1.25 total=987654\nfull avg10=3.00 avg60=1.00 avg300=0.00 total=1234\n");
        QVERIFY(p.known);
        QCOMPARE(p.some10, 12.5);
        QCOMPARE(p.some60, 4.0);
        QCOMPARE(p.someTotal, quint64(987654));
        QCOMPARE(p.full10, 3.0);
        QCOMPARE(p.fullTotal, quint64(1234));
        QVERIFY(!speed::parsePressure("").known);
        QCOMPARE(speed::stallPercent(1000, 501000, 2000000), 25.0);
        QCOMPARE(speed::stallPercent(1000, 500, 2000000), 0.0);
    }

    void processes()
    {
        speed::Proc p;
        // A name with spaces and brackets in it: the last ")" ends it
        QVERIFY(speed::parseProcStat(procStat(42, "Web Content (x)", 300, 200), &p));
        QCOMPARE(p.pid, 42);
        QCOMPARE(p.comm, QStringLiteral("Web Content (x)"));
        QCOMPARE(p.ticks, quint64(500));
        QVERIFY(!speed::parseProcStat(procStat(2, "kthreadd", 0, 0, 0x00200000), &p));   // a kernel thread
        QVERIFY(!speed::parseProcStat("garbled", &p));

        uint uid = 0;
        QCOMPARE(speed::memOfStatus("Uid:\t1000\t1000\t1000\t1000\nRssAnon:\t  2048 kB\nRssFile:\t9999 kB\nRssShmem:\t1024 kB\n", &uid), qint64(3072 * 1024));
        QCOMPARE(uid, 1000u);
        QCOMPARE(speed::pssOfSmapsRollup("Rss: 900 kB\nPss: 800 kB\nPss_Anon: 300 kB\nPss_File: 400 kB\nPss_Shmem: 100 kB\n"), qint64(400 * 1024));
        QCOMPARE(speed::pssOfSmapsRollup("Pss: 800 kB\n"), qint64(800 * 1024));
        QCOMPARE(speed::ioOf("rchar: 5\nread_bytes: 4096\nwrite_bytes: 1024\n"), qint64(5120));
        QCOMPARE(speed::ioOf(""), qint64(-1));
        QCOMPARE(speed::cgroupOf("1:name=systemd:/x\n0::/user.slice/user-1000.slice/session-2.scope\n"), QStringLiteral("/user.slice/user-1000.slice/session-2.scope"));
    }

    void groups_data()
    {
        QTest::addColumn<QString>("cgroup");
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QString>("id");
        const QString user = QStringLiteral("/user.slice/user-1000.slice/user@1000.service/");
        QTest::newRow("zirah app") << user + "app.slice/app-zirah-org.mozilla.firefox-123456.service" << "app" << "org.mozilla.firefox";
        QTest::newRow("zirah app, dashes") << user + "app.slice/app-zirah-zirah-notes-654321.service" << "app" << "zirah-notes";
        QTest::newRow("sign-in app") << user + "app.slice/app-zirah-autostart-cloud-drive-777777.service" << "autostart" << "cloud-drive";
        QTest::newRow("windows app") << user + "app.slice/app-zirah-zirah-windows-notepad-0-424242.service" << "windows" << "notepad";
        QTest::newRow("box") << user + "user.slice/libpod-" + kBox + ".scope/container" << "box" << kBox;
        QTest::newRow("other launcher") << user + "app.slice/app-gnome-org.gnome.Maps-4242.scope" << "app" << "org.gnome.Maps";
        QTest::newRow("@ service") << user + "app.slice/app-org.example.Photo\\x2dFrame@ab12cd.service" << "app" << "org.example.Photo-Frame";
        QTest::newRow("user service") << user + "session.slice/pipewire.service" << "user" << "pipewire.service";
        QTest::newRow("system service") << "/system.slice/cups.service" << "service" << "cups.service";
        QTest::newRow("session") << "/user.slice/user-1000.slice/session-2.scope" << "process" << "wayfire";
    }
    void groups()
    {
        QFETCH(QString, cgroup);
        QFETCH(QString, kind);
        QFETCH(QString, id);
        const speed::Group g = speed::groupOf(cgroup, QStringLiteral("wayfire"));
        QCOMPARE(g.kind, kind);
        QCOMPARE(g.id, id);
    }

    void boxes()
    {
        const QByteArray json = "[{\"id\":\"" + kBox.toUtf8() + "\",\"names\":[\"debian-work\"],\"image\":\"x\"},{\"id\":\"ff\",\"names\":[]}]";
        const QHash<QString, QString> names = speed::boxNames(json);
        QCOMPARE(names.size(), 1);
        QCOMPARE(names.value(kBox), QStringLiteral("debian-work"));
        QVERIFY(speed::boxNames("not json").isEmpty());
    }

    // ---- heat ----

    void heatFromZones()
    {
        Pretend pc;
        pc.zone(0, "acpitz", 61000, 95000);
        pc.zone(1, "x86_pkg_temp", 93500, 100000);
        pc.zone(2, "iwlwifi_1", 120000);            // not the processor
        const speed::Heat h = speed::readHeat(pc.root());
        QCOMPARE(h.celsius, 93.5);
        QCOMPARE(h.hotAt, 95.0);                     // the lowest passive trip point
        QVERIFY(!h.throttleKnown);
        QCOMPARE(h.cooling, -1);
        QCOMPARE(h.speedShare, -1.0);
        QVERIFY(speed::readHeat(pc.root() + "/nothing").celsius < 0);
    }

    void throttleCounts()
    {
        // x86: only the processor's own counts say it
        Pretend pc;
        pc.zone(0, "x86_pkg_temp", 99000);
        const QString cpu = pc.root() + "/sys/devices/system/cpu/cpu0/";
        put(cpu + "thermal_throttle/core_throttle_count", "3\n");
        put(cpu + "thermal_throttle/package_throttle_count", "2\n");
        put(cpu + "cpufreq/scaling_cur_freq", "800000\n");
        put(cpu + "cpufreq/scaling_max_freq", "4000000\n");
        const speed::Heat a = speed::readHeat(pc.root());
        QVERIFY(a.throttleKnown);
        QCOMPARE(a.throttleCount, quint64(5));
        QCOMPARE(a.speedShare, 0.2);
        // Hot, slow and busy, but the counts didn't move: it didn't hold back
        QVERIFY(!speed::throttling(a, a, 100));
        put(cpu + "thermal_throttle/package_throttle_count", "9\n");
        QVERIFY(speed::throttling(a, speed::readHeat(pc.root()), 10));
    }

    void throttleBySpeed()
    {
        // No counts (ARM): well under its top speed while busy and hot
        Pretend pc;
        pc.zone(0, "cpu-thermal", 88000, 90000);
        const QString cpu = pc.root() + "/sys/devices/system/cpu/cpu0/cpufreq/";
        put(cpu + "scaling_cur_freq", "1200000\n");
        put(cpu + "scaling_max_freq", "2400000\n");
        const speed::Heat h = speed::readHeat(pc.root());
        QVERIFY(speed::throttling(h, h, 90));
        QVERIFY(!speed::throttling(h, h, 20));      // idle: slow because there's nothing to do
        pc.zone(0, "cpu-thermal", 70000, 90000);
        QVERIFY(!speed::throttling(h, speed::readHeat(pc.root()), 90));   // not hot
        // A cooling device at work says it plainly
        put(pc.root() + "/sys/class/thermal/cooling_device0/type", "thermal-cpufreq-0\n");
        put(pc.root() + "/sys/class/thermal/cooling_device0/cur_state", "2\n");
        put(pc.root() + "/sys/class/thermal/cooling_device1/type", "Fan\n");
        put(pc.root() + "/sys/class/thermal/cooling_device1/cur_state", "1\n");
        const speed::Heat c = speed::readHeat(pc.root());
        QCOMPARE(c.cooling, 1);
        QVERIFY(speed::throttling(c, c, 5));
    }

    void disks()
    {
        const QHash<QString, quint64> d = speed::diskBusyMs(
            "   8       0 sda 100 0 200 0 50 0 60 0 0 4321 0 0 0 0 0\n"
            "   8       1 sda1 100 0 200 0 50 0 60 0 0 1111 0 0 0 0 0\n"
            " 259       0 nvme0n1 1 0 2 0 3 0 4 0 0 77 0 0 0 0 0\n"
            "   7       0 loop0 1 0 2 0 3 0 4 0 0 99 0 0 0 0 0\n");
        QCOMPARE(d.size(), 2);
        QCOMPARE(d.value("sda"), quint64(4321));
        QCOMPARE(d.value("nvme0n1"), quint64(77));
    }

    void power()
    {
        const speed::Power p = speed::parsePower("mode=power-saver\nwhy=low\non-battery=1\nlow=1\nsaver-at=20\n");
        QCOMPARE(p.mode, QStringLiteral("power-saver"));
        QCOMPARE(p.why, QStringLiteral("low"));
        QCOMPARE(p.saverAt, 20);
    }

    // ---- a made-up computer, read twice ----

    void readingTwice()
    {
        Pretend pc;
        const QString user = QStringLiteral("/user.slice/user-%1.slice/user@%1.service/").arg(getuid());
        pc.cpu(100, 900);
        put(pc.root() + "/proc/meminfo", meminfo(8 * 1024 * 1024, 400 * 1024, 4 * 1024 * 1024, 1 * 1024 * 1024));
        pc.pressure("memory", 0);
        pc.pressure("io", 0);
        pc.pressure("cpu", 0);
        pc.proc(100, "firefox", user + "app.slice/app-zirah-org.mozilla.firefox-1.service", 2 * 1024 * 1024, 1000);
        pc.proc(101, "Isolated Web Co", user + "app.slice/app-zirah-org.mozilla.firefox-1.service", 1536 * 1024, 500);
        pc.proc(200, "chat", user + "user.slice/libpod-" + kBox + ".scope/container", 1100 * 1024, 10);
        pc.proc(300, "cupsd", "/system.slice/cups.service", 20 * 1024, 5, 0);
        put(pc.root() + "/proc/self/stat", "not a number dir");   // skipped
        const speed::Sample a = speed::collect(pc.root());
        QCOMPARE(a.procs.size(), 4);

        // Two seconds on: the processor busy, memory waits, Firefox working
        pc.cpu(100 + 300, 900 + 100);
        pc.pressure("memory", 600000, 22.0);
        pc.pressure("io", 100000);
        pc.proc(100, "firefox", user + "app.slice/app-zirah-org.mozilla.firefox-1.service", 2 * 1024 * 1024, 1000 + 200);
        pc.proc(101, "Isolated Web Co", user + "app.slice/app-zirah-org.mozilla.firefox-1.service", 1536 * 1024, 500 + 60);
        speed::Sample b = speed::collect(pc.root());
        b.at = a.at + 2000;

        const speed::Point pt = speed::pointBetween(a, b);
        QCOMPARE(qRound(pt.cpu), 75);
        QCOMPARE(qRound(pt.memWait), 30);
        QCOMPARE(qRound(pt.disk), 5);
        QVERIFY(pt.diskIsWait);
        QVERIFY(pt.swapping);

        const QList<speed::AppUse> apps = speed::appsBetween(a, b);
        QCOMPARE(apps.first().group.key(), QStringLiteral("app:org.mozilla.firefox"));
        QCOMPARE(apps.first().count, 2);
        QCOMPARE(apps.first().mem, qint64(3584) * 1024 * 1024);
        QCOMPARE(qRound(apps.first().cpu), 65);      // 260 of 400 ticks
        QCOMPARE(apps.at(1).group.kind, QStringLiteral("box"));

        const auto nameOf = [](const speed::AppUse &u) {
            return u.group.kind == QLatin1String("box") ? QStringLiteral("Debian work box") : u.group.id == QLatin1String("org.mozilla.firefox") ? QStringLiteral("Firefox") : u.group.id;
        };
        const QList<speed::Cause> causes = speed::causes(a, b, apps, nameOf);
        QVERIFY(causes.size() >= 2);
        QCOMPARE(causes.first().id, QStringLiteral("speed.memory"));
        QCOMPARE(causes.first().tone, QStringLiteral("warn"));
        QVERIFY(causes.first().title.contains(QLatin1String("using the disk as memory")));
        QVERIFY(causes.first().text.startsWith(QLatin1String("Firefox uses 3.5 GB, and Debian work box uses 1.1 GB.")));
        // The box is among the top: Lockers is offered, next to Task Manager
        QCOMPARE(causes.first().actions.size(), 2);
        QCOMPARE(causes.first().actions.at(1).toMap().value("id").toString(), QStringLiteral("app:org.zirah.Lockers"));
        QCOMPARE(speed::howMuch(causes.first(), causes), QStringLiteral("Most of it"));
        bool cpu = false;
        for (const speed::Cause &c : causes) cpu = cpu || (c.id == QLatin1String("speed.cpu") && c.title == QLatin1String("Firefox keeps the processor busy"));
        QVERIFY(cpu);
        // Memory going to and from the disk isn't counted twice as disk waits
        for (const speed::Cause &c : causes) QVERIFY(c.id != QLatin1String("speed.disk"));

        QVariantList fine;
        const QVariantList found = speed::findings(a, b, apps, nameOf, &fine);
        QCOMPARE(found.first().toMap().value("id").toString(), QStringLiteral("speed.memory"));
        QCOMPARE(found.first().toMap().value("weight").toInt(), 70);
        for (const QVariant &f : fine) QVERIFY(f.toMap().value("text").toString() != QLatin1String("Swap is fine"));
    }

    void quietComputer()
    {
        Pretend pc;
        pc.cpu(100, 900);
        put(pc.root() + "/proc/meminfo", meminfo(16 * 1024 * 1024, 12 * 1024 * 1024, 2 * 1024 * 1024, 2 * 1024 * 1024));
        pc.pressure("io", 0);
        pc.pressure("memory", 0);
        pc.zone(0, "cpu-thermal", 48000);
        const speed::Sample a = speed::collect(pc.root());
        pc.cpu(110, 1890);
        speed::Sample b = speed::collect(pc.root());
        b.at = a.at + 2000;
        QVariantList fine;
        const auto none = [](const speed::AppUse &u) { return u.group.id; };
        QVERIFY(speed::findings(a, b, speed::appsBetween(a, b), none, &fine).isEmpty());
        QStringList words;
        for (const QVariant &f : fine) words << f.toMap().value("text").toString();
        QCOMPARE(words, (QStringList{"Memory 25% used", "Swap is fine", "The processor isn’t busy", "No waiting for the disk", "Not too hot (48 °C)"}));
    }

    void batterySaver()
    {
        Pretend pc;
        pc.cpu(100, 900);
        put(pc.root() + "/proc/meminfo", meminfo(16 * 1024 * 1024, 12 * 1024 * 1024, 0, 0));
        put(pc.root() + "/run/zirah/power", "mode=power-saver\nwhy=low\non-battery=1\nlow=1\nsaver-at=20\n");
        // A laptop on its battery, at 18%
        put(m_power.path() + "/sys/class/power_supply/BAT0/type", "Battery\n");
        put(m_power.path() + "/sys/class/power_supply/BAT0/capacity", "18\n");
        put(m_power.path() + "/sys/class/power_supply/BAT0/status", "Discharging\n");
        const speed::Sample a = speed::collect(pc.root(), false), b = speed::collect(pc.root(), false);
        QDir(m_power.path() + "/sys").removeRecursively();
        const QList<speed::Cause> c = speed::causes(a, b, {}, [](const speed::AppUse &) { return QString(); });
        QCOMPARE(c.size(), 1);
        QCOMPARE(c.first().id, QStringLiteral("speed.saver"));
        QCOMPARE(c.first().text, QStringLiteral("It came on by itself at 20%; the battery is at 18% now."));
        QCOMPARE(speed::howMuch(c.first(), c), QStringLiteral("A little"));
        // Chosen by the person: theirs, not a cause
        put(pc.root() + "/run/zirah/power", "mode=power-saver\nwhy=chosen\n");
        QVERIFY(speed::causes(a, speed::collect(pc.root(), false), {}, [](const speed::AppUse &) { return QString(); }).isEmpty());
    }

    void laneWords()
    {
        QCOMPARE(speed::cpuWords(77.4), QStringLiteral("77% busy"));
        QCOMPARE(speed::memWords(96.6, true), QStringLiteral("97% · swap in use"));
        QCOMPARE(speed::diskWords(30, true), QStringLiteral("apps wait for it"));
        QCOMPARE(speed::diskWords(0.5, true), QStringLiteral("no waiting"));
        QCOMPARE(speed::heatWords(93.2), QStringLiteral("93 °C"));
    }

    // ---- start-up: systemd's texts ----

    void spans()
    {
        QCOMPARE(starts::parseSpan("2.345s"), qint64(2345));
        QCOMPARE(starts::parseSpan("1min 30.002s"), qint64(90002));
        QCOMPARE(starts::parseSpan("523ms"), qint64(523));
        QCOMPARE(starts::parseSpan("1h 2min"), qint64(3720000));
        QCOMPARE(starts::parseSpan("800us"), qint64(1));
        QCOMPARE(starts::parseSpan("soon"), qint64(-1));
    }

    void analyze()
    {
        starts::Facts f;
        QVERIFY(starts::parseAnalyze("Startup finished in 6.000s (firmware) + 1.000s (loader) + 1.500s (kernel) + 3.000s (initrd) + 10.000s (userspace) = 21.500s\n"
                                     "graphical.target reached after 9.9s in userspace.\n", &f));
        QCOMPARE(f.loader, quint64(1000000));
        QCOMPARE(f.firmware, quint64(7000000));     // counted back from the kernel's start, as systemd's own
        QCOMPARE(f.initrd, quint64(1500000));
        QCOMPARE(f.userspace, quint64(4500000));
        QCOMPARE(f.finish, quint64(14500000));
        const starts::Steps s = starts::stepsOf(f);
        QCOMPARE(s.firmware, qint64(6000));
        QCOMPARE(s.kernel, qint64(1500));
        QCOMPARE(s.initrd, qint64(3000));
        QCOMPARE(s.system, qint64(10000));
        QCOMPARE(s.total, qint64(6000 + 1000 + 14500));

        starts::Facts vm;   // a virtual machine: no firmware times, no initrd
        QVERIFY(starts::parseAnalyze("Startup finished in 2.1s (kernel) + 8.4s (userspace) = 10.5s\n", &vm));
        QCOMPARE(vm.firmware, quint64(0));
        QCOMPARE(vm.userspace, quint64(2100000));
        QCOMPARE(vm.finish, quint64(10500000));
        starts::Facts no;
        QVERIFY(!starts::parseAnalyze("Bootup is not yet finished (org.freedesktop.systemd1.Manager.FinishTimestampMonotonic=0).\n", &no));
    }

    void blame()
    {
        const QList<starts::Took> b = starts::parseBlame("          9.012s mnt-nas.mount\n1min 30.002s NetworkManager-wait-online.service\n    523ms zirah-shell-prep.service\n\n");
        QCOMPARE(b.size(), 3);
        QCOMPARE(b.at(0).unit, QStringLiteral("NetworkManager-wait-online.service"));
        QCOMPARE(b.at(0).ms, qint64(90002));
        QCOMPARE(b.at(1).unit, QStringLiteral("mnt-nas.mount"));
        QCOMPARE(b.at(2).ms, qint64(523));
    }

    void fstab()
    {
        const QList<starts::Mount> m = starts::parseFstab(
            "# /etc/fstab\n"
            "UUID=1234 / ext4 defaults 0 1\n"
            "//192.168.1.40/share /mnt/old\\040nas cifs credentials=/etc/nas,uid=1000 0 0\n"
            "nas.local:/export /mnt/music nfs defaults,nofail 0 0\n"
            "pat@files.example:/home /mnt/far fuse.sshfs _netdev,x-systemd.automount 0 0\n"
            "/dev/sdb1 /mnt/usb ext4 defaults,_netdev 0 0\n"
            "server:/x /mnt/later nfs4 noauto\n");
        QCOMPARE(m.size(), 6);
        QCOMPARE(m.at(1).mount, QStringLiteral("/mnt/old nas"));
        QVERIFY(m.at(1).network && m.at(1).waits && !m.at(1).nofail);
        QCOMPARE(starts::hostOf(m.at(1)), QStringLiteral("192.168.1.40"));
        QVERIFY(m.at(2).network && m.at(2).nofail && !m.at(2).waits);
        QCOMPARE(starts::hostOf(m.at(2)), QStringLiteral("nas.local"));
        QVERIFY(m.at(3).network && !m.at(3).waits);           // an automount waits for nobody
        QCOMPARE(starts::hostOf(m.at(3)), QStringLiteral("files.example"));
        QVERIFY(m.at(4).network);                             // _netdev says so
        QVERIFY(!m.at(5).waits);                              // noauto
        QVERIFY(!m.at(0).network);
    }

    void mountUnits()
    {
        QCOMPARE(starts::unitForMount("/mnt/nas"), QStringLiteral("mnt-nas.mount"));
        QCOMPARE(starts::unitForMount("/mnt/old nas/"), QStringLiteral("mnt-old\\x20nas.mount"));
        QCOMPARE(starts::unitForMount("/srv/my-drive"), QStringLiteral("srv-my\\x2ddrive.mount"));
        QCOMPARE(starts::unitForMount("/"), QStringLiteral("-.mount"));
        QCOMPARE(starts::plainUnit("mnt-old\\x20nas.mount"), QStringLiteral("Waiting for the drive at /mnt/old nas"));
        QCOMPARE(starts::plainUnit("NetworkManager-wait-online.service"), QStringLiteral("Waiting for the network"));
        QCOMPARE(starts::plainUnit("zirah-thing.service", "Zirah’s thing"), QStringLiteral("Zirah’s thing"));
        QCOMPARE(starts::plainUnit("odd.service"), QStringLiteral("odd"));
    }

    void startsLog()
    {
        const QList<starts::LogEvent> l = starts::parseStartsLog("1765700000 0.9.6 1 3 trying\n1765700090 0.9.6 1 3 ok\nbad line\n1765800000 0.9.7 2 3 failed no desktop\n");
        QCOMPARE(l.size(), 3);
        QCOMPARE(l.at(2).version, QStringLiteral("0.9.7"));
        QCOMPARE(l.at(2).tryNo, 2);
        QCOMPARE(l.at(2).reason, QStringLiteral("no desktop"));
    }

    // ---- the steps of a start ----

    void steps()
    {
        starts::Facts f;
        f.firmware = 7000000; f.loader = 1000000;
        f.initrd = 1500000; f.userspace = 16500000; f.finish = 20000000;   // 12 s of it waited for the disk's password
        f.unlock = 12000000;
        f.userStart = 50000000;                                              // 30 s at the login screen
        f.desktopReady = 53000000;
        const starts::Steps s = starts::stepsOf(f);
        QCOMPARE(s.firmware, qint64(6000));
        QCOMPARE(s.loader, qint64(1000));
        QCOMPARE(s.zirah, qint64(8000));       // 20 s to the login screen, less the password
        QCOMPARE(s.unlock, qint64(12000));
        QCOMPARE(s.atLogin, qint64(30000));
        QVERIFY(s.signinKnown);
        QCOMPARE(s.signin, qint64(3000));
        QCOMPARE(s.total, qint64(18000));
        // A desktop drawn long after the sign-in is one started again: not counted
        f.desktopReady = f.userStart + 900ULL * 1000000ULL;
        QVERIFY(!starts::stepsOf(f).signinKnown);
        // Firmware that counts from the first switch-on, after a restart: not this start's
        f.firmware = f.loader + 1053ULL * 1000000ULL;
        QCOMPARE(starts::stepsOf(f).firmware, qint64(0));
    }

    void keepingStarts()
    {
        QJsonArray all;
        for (int i = 0; i < 35; ++i) all = starts::added(all, QJsonObject{{"boot", QString::number(i)}, {"total", 1000.0 + i}});
        QCOMPARE(all.size(), 30);
        QCOMPARE(all.first().toObject().value("boot").toString(), QStringLiteral("34"));
        QCOMPARE(starts::added(all, QJsonObject{{"boot", "34"}, {"total", 1.0}}).first().toObject().value("total").toDouble(), 1034.0);
    }

    void recordOncePerStart()
    {
        QTemporaryDir root;
        put(root.path() + "/proc/sys/kernel/random/boot_id", "6f3e2c1a-0000-4000-8000-000000000001\n");
        QFile::remove(starts::startsFile());
        starts::Facts f;
        f.loader = 1000000; f.userspace = 3000000; f.finish = 0;
        // Not finished: nothing kept, and that's fine
        QVERIFY(starts::record(root.path(), &f));
        QVERIFY(starts::load().isEmpty());
        f.finish = 12000000;
        f.kernelRealtime = 1766500000LL * 1000000;
        f.apps = {{"chat.desktop", "Chat app", 6200}};
        f.waits = {{"/mnt/nas", "mnt-nas.mount", 9000, false}};
        QVERIFY(starts::record(root.path(), &f));
        QCOMPARE(starts::load().size(), 1);
        const QJsonObject e = starts::load().first().toObject();
        QCOMPARE(e.value("boot").toString(), QStringLiteral("6f3e2c1a-0000-4000-8000-000000000001"));
        QCOMPARE(e.value("when").toDouble(), 1766500000.0);
        QCOMPARE(e.value("total").toDouble(), 13000.0);   // the start menu, then 12 s to the login screen
        QCOMPARE(e.value("signin").toDouble(), -1.0);
        QCOMPARE(e.value("apps").toArray().first().toObject().value("cpu").toDouble(), 6200.0);
        // Signed out and in again: the same start, kept once
        f.finish = 99000000;
        QVERIFY(starts::record(root.path(), &f));
        QCOMPARE(starts::load().size(), 1);
        QCOMPARE(starts::load().first().toObject().value("total").toDouble(), 13000.0);
        // No boot id: nothing to key it by
        QTemporaryDir empty;
        QVERIFY(!starts::record(empty.path(), &f));
    }

    void slowerSinceAnApp()
    {
        // Newest first: four slow starts, after six quick ones; Chat app came with the first slow one
        QJsonArray all;
        const QJsonArray before{QJsonObject{{"file", "notes.desktop"}, {"name", "Notes"}}};
        const QJsonArray after{QJsonObject{{"file", "notes.desktop"}, {"name", "Notes"}}, QJsonObject{{"file", "chat.desktop"}, {"name", "Chat app"}}};
        const int totals[] = {38000, 39000, 38000, 37000, 25000, 24000, 26000, 23000, 25000, 24000};
        for (int i = 0; i < 10; ++i)
            all.append(QJsonObject{{"when", 1766000000.0 - i * 86400}, {"total", double(totals[i])},
                                   {"zirah", 14000.0}, {"signin", i < 4 ? 17000.0 : 4000.0}, {"apps", i < 4 ? after : before}});
        const starts::Slower s = starts::whySlower(all);
        QCOMPARE(s.count, 4);
        QCOMPARE(s.since, qint64(1766000000 - 3 * 86400));
        QCOMPARE(s.before, qint64(24500));
        QCOMPARE(s.kind, QStringLiteral("app"));
        QCOMPARE(s.name, QStringLiteral("Chat app"));
    }

    void slowerSinceADrive()
    {
        QJsonArray all;
        for (int i = 0; i < 8; ++i) {
            const bool slow = i < 3;
            all.append(QJsonObject{{"when", 1766000000.0 - i * 86400}, {"total", slow ? 33000.0 : 24000.0}, {"zirah", slow ? 23000.0 : 14000.0},
                                   {"signin", 3000.0}, {"waits", QJsonArray{QJsonObject{{"mount", "/mnt/nas"}, {"ok", !slow}, {"ms", slow ? 9000.0 : 200.0}}}}});
        }
        const starts::Slower s = starts::whySlower(all);
        QCOMPARE(s.count, 3);
        QCOMPARE(s.kind, QStringLiteral("drive"));
        QCOMPARE(s.name, QStringLiteral("/mnt/nas"));
    }

    void slowerSinceAnUpdate()
    {
        QJsonArray all;
        for (int i = 0; i < 6; ++i)
            all.append(QJsonObject{{"when", 1766000000.0 - i * 86400}, {"total", i < 2 ? 31000.0 : 22000.0}, {"zirah", i < 2 ? 21000.0 : 12000.0}});
        const QList<starts::LogEvent> log = starts::parseStartsLog("1765500000 0.9.6 1 3 ok\n1765913700 0.9.7 1 3 trying\n");
        const starts::Slower s = starts::whySlower(all, log);
        QCOMPARE(s.count, 2);
        QCOMPARE(s.kind, QStringLiteral("update"));
        QCOMPARE(s.name, QStringLiteral("0.9.7"));
    }

    void steadyStarts()
    {
        QJsonArray all;
        const int totals[] = {26000, 24000, 25000, 23000, 26000, 25000};
        for (int t : totals) all.append(QJsonObject{{"when", 1.0}, {"total", double(t)}});
        QCOMPARE(starts::whySlower(all).count, 0);
        QCOMPARE(starts::whySlower(QJsonArray{QJsonObject{{"total", 1.0}}}).count, 0);
    }

    void signInCosts()
    {
        QTemporaryDir slice;
        put(slice.path() + "/app-zirah-autostart-chat-123456.service/cpu.stat", "usage_usec 6200000\nuser_usec 5000000\n");
        put(slice.path() + "/app-zirah-autostart-cloud-drive-777777.service/cpu.stat", "usage_usec 3100000\n");
        put(slice.path() + "/app-zirah-org.mozilla.firefox-1.service/cpu.stat", "usage_usec 99\n");
        const QHash<QString, qint64> c = starts::signInCosts(slice.path());
        QCOMPARE(c.size(), 2);
        QCOMPARE(c.value("chat"), qint64(6200));
        QCOMPARE(c.value("cloud-drive"), qint64(3100));
    }

private:
    QTemporaryDir m_power, m_state;
};

int run_speed(int argc, char **argv)
{
    TstSpeed t;
    return QTest::qExec(&t, argc, argv);
}

#include "tst_speed.moc"
