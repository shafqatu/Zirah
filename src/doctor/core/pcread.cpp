// SPDX-License-Identifier: GPL-3.0-or-later
#include "pcread.h"

#include "../../common/radioswitch.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <utility>

namespace pc {

namespace {

QString line(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    // /sys and /proc files say they're empty: read what comes (atEnd() lies)
    return QString::fromUtf8(f.readAll()).section(QLatin1Char('\n'), 0, 0).trimmed();
}

QByteArray all(const QString &path, qint64 most = 1 << 20)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.read(most);
}

QStringList entries(const QString &dir, const QString &pattern = {})
{
    QDir d(dir);
    return d.entryList(pattern.isEmpty() ? QStringList() : QStringList{pattern}, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System, QDir::Name);
}

QString driverOf(const QString &device)
{
    const QFileInfo fi(device + QStringLiteral("/driver"));
    return fi.isSymLink() ? QFileInfo(fi.symLinkTarget()).fileName() : QString();
}

QString hex(const QString &s)          // "0x10de" → "10de"
{
    QString h = s.trimmed().toLower();
    if (h.startsWith(QLatin1String("0x"))) h = h.mid(2);
    return h;
}

QString chassisOf(int type)
{
    switch (type) {
    case 8: case 9: case 10: case 11: case 14: case 31: case 32: return QStringLiteral("laptop");
    case 30: return QStringLiteral("tablet");
    case 3: case 4: case 5: case 6: case 7: case 13: case 15: case 16: case 24: case 35: case 36: return QStringLiteral("desktop");
    case 17: case 23: case 25: case 28: case 29: return QStringLiteral("server");
    default: return QStringLiteral("other");
    }
}

// The efivars byte after the four of attributes
int efiByte(const QString &root, const QString &name)
{
    const QByteArray b = all(root + QStringLiteral("/sys/firmware/efi/efivars/") + name, 64);
    return b.size() >= 5 ? int(uchar(b.at(4))) : -1;
}

}   // namespace

bool Usb::hasInterface(const QString &prefix) const
{
    for (const QString &i : interfaces)
        if (i.startsWith(prefix)) return true;
    return false;
}

bool isGraphics(const Pci &p) { return p.cls.startsWith(QLatin1String("03")); }
bool isWifiCard(const Pci &p) { return p.cls.startsWith(QLatin1String("0280")); }
bool isAudio(const Pci &p) { return p.cls.startsWith(QLatin1String("0403")) || p.cls.startsWith(QLatin1String("0401")); }
bool isVmd(const Pci &p)
{
    // The ids Debian's vmd.ko (6.12) drives; a VMD calls itself a RAID controller (0104) too
    static const QSet<QString> vmd{QStringLiteral("201d"), QStringLiteral("28c0"), QStringLiteral("467f"), QStringLiteral("4c3d"),
                                   QStringLiteral("7d0b"), QStringLiteral("9a0b"), QStringLiteral("a77f"), QStringLiteral("ad0b"),
                                   QStringLiteral("b06f"), QStringLiteral("b60b")};
    return p.vendor == QLatin1String("8086") && (p.driver == QLatin1String("vmd") || vmd.contains(p.device));
}
bool isRaid(const Pci &p)
{
    // Intel's SATA controller in RAID mode (RST), or its Volume Management Device
    return isVmd(p) || (p.vendor == QLatin1String("8086") && p.cls.startsWith(QLatin1String("0104")));
}
bool isCameraController(const Pci &p)
{
    // Intel's Image Processing Unit (IPU6/IPU7): the camera is behind it, and Debian's kernel has no full driver for it yet
    return p.vendor == QLatin1String("8086") && p.cls.startsWith(QLatin1String("0480"));
}

