// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-power-helper on a made-up laptop (a folder with its /sys, /var and
// /run): which mode is in force plugged in, on battery and when it runs low,
// what the processor is told, and src/common/powerstate.h reading the same
// battery the same way.
#include "powerstate.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

class TestPower : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString at(const QString &p) const { return m_dir.path() + p; }
    void put(const QString &path, const QByteArray &text)
    {
        QDir().mkpath(QFileInfo(at(path)).path());
        QFile f(at(path));
        QVERIFY2(f.open(QIODevice::WriteOnly | QIODevice::Truncate), qPrintable(path));
        f.write(text + '\n');
    }
    QByteArray get(const QString &path) const
    {
        QFile f(at(path));
        return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
    }
    int helper(const QStringList &args)
    {
        QProcess p;
        p.setProcessChannelMode(QProcess::ForwardedChannels);
        p.start(QStringLiteral(ZIRAH_POWER_HELPER), args);
        return p.waitForFinished(10000) ? p.exitCode() : -1;
    }
    void battery(int percent, bool plugged, const QByteArray &status = {})
    {
        put("/sys/class/power_supply/BAT0/type", "Battery");
        put("/sys/class/power_supply/BAT0/capacity", QByteArray::number(percent));
        put("/sys/class/power_supply/BAT0/status", !status.isEmpty() ? status : QByteArray(plugged ? "Charging" : "Discharging"));
        put("/sys/class/power_supply/AC/type", "Mains");
        put("/sys/class/power_supply/AC/online", plugged ? "1" : "0");
    }
    QByteArray epp() const { return get("/sys/devices/system/cpu/cpufreq/policy0/energy_performance_preference"); }
    QByteArray profile() const { return get("/sys/firmware/acpi/platform_profile"); }
    QByteArray now(const QByteArray &key) const
    {
        for (const QByteArray &line : get("/run/zirah/power").split('\n'))
            if (line.startsWith(key + '=')) return line.mid(key.size() + 1);
        return {};
    }

  private slots:
    void init()
    {
        qputenv("ZIRAH_POWER_TEST_ROOT", m_dir.path().toUtf8());
        for (const char *d : {"/sys", "/var", "/run", "/proc", "/drivers"}) QDir(at(d)).removeRecursively();
        QDir().mkpath(at("/var/lib"));
        QDir().mkpath(at("/run"));
        for (const char *cpu : {"policy0", "policy4"}) {
            const QString p = QStringLiteral("/sys/devices/system/cpu/cpufreq/") + cpu;
            put(p + "/energy_performance_available_preferences", "default performance balance_performance balance_power power");
            put(p + "/energy_performance_preference", "balance_performance");
        }
        put("/sys/firmware/acpi/platform_profile_choices", "quiet balanced performance");
        put("/sys/firmware/acpi/platform_profile", "balanced");
    }

    // Nobody chose anything: plugged in as before, thriftier on battery, Power saver at 20%
    void aDayOnBattery()
    {
        battery(90, true);
        QCOMPARE(helper({"apply"}), 0);
        QCOMPARE(now("mode"), "balanced");
        QCOMPARE(epp(), "balance_performance");
        battery(90, false);
        QCOMPARE(helper({"apply"}), 0);
        QCOMPARE(now("mode"), "balanced");
        QCOMPARE(now("on-battery"), "1");
        QCOMPARE(epp(), "balance_power");
        QCOMPARE(get("/sys/devices/system/cpu/cpufreq/policy4/energy_performance_preference"), "balance_power");
        QCOMPARE(profile(), "balanced");
        battery(20, false);
        QCOMPARE(helper({"on-battery", "refresh"}), 0);
        QCOMPARE(now("mode"), "power-saver");
        QCOMPARE(now("why"), "low");
        QCOMPARE(epp(), "power");
        QCOMPARE(profile(), "quiet");
        // A battery that reads a point higher for a moment doesn't switch it back and forth
        battery(22, false);
        helper({"on-battery", "refresh"});
        QCOMPARE(now("mode"), "power-saver");
        battery(22, true);
        QCOMPARE(helper({"apply"}), 0);
        QCOMPARE(now("mode"), "balanced");
        QCOMPARE(now("low"), "0");
        QCOMPARE(epp(), "balance_performance");
        QCOMPARE(profile(), "balanced");
    }

    // Performance plugged in stays Performance plugged in, and isn't it on battery
    void aModeForEach()
    {
        battery(80, true);
        QCOMPARE(helper({"mode", "performance"}), 0);
        QCOMPARE(epp(), "performance");
        battery(80, false);
        helper({"apply"});
        QCOMPARE(now("mode"), "balanced");
        QCOMPARE(helper({"on-battery", "mode", "performance"}), 0);
        QCOMPARE(now("mode"), "performance");
        // Chosen at 80%, so Power saver still comes on when it's low
        battery(19, false);
        helper({"on-battery", "refresh"});
        QCOMPARE(now("mode"), "power-saver");
        // Chosen again now: that one stays until the charger
        QCOMPARE(helper({"on-battery", "mode", "performance"}), 0);
        QCOMPARE(now("mode"), "performance");
        QCOMPARE(now("why"), "asked");
        battery(12, false);
        helper({"on-battery", "refresh"});
        QCOMPARE(now("mode"), "performance");
        battery(12, true);
        helper({"apply"});
        battery(12, false);
        helper({"apply"});
        QCOMPARE(now("mode"), "power-saver");
        QCOMPARE(now("why"), "low");
    }

    // The low-battery card's button, at any percentage
    void saverNow()
    {
        battery(60, true);
        QVERIFY(helper({"on-battery", "saver-now"}) != 0);
        battery(60, false);
        QCOMPARE(helper({"on-battery", "saver-now"}), 0);
        QCOMPARE(now("mode"), "power-saver");
        QCOMPARE(now("why"), "asked");
        battery(61, true);
        helper({"apply"});
        QCOMPARE(now("mode"), "balanced");
    }

    void neverByItself()
    {
        battery(50, false);
        QCOMPARE(helper({"on-battery", "saver-at", "0"}), 0);
        battery(4, false);
        helper({"on-battery", "refresh"});
        QCOMPARE(now("mode"), "balanced");
        QVERIFY(helper({"on-battery", "saver-at", "21"}) != 0);
        QVERIFY(helper({"on-battery", "mode", "turbo"}) != 0);
    }

    // Whoever chose Power saver before there were two modes keeps it on battery too
    void saverFromBefore()
    {
        put("/var/lib/zirah/power.conf", "# Zirah's power settings\nmode=power-saver");
        battery(90, false);
        helper({"apply"});
        QCOMPARE(now("mode"), "power-saver");
        QCOMPARE(now("why"), "chosen");
        // Performance for the desk doesn't take it from the battery
        battery(90, true);
        QCOMPARE(helper({"mode", "performance"}), 0);
        QCOMPARE(epp(), "performance");
        battery(90, false);
        helper({"apply"});
        QCOMPARE(now("mode"), "power-saver");
    }

    // A game: Performance plugged in, never Power saver on battery unless it's low;
    // updates wait while it says so (src/common/powerstate.h)
    void aGame()
    {
        battery(80, true);
        QCOMPARE(helper({"game", "on", "wait"}), 0);
        QCOMPARE(now("mode"), "performance");
        QCOMPARE(now("why"), "game");
        QCOMPARE(epp(), "performance");
        QVERIFY(get("/run/zirah/game-playing").contains("wait=1"));
        put("/var/lib/zirah/power.conf", "# Zirah's power settings\nmode-battery=power-saver");
        battery(80, false);
        helper({"on-battery", "refresh"});
        QCOMPARE(now("mode"), "balanced");
        QCOMPARE(now("why"), "game");
        battery(15, false);
        helper({"on-battery", "refresh"});
        QCOMPARE(now("mode"), "power-saver");
        QCOMPARE(now("why"), "low");
        // Power saver chosen for the desk stays Power saver
        battery(60, true);
        put("/var/lib/zirah/power.conf", "# Zirah's power settings\nmode=power-saver");
        helper({"apply"});
        QCOMPARE(now("mode"), "power-saver");
        QCOMPARE(helper({"game", "off"}), 0);
        QVERIFY(!QFile::exists(at("/run/zirah/game-playing")));
        QCOMPARE(helper({"game", "on"}), 0);
        QVERIFY(get("/run/zirah/game-playing").contains("wait=0"));
        QCOMPARE(helper({"game", "on", "now"}), 2);
        QCOMPARE(helper({"game", "off"}), 0);
    }

    // A desktop computer nobody chose a mode on keeps its firmware's
    void aDesktop()
    {
        put("/sys/devices/system/cpu/cpufreq/policy0/energy_performance_preference", "performance");
        put("/sys/class/power_supply/hidpp_battery_0/type", "Battery");
        put("/sys/class/power_supply/hidpp_battery_0/scope", "Device");
        put("/sys/class/power_supply/hidpp_battery_0/status", "Discharging");
        put("/sys/class/power_supply/hidpp_battery_0/capacity", "9");
        QCOMPARE(helper({"apply"}), 0);
        QCOMPARE(epp(), "performance");
        QCOMPARE(now("on-battery"), "0");
        QVERIFY(!zirah::power::read().hasBattery);
        QCOMPARE(helper({"mode", "power-saver"}), 0);
        QCOMPARE(epp(), "power");
    }

    void theBatteryAsRead()
    {
        battery(43, false);
        QVERIFY(zirah::power::read().onBattery);
        QCOMPARE(zirah::power::read().percent, 43);
        battery(80, true, "Not charging");     // held at 80% by the charge limit
        QVERIFY(!zirah::power::read().onBattery);
        helper({"apply"});
        QCOMPARE(now("on-battery"), "0");
        // Charged through USB-C: the mains port says no, the USB one yes
        battery(50, false, "Not charging");
        put("/sys/class/power_supply/ucsi0/type", "USB");
        put("/sys/class/power_supply/ucsi0/online", "1");
        QVERIFY(!zirah::power::read().onBattery);
        helper({"apply"});
        QCOMPARE(now("on-battery"), "0");
    }

    // App updates put off are asked for once, when the power is back
    void theStoresMark()
    {
        put("/run/zirah/store-waits-for-power", "");
        battery(70, false);
        helper({"apply"});
        QVERIFY(QFile::exists(at("/run/zirah/store-waits-for-power")));
        battery(70, true);
        helper({"apply"});
        QVERIFY(!QFile::exists(at("/run/zirah/store-waits-for-power")));
    }

    // Deeper saving: on battery what can sleep does, and on the charger all of
    // it is as it was; switched off, nothing is changed
    void deeperSaving()
    {
        put("/sys/module/pcie_aspm/parameters/policy", "[default] performance powersave powersupersave");
        const QString disk = "/sys/bus/pci/devices/0000:01:00.0", nv = "/sys/bus/pci/devices/0000:02:00.0", usbc = "/sys/bus/pci/devices/0000:00:14.0";
        put(disk + "/vendor", "0x8086");
        put(disk + "/power/control", "on");
        put(nv + "/vendor", "0x10de");
        put(nv + "/power/control", "on");
        put(usbc + "/vendor", "0x8086");
        put(usbc + "/power/control", "on");
        // A Wi-Fi card is left awake (docs/design.md, "When Wi-Fi stops")
        const QString wifi = "/sys/bus/pci/devices/0000:07:00.0";
        put(wifi + "/vendor", "0x8086");
        put(wifi + "/class", "0x028000");
        put(wifi + "/power/control", "on");
        QDir().mkpath(at("/drivers/xhci_hcd"));
        QVERIFY(QFile::link(at("/drivers/xhci_hcd"), at(usbc + "/driver")));
        // The camera inside, a mouse in a socket, a keyboard inside
        const QString cam = "/sys/bus/usb/devices/1-5", mouse = "/sys/bus/usb/devices/1-2", keys = "/sys/bus/usb/devices/1-7";
        put(cam + "/port/connect_type", "hardwired");
        put(cam + "/power/control", "on");
        put(cam + "/1-5:1.0/bInterfaceClass", "0e");
        put(mouse + "/port/connect_type", "hotplug");
        put(mouse + "/power/control", "on");
        put(keys + "/port/connect_type", "hardwired");
        put(keys + "/power/control", "on");
        put(keys + "/1-7:1.0/bInterfaceClass", "03");
        put("/proc/sys/kernel/nmi_watchdog", "1");
        put("/proc/sys/vm/dirty_writeback_centisecs", "500");
        put("/sys/devices/system/cpu/intel_pstate/no_turbo", "0");

        battery(80, false);
        QCOMPARE(helper({"apply"}), 0);
        QCOMPARE(get("/sys/module/pcie_aspm/parameters/policy"), "powersupersave");
        QCOMPARE(get(disk + "/power/control"), "auto");
        QCOMPARE(get(nv + "/power/control"), "on");          // the NVIDIA card's own rule
        QCOMPARE(get(usbc + "/power/control"), "on");        // a driver left alone
        QCOMPARE(get(wifi + "/power/control"), "on");        // a Wi-Fi card
        QCOMPARE(get(cam + "/power/control"), "auto");
        QCOMPARE(get(mouse + "/power/control"), "on");
        QCOMPARE(get(keys + "/power/control"), "on");
        QCOMPARE(get("/proc/sys/kernel/nmi_watchdog"), "0");
        QCOMPARE(get("/proc/sys/vm/dirty_writeback_centisecs"), "1500");
        QCOMPARE(get("/sys/devices/system/cpu/intel_pstate/no_turbo"), "0");   // boost stops in Power saver only
        QCOMPARE(helper({"on-battery", "saver-now"}), 0);
        QCOMPARE(get("/sys/devices/system/cpu/intel_pstate/no_turbo"), "1");

        battery(80, true);
        QCOMPARE(helper({"apply"}), 0);
        QCOMPARE(get("/sys/module/pcie_aspm/parameters/policy"), "default");
        QCOMPARE(get(disk + "/power/control"), "on");
        QCOMPARE(get(cam + "/power/control"), "on");
        QCOMPARE(get("/proc/sys/kernel/nmi_watchdog"), "1");
        QCOMPARE(get("/proc/sys/vm/dirty_writeback_centisecs"), "500");
        QCOMPARE(get("/sys/devices/system/cpu/intel_pstate/no_turbo"), "0");
        QVERIFY(!QFile::exists(at("/run/zirah/power-deep")));

        // A device a rule of its own put to sleep is left so on the charger
        put(disk + "/power/control", "auto");
        battery(80, false);
        helper({"apply"});
        battery(80, true);
        helper({"apply"});
        QCOMPARE(get(disk + "/power/control"), "auto");
        put(disk + "/power/control", "on");

        // Switched off: on battery nothing changes; on again: at once
        QCOMPARE(helper({"on-battery", "deep", "off"}), 0);
        battery(80, false);
        QCOMPARE(helper({"apply"}), 0);
        QCOMPARE(get(disk + "/power/control"), "on");
        QCOMPARE(get("/proc/sys/kernel/nmi_watchdog"), "1");
        QCOMPARE(helper({"on-battery", "deep", "on"}), 0);
        QCOMPARE(get(disk + "/power/control"), "auto");
        QCOMPARE(helper({"on-battery", "deep", "off"}), 0);
        QCOMPARE(get(disk + "/power/control"), "on");
        QCOMPARE(get("/proc/sys/kernel/nmi_watchdog"), "1");
    }

    // Power saver's graphics chip (option 15): Intel's top clock down to its
    // efficient one, AMD's power-saving profile; not while the AI is on the chip
    void graphicsCap()
    {
        put("/sys/class/drm/card0/gt_RP1_freq_mhz", "1000");
        put("/sys/class/drm/card0/gt_max_freq_mhz", "1150");
        put("/sys/class/drm/card0-eDP-1/status", "connected");                 // a screen, not a card
        put("/sys/class/drm/card1/device/tile0/gt0/freq0/rpe_freq", "1400");
        put("/sys/class/drm/card1/device/tile0/gt0/freq0/max_freq", "2050");
        // (as the kernel shows it: RDNA's table, the profile in use starred)
        const auto amdTable = [this](int inUse) {
            const auto star = [inUse](int i) { return i == inUse ? "*" : " "; };
            put("/sys/class/drm/card2/device/pp_power_profile_mode",
                QByteArray("PROFILE_INDEX(NAME) CLOCK_TYPE(NAME) FPS MinActiveFreqType MinActiveFreq\n")
                + " 0 BOOTUP_DEFAULT" + star(0) + ":\n"
                + "                    0(       GFXCLK)       0       5       1       0\n"
                + " 1 3D_FULL_SCREEN" + star(1) + ":\n"
                + "                    0(       GFXCLK)       1       5       1       0\n"
                + " 2   POWER_SAVING" + star(2) + ":\n"
                + "                    0(       GFXCLK)       0       5       1       0\n"
                + " 3          VIDEO" + star(3) + ":\n"
                + " 6         CUSTOM" + star(6) + ":");
        };
        amdTable(0);
        put("/sys/class/drm/card3/gt_RP1_freq_mhz", "900");                    // set lower by hand: left alone
        put("/sys/class/drm/card3/gt_max_freq_mhz", "700");
        const QString amd = "/sys/class/drm/card2/device/pp_power_profile_mode", xe = "/sys/class/drm/card1/device/tile0/gt0/freq0/max_freq";

        battery(80, false);
        QCOMPARE(helper({"apply"}), 0);
        QCOMPARE(get("/sys/class/drm/card0/gt_max_freq_mhz"), "1150");          // Balanced: as it was
        QCOMPARE(helper({"on-battery", "saver-now"}), 0);
        QCOMPARE(get("/sys/class/drm/card0/gt_max_freq_mhz"), "1000");
        QCOMPARE(get(xe), "1400");
        QCOMPARE(get(amd), "2");
        amdTable(2);
        QCOMPARE(get("/sys/class/drm/card3/gt_max_freq_mhz"), "700");
        QCOMPARE(helper({"on-battery", "refresh"}), 0);                         // (nothing more to change)
        QCOMPARE(get(amd).left(19), "PROFILE_INDEX(NAME)");

        // The AI starts on the chip: the cap steps aside; it stops: back
        put("/run/zirah/test-ai-on-graphics", "");
        QCOMPARE(helper({"graphics"}), 0);
        QCOMPARE(get("/sys/class/drm/card0/gt_max_freq_mhz"), "1150");
        QCOMPARE(get(xe), "2050");
        QCOMPARE(get(amd), "0");
        amdTable(0);
        QFile::remove(at("/run/zirah/test-ai-on-graphics"));
        QCOMPARE(helper({"graphics"}), 0);
        QCOMPARE(get("/sys/class/drm/card0/gt_max_freq_mhz"), "1000");
        QCOMPARE(get(amd), "2");
        amdTable(2);

        // A window goes full screen (a game, a film): the cap steps aside;
        // none is any more: back. The AI stopping meanwhile doesn't bring it back
        QCOMPARE(helper({"on-battery", "full-screen", "on"}), 0);
        QVERIFY(QFile::exists(at("/run/zirah/power-full-screen")));
        QCOMPARE(get("/sys/class/drm/card0/gt_max_freq_mhz"), "1150");
        QCOMPARE(get(xe), "2050");
        QCOMPARE(get(amd), "0");
        amdTable(0);
        put("/run/zirah/test-ai-on-graphics", "");
        QCOMPARE(helper({"graphics"}), 0);
        QFile::remove(at("/run/zirah/test-ai-on-graphics"));
        QCOMPARE(helper({"graphics"}), 0);
        QCOMPARE(get("/sys/class/drm/card0/gt_max_freq_mhz"), "1150");
        QCOMPARE(helper({"on-battery", "refresh"}), 0);
        QCOMPARE(get("/sys/class/drm/card0/gt_max_freq_mhz"), "1150");
        QCOMPARE(helper({"on-battery", "full-screen", "off"}), 0);
        QVERIFY(!QFile::exists(at("/run/zirah/power-full-screen")));
        QCOMPARE(get("/sys/class/drm/card0/gt_max_freq_mhz"), "1000");
        QCOMPARE(get(amd), "2");
        amdTable(2);
        QCOMPARE(helper({"on-battery", "full-screen", "sideways"}), 2);   // (only on and off)

        // Plugged in: all as it was, and a full screen said before is forgotten.
        // (Full screen put the chip back already, so the charger writes nothing to it)
        QCOMPARE(helper({"on-battery", "full-screen", "on"}), 0);
        QCOMPARE(get(amd), "0");
        amdTable(0);
        battery(80, true);
        QCOMPARE(helper({"apply"}), 0);
        QVERIFY(!QFile::exists(at("/run/zirah/power-full-screen")));
        QCOMPARE(get("/sys/class/drm/card0/gt_max_freq_mhz"), "1150");
        QCOMPARE(get(xe), "2050");
        QCOMPARE(get(amd).left(19), "PROFILE_INDEX(NAME)");                    // (left as the kernel shows it)
        QVERIFY(!QFile::exists(at("/run/zirah/power-deep")));
        // Said while plugged in: nothing is kept
        QCOMPARE(helper({"on-battery", "full-screen", "on"}), 0);
        QVERIFY(!QFile::exists(at("/run/zirah/power-full-screen")));
        // Unplugged again with nothing full screen: in Power saver capped as before
        battery(80, false);
        QCOMPARE(helper({"apply"}), 0);
        QCOMPARE(get("/sys/class/drm/card0/gt_max_freq_mhz"), "1150");          // (Balanced again)
        QCOMPARE(helper({"on-battery", "saver-now"}), 0);
        QCOMPARE(get("/sys/class/drm/card0/gt_max_freq_mhz"), "1000");
    }
};

QTEST_GUILESS_MAIN(TestPower)
#include "tst_power.moc"
