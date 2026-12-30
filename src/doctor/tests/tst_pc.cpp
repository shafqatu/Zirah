// SPDX-License-Identifier: GPL-3.0-or-later
// "Will Zirah work on this computer?": the reading (a made-up /sys of a
// made-up laptop, the board's "Altura Vanta 15") and the deciding.
#include "pcdecide.h"
#include "pcread.h"
#include "../../common/checkid.h"
#include "../../language/englishcounts.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include <unistd.h>

// A made-up /sys with only the PCI devices a storage case needs
class FakeSys
{
public:
    QTemporaryDir dir;
    QString root() const { return dir.path(); }
    void put(const QString &path, const QByteArray &bytes)
    {
        const QString full = root() + path;
        QDir().mkpath(QFileInfo(full).absolutePath());
        QFile f(full);
        if (f.open(QIODevice::WriteOnly)) f.write(bytes);
    }
    // A PCI device; `remapped` writes ahci's remapped_nvme (-1: a Linux without it)
    void pci(const QString &slot, const char *cls, const char *vendor, const char *device, const QString &driver = {}, int remapped = -1)
    {
        const QString d = QStringLiteral("/sys/bus/pci/devices/") + slot;
        put(d + QStringLiteral("/class"), QByteArray("0x") + cls + "\n");
        put(d + QStringLiteral("/vendor"), QByteArray("0x") + vendor + "\n");
        put(d + QStringLiteral("/device"), QByteArray("0x") + device + "\n");
        if (remapped >= 0) put(d + QStringLiteral("/remapped_nvme"), QByteArray::number(remapped) + "\n");
        if (!driver.isEmpty()) {
            QDir().mkpath(root() + QStringLiteral("/sys/bus/pci/drivers/") + driver);
            QFile::link(root() + QStringLiteral("/sys/bus/pci/drivers/") + driver, root() + d + QStringLiteral("/driver"));
        }
    }
};