QString pciName(const QString &vendor, const QString &device, const QString &root)
{
    // pci.ids: "10de  NVIDIA Corporation", then "\t1f91  TU117M [GeForce GTX 1650 Mobile / Max-Q]"
    for (const QString &path : {root + QStringLiteral("/usr/share/misc/pci.ids"), root + QStringLiteral("/usr/share/hwdata/pci.ids")}) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QByteArray v = vendor.toLatin1(), d = device.toLatin1();
        QString vendorName;
        bool inVendor = false;
        while (!f.atEnd()) {
            const QByteArray l = f.readLine();
            if (l.isEmpty() || l.startsWith('#')) continue;
            if (l.at(0) != '\t') {
                if (inVendor) break;
                if (l.startsWith(v) && l.size() > v.size() && l.at(v.size()) == ' ') {
                    inVendor = true;
                    vendorName = QString::fromUtf8(l.mid(v.size())).trimmed();
                }
                continue;
            }
            if (inVendor && l.size() > 1 && l.at(1) != '\t' && l.mid(1).startsWith(d) && l.size() > d.size() + 1 && l.at(d.size() + 1) == ' ')
                return vendorName + QStringLiteral(" / ") + QString::fromUtf8(l.mid(d.size() + 1)).trimmed();
        }
        if (!vendorName.isEmpty()) return vendorName;
    }
    return {};
}

