// SPDX-License-Identifier: GPL-3.0-or-later
// The Wi-Fi switch's parts on made-up computers (a folder with its /sys):
// src/common/radioswitch.h reading which radio is off and how, and
// zirah-wifi-helper finding the cards it restarts.
#include "radioswitch.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

class TestWifi : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString at(const QString &p) const { return m_dir.path() + p; }
    std::string root() const { return m_dir.path().toStdString(); }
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
    void link(const QString &target, const QString &path)
    {
        QDir().mkpath(QFileInfo(at(path)).path());
        QVERIFY2(QFile::link(target.startsWith('/') ? at(target) : target, at(path)), qPrintable(path));
    }
    // A switch as /sys/class/rfkill shows it
    void rfkill(int n, const QByteArray &name, const QByteArray &type, bool soft, bool hard)
    {
        const QString d = QStringLiteral("/sys/class/rfkill/rfkill%1").arg(n);
        put(d + "/name", name);
        put(d + "/type", type);
        put(d + "/soft", soft ? "1" : "0");
        put(d + "/hard", hard ? "1" : "0");
    }
    // A Wi-Fi card: its radio (phy0) in /sys/class/ieee80211, the card in /sys/devices
    void pciCard(const QString &address, bool withRadio)
    {
        const QString dev = "/sys/devices/pci0000:00/0000:00:1d.0/" + address;
        put(dev + "/class", "0x028000");
        put(dev + "/remove", "");
        link("/sys/bus/pci", dev + "/subsystem");
        link(dev, "/sys/bus/pci/devices/" + address);
        if (withRadio) link(dev, "/sys/class/ieee80211/phy0/device");
        else QDir(at("/sys/class/ieee80211/phy0")).removeRecursively();
    }
    int helper(const QStringList &args)
    {
        QProcess p;
        p.setProcessChannelMode(QProcess::ForwardedChannels);
        p.start(QStringLiteral(ZIRAH_WIFI_HELPER), args);
        return p.waitForFinished(10000) ? p.exitCode() : -1;
    }

  private slots:
    void init()
    {
        qputenv("ZIRAH_WIFI_TEST_ROOT", m_dir.path().toUtf8());
        QDir(at("/sys")).removeRecursively();
        QDir().mkpath(at("/sys/bus/pci"));
        QDir().mkpath(at("/sys/class/ieee80211"));
    }

    // Nothing there: no card, nothing off
    void nothing()
    {
        const auto s = radioswitch::read(radioswitch::Kind::Wifi, root());
        QVERIFY(!s.card && !s.soft && !s.hard && !s.anySoft);
        QVERIFY(!radioswitch::wifiCardOnPci(root()));
    }

    // The aeroplane key through the kernel (rfkill-input): every radio soft-blocked
    void keySoftBlocks()
    {
        pciCard("0000:03:00.0", true);
        rfkill(0, "phy0", "wlan", true, false);
        rfkill(1, "hci0", "bluetooth", true, false);
        QDir().mkpath(at("/sys/class/bluetooth/hci0"));
        const auto w = radioswitch::read(radioswitch::Kind::Wifi, root());
        QVERIFY(w.card && w.soft && !w.hard && w.anySoft);
        const auto b = radioswitch::read(radioswitch::Kind::Bluetooth, root());
        QVERIFY(b.card && b.soft && !b.hard);
        QVERIFY(radioswitch::wifiCardOnPci(root()));
    }

    // The computer's own key wired to the card: hard, only the key lifts it
    void hardBlock()
    {
        pciCard("0000:03:00.0", true);
        rfkill(0, "phy0", "wlan", false, true);
        const auto s = radioswitch::read(radioswitch::Kind::Wifi, root());
        QVERIFY(s.card && s.hard && !s.soft && !s.anySoft);
    }

    // The laptop's own switch soft-blocked cuts the card (the card's own says hard):
    // lifting every soft block may lift it, so the switch tries before saying "press the key"
    void laptopSwitchCutsTheCard()
    {
        pciCard("0000:03:00.0", true);
        rfkill(0, "acer-wireless", "wlan", true, false);
        rfkill(1, "phy0", "wlan", false, true);
        const auto s = radioswitch::read(radioswitch::Kind::Wifi, root());
        QVERIFY(s.card && s.hard && !s.soft);
        QVERIFY(s.anySoft);
    }

    // acer-wmi on some Acers says its switch is hard-blocked while the card works:
    // the card's own switch wins
    void laptopSwitchThatLies()
    {
        pciCard("0000:03:00.0", true);
        rfkill(0, "acer-wireless", "wlan", false, true);
        rfkill(1, "phy0", "wlan", false, false);
        const auto s = radioswitch::read(radioswitch::Kind::Wifi, root());
        QVERIFY(s.card && !s.hard && !s.soft);
    }

    // The card is gone (the firmware cut it off the bus): the laptop's switch counts
    void cardGoneLaptopSwitchCounts()
    {
        rfkill(0, "acer-wireless", "wlan", false, true);
        const auto s = radioswitch::read(radioswitch::Kind::Wifi, root());
        QVERIFY(!s.card && s.hard);
        QVERIFY(!radioswitch::wifiCardOnPci(root()));
    }

    // A card Linux has no driver for doesn't count as one that stopped answering
    void cardWithoutDriver()
    {
        pciCard("0000:03:00.0", false);
        QVERIFY(radioswitch::wifiCardOnPci(root()));
        QVERIFY(!radioswitch::wifiCardOnPci(root(), true));
        put("/sys/bus/pci/drivers/iwlwifi/uevent", "");
        link("/sys/bus/pci/drivers/iwlwifi", "/sys/devices/pci0000:00/0000:00:1d.0/0000:03:00.0/driver");
        QVERIFY(radioswitch::wifiCardOnPci(root(), true));
    }

    // A card that lost its settings (the Acer's AX200, 28 December: the
    // command register back at 0, as the kernel dumped it), one that fell off
    // the bus (all ones), and ones that are fine or not the driver's
    void cardLostSettings()
    {
        const QString dev = "/sys/devices/pci0000:00/0000:00:1d.0/0000:07:00.0";
        const auto config = [&](const QByteArray &firstEight) {
            QFile f(at(dev + "/config"));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(firstEight + QByteArray(56, '\0'));
        };
        pciCard("0000:07:00.0", true);
        QVERIFY(!radioswitch::wifiCardLostSettings(root()));                    // no settings to read
        config(QByteArray::fromHex("8680232700001000"));                        // as the Acer's after the fault
        QVERIFY(!radioswitch::wifiCardLostSettings(root()));                    // no driver: not this
        put("/sys/bus/pci/drivers/iwlwifi/uevent", "");
        link("/sys/bus/pci/drivers/iwlwifi", dev + "/driver");
        QVERIFY(radioswitch::wifiCardLostSettings(root()));
        config(QByteArray::fromHex("8680232706041000"));                        // memory and bus master on: fine
        QVERIFY(!radioswitch::wifiCardLostSettings(root()));
        config(QByteArray::fromHex("ffffffffffffffff"));                        // gone from the bus
        QVERIFY(radioswitch::wifiCardLostSettings(root()));
        put(dev + "/power/runtime_status", "suspended");                        // asleep on purpose
        QVERIFY(!radioswitch::wifiCardLostSettings(root()));
        put(dev + "/power/runtime_status", "active");
        QVERIFY(radioswitch::wifiCardLostSettings(root()));
        put(dev + "/class", "0x020000");                                         // a wired card: not Wi-Fi's business
        QVERIFY(!radioswitch::wifiCardLostSettings(root()));
    }

    // The note a program leaves while it restarts the card: the others see it,
    // the one that left it doesn't, and only it takes it away; a note of a
    // program that's gone, or an old one, doesn't count
    void restartNote()
    {
        QTemporaryDir run;
        const std::string dir = run.path().toStdString(), note = radioswitch::restartNote(dir);
        QVERIFY(!radioswitch::restartingElsewhere(dir, "cp"));
        QVERIFY(radioswitch::writeRestartNote(dir, "shell"));
        QVERIFY(radioswitch::restartingElsewhere(dir, "cp"));
        QVERIFY(!radioswitch::restartingElsewhere(dir, "shell"));
        QVERIFY(!QFile::exists(QString::fromStdString(note + ".part")));
        radioswitch::removeRestartNote(dir, "cp");                              // not cp's
        QVERIFY(radioswitch::restartingElsewhere(dir, "cp"));
        QVERIFY(!radioswitch::restartingElsewhere(dir, "cp", -1));              // older than allowed
        radioswitch::removeRestartNote(dir, "shell");
        QVERIFY(!QFile::exists(QString::fromStdString(note)));
        QVERIFY(!radioswitch::restartingElsewhere(dir, "cp"));
        // A program that's gone: pid_max itself is never a program's number
        const QByteArray gone = QByteArray::fromStdString(radioswitch::firstLine("/proc/sys/kernel/pid_max"));
        QVERIFY(gone.toLong() > 0);
        QFile f(QString::fromStdString(note));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(gone + " shell\n");
        f.close();
        QVERIFY(!radioswitch::restartingElsewhere(dir, "cp"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("shell\n");                                                      // no program in it
        f.close();
        QVERIFY(!radioswitch::restartingElsewhere(dir, "cp"));
    }

    // Bluetooth's switch never counts for Wi-Fi, nor the other way round
    void kindsApart()
    {
        rfkill(0, "hci0", "bluetooth", true, true);
        QDir().mkpath(at("/sys/class/bluetooth/hci0"));
        const auto w = radioswitch::read(radioswitch::Kind::Wifi, root());
        QVERIFY(!w.card && !w.soft && !w.hard && !w.anySoft);
    }

    // Restart: a PCI card with its radio is taken out and the bus looked at again
    void restartPci()
    {
        pciCard("0000:03:00.0", true);
        put("/sys/bus/pci/rescan", "");
        QCOMPARE(helper({"restart"}), 0);
        QCOMPARE(get("/sys/devices/pci0000:00/0000:00:1d.0/0000:03:00.0/remove"), "1");
        QCOMPARE(get("/sys/bus/pci/rescan"), "1");
    }

    // A card whose driver gave up (no radio left) is still found by its class
    void restartCardWithoutRadio()
    {
        pciCard("0000:03:00.0", false);
        put("/sys/bus/pci/rescan", "");
        QCOMPARE(helper({"restart"}), 0);
        QCOMPARE(get("/sys/devices/pci0000:00/0000:00:1d.0/0000:03:00.0/remove"), "1");
    }

    // Other PCI devices are never touched
    void otherDevicesLeftAlone()
    {
        const QString eth = "/sys/devices/pci0000:00/0000:00:1f.6";
        put(eth + "/class", "0x020000");
        put(eth + "/remove", "");
        link("/sys/bus/pci", eth + "/subsystem");
        link(eth, "/sys/bus/pci/devices/0000:00:1f.6");
        put("/sys/bus/pci/rescan", "");
        QCOMPARE(helper({"restart"}), 3);   // "No Wi-Fi card to restart."
        QCOMPARE(get(eth + "/remove"), "");
        QCOMPARE(get("/sys/bus/pci/rescan"), "");
    }

    // A USB stick: the device itself (1-4), not its interface, is authorised again
    void restartUsb()
    {
        const QString usb = "/sys/devices/pci0000:00/0000:00:14.0/usb1/1-4";
        put(usb + "/authorized", "1");
        put(usb + "/1-4:1.0/authorized", "1");
        link("/sys/bus/usb", usb + "/subsystem");
        link("/sys/bus/usb", usb + "/1-4:1.0/subsystem");
        link(usb + "/1-4:1.0", "/sys/class/ieee80211/phy0/device");
        QCOMPARE(helper({"restart"}), 0);
        QCOMPARE(get(usb + "/authorized"), "1");          // 0, then 1
        QCOMPARE(get(usb + "/1-4:1.0/authorized"), "1");
    }

    // Made up in software (mac80211_hwsim): nothing to restart
    void virtualRadio()
    {
        const QString dev = "/sys/devices/virtual/mac80211_hwsim/hwsim0";
        put(dev + "/uevent", "");
        link(dev, "/sys/class/ieee80211/phy0/device");
        QCOMPARE(helper({"restart"}), 3);
    }

    void words()
    {
        QCOMPARE(helper({"unblock", "wifi"}), 0);        // (made up: nothing is written)
        QCOMPARE(helper({"unblock", "everything"}), 2);
        QCOMPARE(helper({"restart", "0000:00:1f.6"}), 2); // the helper finds the cards itself
        QCOMPARE(helper({}), 2);
    }
};

QTEST_GUILESS_MAIN(TestWifi)
#include "tst_wifi.moc"