class TstPc : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    // English as people read it: "1 SSD hidden", not the source's "1 SSD(s) hidden"
    zirah::language::EnglishCounts m_english;
    QString root() const { return m_dir.path(); }

    void put(const QString &path, const QByteArray &bytes)
    {
        const QString full = root() + path;
        QDir().mkpath(QFileInfo(full).absolutePath());
        QFile f(full);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(bytes);
    }
    void link(const QString &path, const QString &driver)
    {
        const QString full = root() + path + QStringLiteral("/driver");
        QDir().mkpath(root() + QStringLiteral("/sys/bus/drivers/") + driver);
        QVERIFY(::symlink((root() + QStringLiteral("/sys/bus/drivers/") + driver).toUtf8().constData(), full.toUtf8().constData()) == 0);
    }
    void pci(const QString &slot, const char *cls, const char *vendor, const char *device, const QString &driver = {}, bool boot = false)
    {
        const QString d = QStringLiteral("/sys/bus/pci/devices/") + slot;
        put(d + QStringLiteral("/class"), QByteArray("0x") + cls + "\n");
        put(d + QStringLiteral("/vendor"), QByteArray("0x") + vendor + "\n");
        put(d + QStringLiteral("/device"), QByteArray("0x") + device + "\n");
        if (boot) put(d + QStringLiteral("/boot_vga"), "1\n");
        if (!driver.isEmpty()) link(d, driver);
    }
    static QVariantMap byKey(const QVariantList &parts, const QString &key)
    {
        for (const QVariant &v : parts)
            if (v.toMap().value("key").toString() == key) return v.toMap();
        return {};
    }
    static QString verdict(const QVariantList &parts, const QString &key) { return byKey(parts, key).value("verdict").toString(); }

    pc::Live live() const
    {
        pc::Live l;
        l.stick = true;
        l.online = true;
        l.iwd = true;
        l.networks = 9;
        l.joined = true;
        l.btPresent = l.btPowered = true;
        l.btNearby = 4;
        l.outputs = 2;
        l.inputs = 1;
        l.pwCameras = 1;
        l.gpuAddon = "nvidia";
        l.gpuAddonBytes = 310000000;
        l.disksRead = true;
        l.disks = QJsonDocument::fromJson(R"([
            {"path":"/dev/sda","model":"Zirah Stick","size":32000000000,"removable":true,"isBootDisk":true,"canInstall":false},
            {"path":"/dev/nvme0n1","model":"Made-up SSD 500","size":500107862016,"transport":"nvme","removable":false,"isBootDisk":false,
             "partitions":[{"fs":"ntfs"}],"windows":{"found":true,"version":"Windows 11","bitlocker":true},
             "freeBytes":180000000000,"minBytes":40000000000,"canInstall":true}])").array();
        l.fpUnsupportedIds = QStringList{"27c6:538c"};
        l.batteryPercent = 64;
        l.batteryHealth = 85;
        l.netPrinters = 1;
        l.netScanners = 1;
        l.freeDriverModels = QStringList{"brother hl-l2350dw"};
        l.tried = {{"speakers", "both"}, {"mic", "yes"}, {"camera", "yes"}, {"touchpad", "yes"}, {"keys", "9/9"}, {"sleep", "woke"}};
        return l;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        QCoreApplication::installTranslator(&m_english);
        const QString dmi = "/sys/class/dmi/id/";
        put(dmi + "sys_vendor", "Altura\n");
        put(dmi + "product_name", "Vanta 15\n");
        put(dmi + "product_family", "Vanta\n");
        put(dmi + "chassis_type", "10\n");
        put(dmi + "board_name", "V15-52\n");
        put("/proc/cpuinfo", "processor\t: 0\nmodel name\t: Intel(R) Core(TM) i7-9750H CPU @ 2.60GHz\nflags\t\t: fpu vme sse\n\n");
        put("/proc/meminfo", "MemTotal:       16303452 kB\nMemFree:  100 kB\n");
        put("/usr/share/misc/pci.ids",
            "# made up for the test\n"
            "10de  NVIDIA Corporation\n\t2191  TU116M [GeForce GTX 1660 Ti Mobile]\n"
            "8086  Intel Corporation\n\t2723  Wi-Fi 6 AX200\n\t3e9b  CoffeeLake-H GT2 [UHD Graphics 630]\n\ta348  Cannon Lake PCH cAVS\n");
        pci("0000:00:02.0", "030000", "8086", "3e9b", "i915", true);
        pci("0000:01:00.0", "030200", "10de", "2191");
        pci("0000:00:1f.3", "040380", "8086", "a348", "snd_hda_intel");
        pci("0000:03:00.0", "028000", "8086", "2723", "iwlwifi");
        put("/sys/class/net/wlan0/wireless/x", "");
        put("/sys/class/bluetooth/hci0/x", "");
        put("/sys/class/rfkill/rfkill0/type", "wlan\n");
        put("/sys/class/rfkill/rfkill0/soft", "0\n");
        put("/sys/class/rfkill/rfkill0/hard", "0\n");
        // USB: the fingerprint reader (no driver), a USB printer, the camera
        put("/sys/bus/usb/devices/1-3/idVendor", "27c6\n");
        put("/sys/bus/usb/devices/1-3/idProduct", "538c\n");
        put("/sys/bus/usb/devices/1-3/product", "Goodix USB2.0 MISC\n");
        put("/sys/bus/usb/devices/1-3:1.0/bInterfaceClass", "ff\n");
        put("/sys/bus/usb/devices/1-3:1.0/bInterfaceSubClass", "00\n");
        put("/sys/bus/usb/devices/1-3:1.0/bInterfaceProtocol", "00\n");
        put("/sys/bus/usb/devices/1-4/idVendor", "04f9\n");
        put("/sys/bus/usb/devices/1-4/idProduct", "0076\n");
        put("/sys/bus/usb/devices/1-4/manufacturer", "Brother\n");
        put("/sys/bus/usb/devices/1-4/product", "HL-L2350DW series\n");
        put("/sys/bus/usb/devices/1-4:1.0/bInterfaceClass", "07\n");
        put("/sys/bus/usb/devices/1-4:1.0/bInterfaceSubClass", "01\n");
        put("/sys/bus/usb/devices/1-4:1.0/bInterfaceProtocol", "02\n");
        put("/sys/class/video4linux/video0/name", "Integrated Camera: Integrated C\n");
        put("/sys/class/video4linux/video0/index", "0\n");
        put("/sys/class/video4linux/video1/name", "Integrated Camera: Integrated C\n");
        put("/sys/class/video4linux/video1/index", "1\n");
        // The touchpad, as libinput's udev rules mark it
        put("/sys/class/input/input5/name", "SYNA3602:00 0911:5288 Touchpad\n");
        put("/sys/class/input/input5/event5/dev", "13:69\n");
        put("/run/udev/data/c13:69", "E:ID_INPUT=1\nE:ID_INPUT_TOUCHPAD=1\n");
        put("/sys/class/input/input2/name", "AT Translated Set 2 keyboard\n");
        put("/sys/class/input/input2/event2/dev", "13:66\n");
        put("/run/udev/data/c13:66", "E:ID_INPUT_KEYBOARD=1\n");
        put("/sys/class/backlight/intel_backlight/brightness", "400\n");
        put("/sys/class/power_supply/BAT0/type", "Battery\n");
        put("/sys/class/power_supply/AC/type", "Mains\n");
        put("/sys/power/state", "freeze mem disk\n");
        put("/sys/power/mem_sleep", "s2idle [deep]\n");
        QByteArray sb("\x06\x00\x00\x00\x00", 5);
        put("/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c", sb);
        put("/sys/firmware/efi/efivars/SetupMode-8be4df61-93ca-11d2-aa0d-00e098032b8c", sb);
        put("/sys/class/tpm/tpm0/tpm_version_major", "2\n");
    }

    void cleanupTestCase() { QCoreApplication::removeTranslator(&m_english); }

    void reads()
    {
        const pc::Facts f = pc::read(root());
        QCOMPARE(f.maker, QString("Altura"));
        QCOMPARE(f.model, QString("Vanta 15"));
        QCOMPARE(f.chassis, QString("laptop"));
        QCOMPARE(f.cpu, QString("Intel Core i7-9750H"));
        QVERIFY(!f.virtualMachine);
        QCOMPARE(f.pci.size(), 4);
        QVERIFY(f.storage.isEmpty());
        QCOMPARE(f.wifiInterfaces, QStringList{"wlan0"});
        QVERIFY(f.bluetoothAdapter);
        QVERIFY(f.touchpad);
        QCOMPARE(f.touchpadName, QString("SYNA3602:00 0911:5288 Touchpad"));
        QCOMPARE(f.cameras, QStringList{"Integrated Camera: Integrated C"});
        QVERIFY(f.battery);
        QVERIFY(f.backlight);
        QVERIFY(f.uefi);
        QCOMPARE(f.secureBoot, 0);
        QCOMPARE(f.tpm, QString("2"));
        QCOMPARE(f.usb.size(), 2);
        QCOMPARE(pc::pciName("10de", "2191", root()), QString("NVIDIA Corporation / TU116M [GeForce GTX 1660 Ti Mobile]"));
        QCOMPARE(pc::pciName("10de", "ffff", root()), QString("NVIDIA Corporation"));
        bool driverSeen = false;
        for (const pc::Pci &p : f.pci)
            if (p.vendor == "8086" && p.device == "2723") driverSeen = p.driver == "iwlwifi";
        QVERIFY(driverSeen);
    }

    void decidesTheBoardsLaptop()
    {
        const pc::Facts f = pc::read(root());
        const QVariantList parts = pc::decide(f, live());
        QCOMPARE(parts.size(), 14);
        const QVariantMap c = pc::counts(parts);
        QCOMPARE(c.value("works").toInt(), 10);
        QCOMPARE(c.value("step").toInt(), 3);
        QCOMPARE(c.value("notyet").toInt(), 1);
        QCOMPARE(verdict(parts, "graphics"), QString("step"));
        QCOMPARE(byKey(parts, "graphics").value("step").toMap().value("id").toString(), QString("addon:nvidia"));
        QCOMPARE(byKey(parts, "graphics").value("step").toMap().value("button").toString(), QString("Try it from the stick…"));
        QVERIFY(byKey(parts, "graphics").value("step").toMap().value("text").toString().contains("about 310 MB"));
        QVERIFY(byKey(parts, "graphics").value("value").toString().startsWith("NVIDIA GeForce GTX 1660 Ti Mobile"));
        QCOMPARE(byKey(parts, "disk").value("step").toMap().value("id").toString(), QString("bitlocker"));
        QVERIFY(byKey(parts, "disk").value("value").toString().startsWith("500 GB SSD · Windows 11, 180 GB free"));
        QCOMPARE(byKey(parts, "printers").value("step").toMap().value("id").toString(), QString("addon:printer-drivers"));
        QCOMPARE(verdict(parts, "fingerprint"), QString("notyet"));
        QVERIFY(byKey(parts, "fingerprint").value("text").toString().contains("27c6:538c"));
        QCOMPARE(byKey(parts, "wifi").value("value").toString(), QString("9 networks, joined one"));
        QCOMPARE(byKey(parts, "bluetooth").value("value").toString(), QString("4 devices nearby"));
        QCOMPARE(byKey(parts, "battery").value("value").toString(), QString("64%, 85% of new"));
        QCOMPARE(byKey(parts, "keys").value("value").toString(), QString("9 of 9 answered"));
        QCOMPARE(byKey(parts, "secureboot").value("value").toString(), QString("off; on works too · chip TPM 2.0 found"));
        QCOMPARE(byKey(parts, "graphics").value("group").toString(), QString("sound"));
        const QVariantMap h = pc::headline(parts);
        QCOMPARE(h.value("title").toString(), QString("Yes, Zirah works on this computer, after 3 steps"));
        QCOMPARE(h.value("tone").toString(), QString("ok"));
        QVERIFY(h.value("text").toString().contains("fingerprint reader"));
    }

    void triesNotDoneYet()
    {
        const pc::Facts f = pc::read(root());
        pc::Live l = live();
        l.tried.clear();
        const QVariantList parts = pc::decide(f, l);
        QCOMPARE(pc::counts(parts).value("untried").toInt(), 6);
        QVERIFY(byKey(parts, "camera").value("needsTry").toBool());
        QVERIFY(!byKey(parts, "wifi").value("needsTry").toBool());
        QVERIFY(pc::headline(parts).value("text").toString().contains("6 things left for you to try."));
        l.tried = {{"speakers", "left"}, {"camera", "no"}, {"keys", "7/9"}, {"sleep", "nosleep"}};
        const QVariantList again = pc::decide(f, l);
        QCOMPARE(verdict(again, "speakers"), QString("notyet"));
        QCOMPARE(verdict(again, "camera"), QString("notyet"));
        QCOMPARE(byKey(again, "keys").value("value").toString(), QString("7 of 9 answered"));
        QCOMPARE(verdict(again, "sleep"), QString("notyet"));
    }

    void nvidiaTriedFromTheStick()
    {
        pc::Facts f = pc::read(root());
        f.nvidiaLoaded = true;
        pc::Live l = live();
        QVariantMap g = pc::decidePart("graphics", f, l);
        QCOMPARE(g.value("verdict").toString(), QString("step"));
        QVERIFY(g.value("step").toMap().value("done").toBool());
        QCOMPARE(g.value("step").toMap().value("when").toString(), QString("install"));
        l.stick = false;
        QCOMPARE(pc::decidePart("graphics", f, l).value("verdict").toString(), QString("works"));
        f.nvidiaLoaded = false;
        l.stick = true;
        l.gpuAddonState = "failed";
        l.gpuAddonError = "NVRM: GPU has fallen off the bus";
        g = pc::decidePart("graphics", f, l);
        QCOMPARE(g.value("verdict").toString(), QString("notyet"));
        QVERIFY(g.value("detail").toString().contains("fallen off the bus"));
        // Offline on the stick: the step waits for after installing
        l.gpuAddonState.clear();
        l.online = false;
        QCOMPARE(pc::decidePart("graphics", f, l).value("step").toMap().value("when").toString(), QString("install"));
    }

    void wifiAndRadios()
    {
        pc::Facts f = pc::read(root());
        pc::Live l = live();
        l.joined = false;
        f.radios = {{"wlan", false, true}};
        QVariantMap w = pc::decidePart("wifi", f, l);
        QCOMPARE(w.value("verdict").toString(), QString("step"));
        QCOMPARE(w.value("step").toMap().value("button").toString(), QString());   // a hardware switch: only the person
        f.radios = {{"wlan", true, false}};
        QCOMPARE(pc::decidePart("wifi", f, l).value("step").toMap().value("button").toString(), QString("Turn it on"));
        f.radios.clear();
        f.wifiInterfaces.clear();
        for (pc::Pci &p : f.pci)
            if (pc::isWifiCard(p)) p.driver.clear();
        w = pc::decidePart("wifi", f, l);
        QCOMPARE(w.value("verdict").toString(), QString("notyet"));
        QVERIFY(w.value("text").toString().contains("Intel Wi-Fi 6 AX200"));
        // The long run: fell over once, came back
        f = pc::read(root());
        l = live();
        l.watchedMinutes = 15;
        l.drops = 1;
        l.longestDrop = 4;
        w = pc::decidePart("wifi", f, l);
        QCOMPARE(w.value("verdict").toString(), QString("works"));
        QVERIFY(w.value("value").toString().contains("fell over once in 15 min"));
        QVERIFY(w.value("text").toString().contains("4 seconds"));
        l.longestDrop = 1;
        QVERIFY(pc::decidePart("wifi", f, l).value("text").toString().contains("by itself in 1 second. If it happens often"));
    }

    // Counts of one read as English does: no "1 steps", "1 parts", "1 tries" (English has no translation file)
    void countsOfOne()
    {
        const pc::Facts f = pc::read(root());
        pc::Live l = live();
        l.networks = 1;
        l.btNearby = 1;
        QCOMPARE(pc::decidePart("wifi", f, l).value("value").toString(), QString("1 network, joined one"));
        QCOMPARE(pc::decidePart("bluetooth", f, l).value("value").toString(), QString("1 device nearby"));
        auto part = [](const char *key, const char *verdict) { return QVariantMap{{"key", key}, {"verdict", verdict}}; };
        QVariantMap h = pc::headline({part("wifi", "works"), part("disk", "step"), part("camera", "notyet"), part("sleep", "untried")});
        QCOMPARE(h.value("title").toString(), QString("Yes, Zirah works on this computer, after 1 step"));
        QCOMPARE(h.value("text").toString(), QString("Not working yet: 1 part. Below is what, and what helps meanwhile. 1 thing left for you to try."));
        h = pc::headline({part("disk", "step"), part("printers", "step"), part("camera", "notyet"), part("mic", "notyet"),
                          part("sleep", "untried"), part("keys", "untried")});
        QCOMPARE(h.value("title").toString(), QString("Yes, Zirah works on this computer, after 2 steps"));
        QCOMPARE(h.value("text").toString(), QString("Not working yet: 2 parts. Below is what, and what helps meanwhile. 2 things left for you to try."));
    }

    void disks()
    {
        pc::Facts f = pc::read(root());
        pc::Live l = live();
        l.disks = QJsonDocument::fromJson(R"([{"path":"/dev/sda","size":32000000000,"removable":true,"isBootDisk":true}])").array();
        QCOMPARE(pc::decidePart("disk", f, l).value("verdict").toString(), QString("notyet"));
        QCOMPARE(pc::headline(pc::decide(f, l)).value("tone").toString(), QString("bad"));
        // A VMD Linux drives hides nothing: no disk is no disk. Without its driver, the disks behind it are hidden
        f.storage << pc::Storage{"0000:00:0e.0", "8086:9a0b", "vmd", "vmd", -1};
        QCOMPARE(pc::decidePart("disk", f, l).value("verdict").toString(), QString("notyet"));
        f.storage.first().driver.clear();
        QCOMPARE(pc::decidePart("disk", f, l).value("step").toMap().value("id").toString(), QString("raid-ahci"));
        f = pc::read(root());
        l.disks = QJsonDocument::fromJson(R"([{"path":"/dev/sda","model":"Small","size":32000000000,"transport":"sata","minBytes":40000000000,"canInstall":false,"partitions":[]}])").array();
        const QVariantMap d = pc::decidePart("disk", f, l);
        QCOMPARE(d.value("verdict").toString(), QString("notyet"));
        QVERIFY(d.value("text").toString().contains("40 GB"));
        l.disks = QJsonDocument::fromJson(R"([{"path":"/dev/sda","size":256000000000,"transport":"sata","canInstall":true,"partitions":[{"fs":"ntfs"}],
                                              "windows":{"found":true,"version":"Windows 10","hibernated":true},"freeBytes":90000000000}])").array();
        QCOMPARE(pc::decidePart("disk", f, l).value("step").toMap().value("id").toString(), QString("windows-off"));
        l.disks = QJsonDocument::fromJson(R"([{"path":"/dev/sda","size":256000000000,"transport":"sata","canInstall":true,"partitions":[]}])").array();
        QCOMPARE(pc::decidePart("disk", f, l).value("value").toString(), QString("256 GB disk · empty"));
        l.stick = false;
        QCOMPARE(pc::decidePart("disk", f, l).value("verdict").toString(), QString("works"));
    }

    // Intel RST's RAID mode hides NVMe SSDs from Linux; Intel VMD doesn't (Linux drives it)
    void hiddenDisks()
    {
        const QJsonArray sata = QJsonDocument::fromJson(R"([{"path":"/dev/sdb","size":32000000000,"removable":true,"isBootDisk":true},
            {"path":"/dev/sda","model":"Made-up HDD 256","size":256000000000,"transport":"sata","canInstall":true,"partitions":[]}])").array();
        const QJsonArray stickOnly = QJsonDocument::fromJson(R"([{"path":"/dev/sdb","size":32000000000,"removable":true,"isBootDisk":true}])").array();
        pc::Live l = live();

        // The Acer's: RST remaps one NVMe SSD; Linux's ahci drives the SATA disk beside it and counts the SSD
        {
            FakeSys s;
            QVERIFY(s.dir.isValid());
            s.pci("0000:00:17.0", "010400", "8086", "282a", "ahci", 1);
            s.pci("0000:00:02.0", "030000", "8086", "3e9b", "i915");
            const pc::Facts f = pc::read(s.root());
            QCOMPARE(f.storage.size(), 1);
            QCOMPARE(f.storage.first().kind, QString("rst"));
            QCOMPARE(f.storage.first().id, QString("8086:282a"));
            QCOMPARE(f.storage.first().driver, QString("ahci"));
            QCOMPARE(f.storage.first().hiddenNvme, 1);
            l.disks = sata;
            QVariantMap d = pc::decidePart("disk", f, l);
            QCOMPARE(d.value("verdict").toString(), QString("step"));
            QCOMPARE(d.value("value").toString(), QString("256 GB disk · 1 SSD hidden by Intel RST"));
            const QVariantMap st = d.value("step").toMap();
            QCOMPARE(st.value("id").toString(), QString("raid-ahci"));
            QCOMPARE(st.value("when").toString(), QString("now"));
            const QString text = st.value("text").toString();
            QVERIFY(text.startsWith("One SSD in this computer is hidden from Linux by the firmware’s RAID mode (Intel RST)"));
            QVERIFY(text.contains("Zirah can still install on the disk it sees (256 GB)."));
            QVERIFY(text.contains("storage mode to AHCI"));
            QVERIFY(text.contains("If Windows is on this computer, prepare Windows for the change first, or it won’t start afterwards."));
            QVERIFY(d.value("detail").toString().contains("Intel RST 8086:282a (ahci): 1 NVMe hidden"));
            QCOMPARE(pc::headline(QVariantList{d}).value("tone").toString(), QString("ok"));
            // Only the stick seen: still a step (after it, the SSD shows), not "can't be installed"
            l.disks = stickOnly;
            d = pc::decidePart("disk", f, l);
            QCOMPARE(d.value("verdict").toString(), QString("step"));
            QCOMPARE(d.value("value").toString(), QString("1 SSD hidden by Intel RST"));
            QVERIFY(!d.value("step").toMap().value("text").toString().contains("can still install"));
            // On an installed Zirah: it runs from the disk it sees, and the SSD is still hidden
            l.stick = false;
            d = pc::decidePart("disk", f, l);
            QCOMPARE(d.value("verdict").toString(), QString("step"));
            QCOMPARE(d.value("value").toString(), QString("Zirah runs from it · 1 SSD hidden by Intel RST"));
            l.stick = true;
        }
        // Two remapped: the counted sentence
        {
            FakeSys s;
            s.pci("0000:00:17.0", "010400", "8086", "a102", "ahci", 2);
            l.disks = sata;
            const QVariantMap d = pc::decidePart("disk", pc::read(s.root()), l);
            QCOMPARE(d.value("value").toString(), QString("256 GB disk · 2 SSDs hidden by Intel RST"));
            QVERIFY(d.value("step").toMap().value("text").toString().startsWith("2 SSDs in this computer are hidden from Linux"));
        }
        // RAID mode with nothing remapped: the SATA disks are seen, nothing to switch
        {
            FakeSys s;
            s.pci("0000:00:17.0", "010400", "8086", "a102", "ahci", 0);
            const pc::Facts f = pc::read(s.root());
            QCOMPARE(f.storage.first().hiddenNvme, 0);
            l.disks = sata;
            QVariantMap d = pc::decidePart("disk", f, l);
            QCOMPARE(d.value("verdict").toString(), QString("works"));
            QVERIFY(d.value("detail").toString().endsWith("Intel RST 8086:a102 (ahci): 0 NVMe hidden"));
            l.disks = stickOnly;
            d = pc::decidePart("disk", f, l);
            QCOMPARE(d.value("verdict").toString(), QString("notyet"));
            QCOMPARE(d.value("value").toString(), QString("no disk found"));
        }
        // RAID mode with no driver: every disk behind it is hidden, however many Linux sees elsewhere
        {
            FakeSys s;
            s.pci("0000:00:17.0", "010400", "8086", "2826");
            l.disks = sata;
            const QVariantMap d = pc::decidePart("disk", pc::read(s.root()), l);
            QCOMPARE(d.value("step").toMap().value("id").toString(), QString("raid-ahci"));
            QCOMPARE(d.value("value").toString(), QString("256 GB disk · disks hidden by Intel RST"));
            QVERIFY(d.value("step").toMap().value("text").toString().contains("Linux can’t reach the disks behind it"));
            QVERIFY(d.value("detail").toString().contains("Intel RST 8086:2826 (no driver)"));
        }
        // A Linux whose ahci doesn't count them: only when no disk is found does it point at RST
        {
            FakeSys s;
            s.pci("0000:00:17.0", "010400", "8086", "282a", "ahci");
            const pc::Facts f = pc::read(s.root());
            QCOMPARE(f.storage.first().hiddenNvme, -1);
            l.disks = sata;
            QCOMPARE(pc::decidePart("disk", f, l).value("verdict").toString(), QString("works"));
            l.disks = stickOnly;
            QCOMPARE(pc::decidePart("disk", f, l).value("step").toMap().value("id").toString(), QString("raid-ahci"));
        }
        // Intel VMD with Linux's vmd driver, its SSD behind it seen: no warning
        {
            FakeSys s;
            s.pci("0000:00:0e.0", "010400", "8086", "9a0b", "vmd");
            s.pci("10000:e1:00.0", "010802", "144d", "a80a", "nvme");
            const pc::Facts f = pc::read(s.root());
            QCOMPARE(f.storage.size(), 1);
            QCOMPARE(f.storage.first().kind, QString("vmd"));
            QCOMPARE(f.storage.first().hiddenNvme, -1);
            l.disks = QJsonDocument::fromJson(R"([{"path":"/dev/nvme0n1","model":"Made-up SSD 512","size":512000000000,"transport":"nvme","canInstall":true,"partitions":[]}])").array();
            const QVariantMap d = pc::decidePart("disk", f, l);
            QCOMPARE(d.value("verdict").toString(), QString("works"));
            QVERIFY(d.value("step").toMap().isEmpty());
            QCOMPARE(d.value("detail").toString(), QString("Made-up SSD 512 · nvme · Intel VMD 8086:9a0b (vmd)"));
            l.stick = false;
            QCOMPARE(pc::decidePart("disk", f, l).value("value").toString(), QString("Zirah runs from it"));
            l.stick = true;
        }
        // A VMD by its id (Linux's list), but no driver: the SSDs behind it are hidden
        {
            FakeSys s;
            s.pci("0000:00:0e.0", "010400", "8086", "467f");
            l.disks = stickOnly;
            const QVariantMap d = pc::decidePart("disk", pc::read(s.root()), l);
            QCOMPARE(d.value("value").toString(), QString("disks hidden behind Intel VMD"));
            QVERIFY(d.value("step").toMap().value("text").toString().startsWith("This computer’s disks are behind Intel VMD"));
        }
        // Not Intel's RAID mode: an AHCI controller (nothing remapped) and AMD's RAID are left alone
        {
            FakeSys s;
            s.pci("0000:00:17.0", "010601", "8086", "a352", "ahci", 0);
            s.pci("0000:02:00.0", "010400", "1022", "7916", "ahci", 0);
            const pc::Facts f = pc::read(s.root());
            QVERIFY(f.storage.isEmpty());
            l.disks = sata;
            QCOMPARE(pc::decidePart("disk", f, l).value("verdict").toString(), QString("works"));
        }
    }

    void aDesktop()
    {
        pc::Facts f = pc::read(root());
        f.chassis = "desktop";
        f.battery = false;
        f.touchpad = false;
        pc::Live l = live();
        l.tried.remove("keys");
        QCOMPARE(pc::decidePart("keys", f, l).value("verdict").toString(), QString("works"));
        QCOMPARE(pc::decidePart("battery", f, l).value("verdict").toString(), QString("nothere"));
        QCOMPARE(pc::decidePart("touchpad", f, l).value("verdict").toString(), QString("nothere"));
        l.inputs = 0;
        QCOMPARE(pc::decidePart("mic", f, l).value("verdict").toString(), QString("nothere"));
    }

    void theReport()
    {
        const pc::Facts f = pc::read(root());
        const QVariantList parts = pc::decide(f, live());
        const QString text = pc::reportText(f, parts, "0.9.12", "x86-64", 1798454460, 292, true);
        QVERIFY(text.startsWith("Zirah check · format 1\nAltura Vanta 15 · "));
        QVERIFY(text.contains("Zirah 0.9.12 x86-64, from the stick · Intel Core i7-9750H · 16 GB"));
        QVERIFY(text.contains("Took 4 min 52 s"));
        QVERIFY(text.contains("Fingerprint: not yet · no driver yet · 27c6:538c"));
        QVERIFY(text.contains("Graphics: after a step · NVIDIA GeForce GTX 1660 Ti Mobile needs an add-on"));
        const QString id = zirah::checkid::thisComputer(root().toStdString()).c_str();
        QVERIFY(zirah::checkid::valid(id.toStdString()));
        QCOMPARE(id, QString(zirah::checkid::thisComputer(root().toStdString()).c_str()));
        const QJsonObject r = pc::report(id, f, parts, "0.9.12", "x86-64", true, 1798454460, 292, text);
        QCOMPARE(r.value("format").toInt(), 1);
        QCOMPARE(r.value("id").toString(), id);
        QCOMPARE(r.value("made").toString(), QString("2026-12-28T10:41:00Z"));
        QCOMPARE(r.value("computer").toObject().value("memory").toString(), QString("16 GB"));
        QCOMPARE(r.value("computer").toObject().value("gpu").toArray().size(), 2);
        QCOMPARE(r.value("computer").toObject().value("wifi").toString(), QString("Intel Wi-Fi 6 AX200"));
        QCOMPARE(r.value("parts").toArray().size(), 14);
        QCOMPARE(r.value("parts").toArray().at(5).toObject().value("step").toString(), QString("addon:nvidia"));
        // What Doctor's helper takes: one line of JSON, its own id in it
        const QByteArray json = QJsonDocument(r).toJson(QJsonDocument::Compact);
        QVERIFY(json.contains("\"format\":1"));
        QVERIFY(json.contains(("\"id\":\"" + id + "\"").toUtf8()));
        QVERIFY(json.size() < 128 * 1024);
        QVERIFY(!zirah::checkid::valid("c-12345"));
        QVERIFY(!zirah::checkid::valid("c-0123456789abcdeG"));
        QVERIFY(!zirah::checkid::valid("../../etc/passwd!"));
    }

    void memoryAsSold()
    {
        pc::Facts f;
        const QList<QPair<qint64, QString>> cases{{8010000, "8 GB"}, {11700000, "12 GB"}, {16303452, "16 GB"}, {24300000, "24 GB"},
                                                 {3900000, "4 GB"}, {32600000, "32 GB"}, {5800000, "6 GB"}};
        for (const auto &c : cases) {
            f.memoryBytes = c.first * 1024;
            QCOMPARE(pc::computerOf(f).value("memory").toString(), c.second);
        }
    }
};

int run_pc(int argc, char **argv)
{
    TstPc t;
    return QTest::qExec(&t, argc, argv);
}

#include "tst_pc.moc"