Facts read(const QString &root)
{
    Facts f;
    const QString dmi = root + QStringLiteral("/sys/class/dmi/id/");
    f.maker = line(dmi + QStringLiteral("sys_vendor"));
    f.model = line(dmi + QStringLiteral("product_name"));
    f.family = line(dmi + QStringLiteral("product_family"));
    // Boards say "To Be Filled By O.E.M." or "System Product Name": better nothing
    static const QRegularExpression filler(QStringLiteral("^(to be filled.*|system product name|system manufacturer|default string|not applicable|none|o\\.e\\.m\\.?|x+)$"),
                                           QRegularExpression::CaseInsensitiveOption);
    if (filler.match(f.maker).hasMatch()) f.maker.clear();
    if (filler.match(f.model).hasMatch()) f.model = line(dmi + QStringLiteral("board_name"));
    if (filler.match(f.model).hasMatch()) f.model.clear();
    if (f.maker.isEmpty()) f.maker = line(dmi + QStringLiteral("board_vendor"));
    if (f.model.isEmpty()) {   // ARM boards: the device tree's name
        const QByteArray dt = all(root + QStringLiteral("/proc/device-tree/model"), 256);
        f.model = QString::fromUtf8(dt).remove(QChar(0)).trimmed();
    }
    bool okType = false;
    const int type = line(dmi + QStringLiteral("chassis_type")).toInt(&okType);
    f.chassis = okType ? chassisOf(type) : QStringLiteral("other");

    const QByteArray cpuinfo = all(root + QStringLiteral("/proc/cpuinfo"));
    for (const QByteArray &l : cpuinfo.split('\n')) {
        if (l.startsWith("model name") && f.cpu.isEmpty()) f.cpu = QString::fromUtf8(l.mid(l.indexOf(':') + 1)).simplified();
        if (l.startsWith("flags") && l.contains(" hypervisor")) f.virtualMachine = true;
    }
    f.cpu.remove(QStringLiteral("(R)")).remove(QStringLiteral("(TM)")).remove(QStringLiteral(" CPU"));
    f.cpu = f.cpu.section(QStringLiteral(" @ "), 0, 0).simplified();
    static const QRegularExpression vmMaker(QStringLiteral("^(qemu|innotek gmbh|vmware.*|xen|parallels.*|bochs|apple inc\\. virtual.*)$"), QRegularExpression::CaseInsensitiveOption);
    if (vmMaker.match(f.maker).hasMatch() || f.model.contains(QLatin1String("Virtual Machine")) || f.model.startsWith(QLatin1String("QEMU"))
        || f.model.startsWith(QLatin1String("KVM")) || f.model.contains(QLatin1String("VirtualBox"))
        || QFileInfo::exists(root + QStringLiteral("/sys/hypervisor/type")))
        f.virtualMachine = true;
    for (const QByteArray &l : all(root + QStringLiteral("/proc/meminfo"), 4096).split('\n'))
        if (l.startsWith("MemTotal:")) f.memoryBytes = QString::fromLatin1(l.mid(9)).simplified().section(QLatin1Char(' '), 0, 0).toLongLong() * 1024;

    // ---- PCI ----
    const QString pciDir = root + QStringLiteral("/sys/bus/pci/devices/");
    for (const QString &slot : entries(pciDir)) {
        const QString d = pciDir + slot;
        Pci p;
        p.slot = slot;
        p.cls = hex(line(d + QStringLiteral("/class")));
        p.vendor = hex(line(d + QStringLiteral("/vendor")));
        p.device = hex(line(d + QStringLiteral("/device")));
        p.driver = driverOf(d);
        p.bootVga = line(d + QStringLiteral("/boot_vga")) == QLatin1String("1");
        if (p.vendor.isEmpty()) continue;
        if (isGraphics(p) || isWifiCard(p) || isAudio(p) || isRaid(p) || isCameraController(p)) p.name = pciName(p.vendor, p.device, root);
        // Disks it may hide. Linux's ahci counts the NVMe SSDs RST hides behind
        // the SATA controller (the kernel's "Found 1 remapped NVMe devices",
        // which only root may read in its log)
        int remapped = -1;
        if (p.driver == QLatin1String("ahci")) {
            bool ok = false;
            const int n = line(d + QStringLiteral("/remapped_nvme")).toInt(&ok);
            if (ok) remapped = n;
        }
        if (isRaid(p) || remapped > 0)
            f.storage << Storage{slot, p.id(), isVmd(p) ? QStringLiteral("vmd") : QStringLiteral("rst"), p.driver, isVmd(p) ? -1 : remapped};
        f.pci << p;
    }

    // ---- USB: devices (1-2), with their interfaces (1-2:1.0) ----
    const QString usbDir = root + QStringLiteral("/sys/bus/usb/devices/");
    const QStringList usbAll = entries(usbDir);
    for (const QString &dev : usbAll) {
        if (dev.contains(QLatin1Char(':')) || dev.startsWith(QLatin1String("usb"))) continue;
        const QString d = usbDir + dev;
        Usb u;
        u.vendor = hex(line(d + QStringLiteral("/idVendor")));
        u.product = hex(line(d + QStringLiteral("/idProduct")));
        if (u.vendor.isEmpty()) continue;
        u.maker = line(d + QStringLiteral("/manufacturer"));
        u.name = line(d + QStringLiteral("/product"));
        for (const QString &iface : usbAll) {
            if (!iface.startsWith(dev + QLatin1Char(':'))) continue;
            const QString i = usbDir + iface;
            u.interfaces << hex(line(i + QStringLiteral("/bInterfaceClass"))) + QLatin1Char('/') + hex(line(i + QStringLiteral("/bInterfaceSubClass")))
                                + QLatin1Char('/') + hex(line(i + QStringLiteral("/bInterfaceProtocol")));
            u.drivers << driverOf(i);
        }
        f.usb << u;
    }

    // ---- graphics: the cards the kernel draws with ----
    const QString drm = root + QStringLiteral("/sys/class/drm/");
    static const QRegularExpression cardRe(QStringLiteral("^card\\d+$"));
    for (const QString &c : entries(drm)) {
        if (!cardRe.match(c).hasMatch()) continue;
        const QString dev = drm + c + QStringLiteral("/device");
        Facts::Card card;
        card.name = c;
        card.driver = driverOf(dev);
        card.vendor = hex(line(dev + QStringLiteral("/vendor")));
        card.device = hex(line(dev + QStringLiteral("/device")));
        card.bootVga = line(dev + QStringLiteral("/boot_vga")) == QLatin1String("1");
        f.cards << card;
    }
    f.nvidiaLoaded = QFileInfo::exists(root + QStringLiteral("/sys/module/nvidia"));

    // ---- Wi-Fi, Bluetooth, the radio switches ----
    const QString net = root + QStringLiteral("/sys/class/net/");
    for (const QString &n : entries(net))
        if (QFileInfo::exists(net + n + QStringLiteral("/wireless")) || QFileInfo::exists(net + n + QStringLiteral("/phy80211"))) {
            f.wifiInterfaces << n;
            if (f.wifiDriver.isEmpty()) f.wifiDriver = driverOf(net + n + QStringLiteral("/device"));
        }
    f.bluetoothAdapter = !entries(root + QStringLiteral("/sys/class/bluetooth"), QStringLiteral("hci*")).isEmpty();
    // The radio switches as Control Panel reads them (common/radioswitch.h): the card's own
    // switch counts, a laptop's own only without one (some Acers' say "blocked" all the time)
    for (const auto &[kind, type] : {std::pair{radioswitch::Kind::Wifi, QStringLiteral("wlan")}, std::pair{radioswitch::Kind::Bluetooth, QStringLiteral("bluetooth")}}) {
        const radioswitch::State st = radioswitch::read(kind, root.toStdString());
        if (st.soft || st.hard) f.radios << Facts::Radio{type, st.soft, st.hard};
    }

    // ---- sound cards: " 0 [PCH            ]: HDA-Intel - HDA Intel PCH" ----
    for (const QByteArray &l : all(root + QStringLiteral("/proc/asound/cards"), 16384).split('\n')) {
        const int dash = l.indexOf(" - ");
        if (dash > 0 && l.contains("]:")) f.soundCards << QString::fromUtf8(l.mid(dash + 3)).trimmed();
    }

    // ---- touchpad: libinput's own mark, ID_INPUT_TOUCHPAD, in udev's notes ----
    const QString inputs = root + QStringLiteral("/sys/class/input/");
    for (const QString &in : entries(inputs, QStringLiteral("input*"))) {
        for (const QString &ev : entries(inputs + in, QStringLiteral("event*"))) {
            const QString dev = line(inputs + in + QLatin1Char('/') + ev + QStringLiteral("/dev"));   // 13:67
            if (dev.isEmpty()) continue;
            const QByteArray data = all(root + QStringLiteral("/run/udev/data/c") + dev, 65536);
            if (data.contains("E:ID_INPUT_TOUCHPAD=1")) {
                f.touchpad = true;
                if (f.touchpadName.isEmpty()) f.touchpadName = line(inputs + in + QStringLiteral("/name"));
            }
        }
    }
    for (const QString &led : entries(root + QStringLiteral("/sys/class/leds")))
        if (led.contains(QLatin1String("kbd_backlight"))) f.keyboardLight = true;
    f.backlight = !entries(root + QStringLiteral("/sys/class/backlight")).isEmpty();

    // ---- cameras: each one's first node (the others are its metadata) ----
    const QString v4l = root + QStringLiteral("/sys/class/video4linux/");
    for (const QString &v : entries(v4l, QStringLiteral("video*"))) {
        const QString idx = line(v4l + v + QStringLiteral("/index"));
        if (!idx.isEmpty() && idx != QLatin1String("0")) continue;
        const QString name = line(v4l + v + QStringLiteral("/name"));
        if (!name.isEmpty() && !f.cameras.contains(name)) f.cameras << name;
    }

    // ---- power ----
    const QString ps = root + QStringLiteral("/sys/class/power_supply/");
    for (const QString &s : entries(ps))
        if (line(ps + s + QStringLiteral("/type")) == QLatin1String("Battery") && line(ps + s + QStringLiteral("/scope")) != QLatin1String("Device"))
            f.battery = true;
    f.sleepStates = line(root + QStringLiteral("/sys/power/state"));
    f.memSleep = line(root + QStringLiteral("/sys/power/mem_sleep"));

    // ---- start-up ----
    f.uefi = QFileInfo::exists(root + QStringLiteral("/sys/firmware/efi"));
    const int sb = efiByte(root, QStringLiteral("SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c"));
    f.secureBoot = sb < 0 ? (f.uefi ? 0 : -1) : (sb == 1 ? 1 : 0);
    if (sb < 0 && f.uefi && efiByte(root, QStringLiteral("SetupMode-8be4df61-93ca-11d2-aa0d-00e098032b8c")) < 0) f.secureBoot = -1;
    f.setupMode = efiByte(root, QStringLiteral("SetupMode-8be4df61-93ca-11d2-aa0d-00e098032b8c")) == 1;
    f.tpm = line(root + QStringLiteral("/sys/class/tpm/tpm0/tpm_version_major"));
    return f;
}

}   // namespace pc
