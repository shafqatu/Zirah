#include "vmconfig.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUuid>

#include <fcntl.h>
#include <unistd.h>

namespace vm
{
namespace
{
QString jsonArg(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }

QByteArray readAt(QFile &f, qint64 offset, qint64 size)
{
    if (!f.seek(offset)) return {};
    return f.read(size);
}
quint32 le32(const QByteArray &b, int at)
{
    if (at + 4 > b.size()) return 0;
    const auto *p = reinterpret_cast<const unsigned char *>(b.constData() + at);
    return quint32(p[0]) | quint32(p[1]) << 8 | quint32(p[2]) << 16 | quint32(p[3]) << 24;
}
// An ISO 9660 directory: name → (sector, size, is a folder)
struct Rec { quint32 lba = 0, size = 0; bool dir = false; };
QHash<QString, Rec> isoDir(QFile &f, const Rec &d)
{
    QHash<QString, Rec> out;
    const QByteArray data = readAt(f, qint64(d.lba) * 2048, qMin<qint64>(d.size, 64 * 2048));
    int i = 0;
    while (i < data.size()) {
        const int len = quint8(data[i]);
        if (len == 0) {   // records don't cross sectors: on to the next one
            i = (i / 2048 + 1) * 2048;
            continue;
        }
        if (i + 33 > data.size() || len < 34) break;
        const int nl = quint8(data[i + 32]);
        QString name = QString::fromLatin1(data.mid(i + 33, nl)).toUpper();
        name = name.section(u';', 0, 0);
        if (name.endsWith(u'.')) name.chop(1);
        out.insert(name, Rec{le32(data, i + 2), le32(data, i + 10), (quint8(data[i + 25]) & 2) != 0});
        i += len;
    }
    return out;
}
// GPT partition types that tell a disk image's chip (the Discoverable
// Partitions Specification: root and /usr for arm64 and x86-64)
QString gptArch(QFile &f)
{
    const QByteArray hdr = readAt(f, 512, 92);
    if (!hdr.startsWith("EFI PART")) return {};
    const quint64 entries = le32(hdr, 72);   // low half is enough for images
    const quint32 count = le32(hdr, 80), size = le32(hdr, 84);
    if (size < 128 || count == 0 || count > 256) return {};
    const QByteArray table = readAt(f, qint64(entries) * 512, qint64(count) * size);
    for (quint32 n = 0; n < count && (n + 1) * size <= quint32(table.size()); ++n) {
        // GPT keeps the first three fields little-endian
        QByteArray g = table.mid(n * size, 16);
        if (g.size() < 16) break;
        std::swap(g[0], g[3]);
        std::swap(g[1], g[2]);
        std::swap(g[4], g[5]);
        std::swap(g[6], g[7]);
        const QString t = QUuid::fromRfc4122(g).toString(QUuid::WithoutBraces).toLower();
        if (t == QLatin1String("b921b045-1df0-41c3-af44-4c6f280d3fae") || t == QLatin1String("b0e01050-ee5f-4390-949a-9101b17104e9")) return QStringLiteral("aarch64");
        if (t == QLatin1String("4f68bce3-e8cd-4db1-96e7-fbcaf984b709") || t == QLatin1String("8484680c-9521-48c6-9c11-b0720656f69e")) return QStringLiteral("x86_64");
    }
    return {};
}
}   // namespace

QString homeDir() { return QDir::homePath() + QStringLiteral("/Virtual machines"); }
QString dirOf(const QString &name) { return homeDir() + u'/' + name; }

QString runDir(const QString &name)
{
    QString rt = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (rt.isEmpty()) rt = QStringLiteral("/run/user/%1").arg(getuid());
    return rt + QStringLiteral("/zirah-vm/") + name;
}

QString passtSocket(const QString &name)
{
    // A Unix socket's path has room for 107 bytes
    const QString p = dirOf(name) + QStringLiteral("/.passt.sock");
    if (p.toLocal8Bit().size() < 100) return p;
    return QStringLiteral("/tmp/zirah-vm-%1-%2.sock").arg(getuid()).arg(name);
}

bool validName(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9][a-z0-9-]{0,39}$"));
    return re.match(name).hasMatch();
}

QJsonObject load(const QString &name)
{
    if (!validName(name)) return {};
    QFile f(dirOf(name) + QStringLiteral("/vm.json"));
    if (!f.open(QIODevice::ReadOnly) || f.size() > (1 << 20)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

bool save(const QString &name, const QJsonObject &cfg)
{
    if (!validName(name)) return false;
    QSaveFile f(dirOf(name) + QStringLiteral("/vm.json"));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(cfg).toJson(QJsonDocument::Indented));
    return f.commit();
}

QStringList names()
{
    QStringList out;
    for (const QString &d : QDir(homeDir()).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
        if (validName(d) && QFileInfo::exists(dirOf(d) + QStringLiteral("/vm.json"))) out << d;
    return out;
}

QString hostArch()
{
    const QString a = QSysInfo::currentCpuArchitecture();
    if (a == QLatin1String("arm64")) return QStringLiteral("aarch64");
    return a;   // x86_64
}
QString qemuBinary(const QString &arch) { return QStringLiteral("/usr/bin/qemu-system-") + (arch.isEmpty() ? hostArch() : arch); }
bool qemuPresent(const QString &arch) { return QFileInfo(qemuBinary(arch)).isExecutable(); }
QString qemuImg() { return QStringLiteral("/usr/bin/qemu-img"); }

bool kvmUsable()
{
    const int fd = ::open("/dev/kvm", O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    ::close(fd);
    return true;
}

QString qemuVersion()
{
    static QString cached;
    if (!cached.isEmpty() || !qemuPresent()) return cached;
    QProcess p;
    p.start(qemuBinary(hostArch()), {QStringLiteral("--version")});
    if (!p.waitForFinished(5000)) return {};
    static const QRegularExpression re(QStringLiteral("version ([0-9]+\\.[0-9]+(\\.[0-9]+)?)"));
    cached = re.match(QString::fromUtf8(p.readAllStandardOutput())).captured(1);
    return cached;
}

QString archWords(const QString &arch)
{
    if (arch == QLatin1String("aarch64")) return QStringLiteral("arm64");
    if (arch == QLatin1String("x86_64")) return QStringLiteral("x86-64");
    return arch;
}

std::optional<Firmware> firmware(const QString &arch, bool secureBoot)
{
    // Lowest number first (40-…-secure-enrolled, 50-…-secure, 60-…)
    const QString dir = QStringLiteral("/usr/share/qemu/firmware");
    std::optional<Firmware> plain, secure;
    for (const QFileInfo &fi : QDir(dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        QFile f(fi.filePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        if (!o.value(QLatin1String("interface-types")).toArray().contains(QStringLiteral("uefi"))) continue;
        const QJsonObject map = o.value(QLatin1String("mapping")).toObject();
        if (map.value(QLatin1String("device")).toString() != QLatin1String("flash")) continue;
        bool forArch = false;
        for (const QJsonValue &t : o.value(QLatin1String("targets")).toArray()) {
            if (t.toObject().value(QLatin1String("architecture")).toString() != arch) continue;
            for (const QJsonValue &m : t.toObject().value(QLatin1String("machines")).toArray()) {
                const QString mm = m.toString();
                if (arch == QLatin1String("aarch64") ? mm.startsWith(QLatin1String("virt")) : mm.contains(QLatin1String("q35"))) forArch = true;
            }
        }
        if (!forArch) continue;
        QStringList features;
        for (const QJsonValue &v : o.value(QLatin1String("features")).toArray()) features << v.toString();
        Firmware fw;
        fw.descriptor = fi.filePath();
        fw.code = map.value(QLatin1String("executable")).toObject().value(QLatin1String("filename")).toString();
        fw.codeFormat = map.value(QLatin1String("executable")).toObject().value(QLatin1String("format")).toString(QStringLiteral("raw"));
        fw.vars = map.value(QLatin1String("nvram-template")).toObject().value(QLatin1String("filename")).toString();
        fw.varsFormat = map.value(QLatin1String("nvram-template")).toObject().value(QLatin1String("format")).toString(QStringLiteral("raw"));
        fw.secureBoot = features.contains(QStringLiteral("secure-boot"));
        fw.enrolled = features.contains(QStringLiteral("enrolled-keys"));
        fw.smm = features.contains(QStringLiteral("requires-smm"));
        if (fw.code.isEmpty() || fw.vars.isEmpty() || !QFileInfo::exists(fw.code) || !QFileInfo::exists(fw.vars)) continue;
        if (fw.secureBoot && fw.enrolled && !secure) secure = fw;
        if (!fw.secureBoot && !plain) plain = fw;
    }
    return secureBoot ? secure : (plain ? plain : secure);
}

QJsonObject probeDisc(const QString &path)
{
    QJsonObject out;
    const QFileInfo fi(path);
    out[QStringLiteral("path")] = fi.absoluteFilePath();
    out[QStringLiteral("name")] = fi.fileName();
    out[QStringLiteral("size")] = double(fi.size());
    out[QStringLiteral("folder")] = fi.absolutePath() == QDir::homePath() ? QStringLiteral("Home") : fi.dir().dirName();
    QFile f(path);
    if (!fi.isFile() || !f.open(QIODevice::ReadOnly)) {
        out[QStringLiteral("found")] = false;
        return out;
    }
    QString label, arch, kind = QStringLiteral("other"), os;
    bool image = false;
    const QByteArray pvd = readAt(f, 16 * 2048, 2048);
    if (pvd.size() == 2048 && quint8(pvd[0]) == 1 && pvd.mid(1, 5) == "CD001") {
        label = QString::fromLatin1(pvd.mid(40, 32)).trimmed();
        // The UEFI start file names the chip
        const Rec root{le32(pvd, 156 + 2), le32(pvd, 156 + 10), true};
        const QHash<QString, Rec> top = isoDir(f, root);
        if (top.contains(QStringLiteral("EFI"))) {
            const QHash<QString, Rec> efi = isoDir(f, top.value(QStringLiteral("EFI")));
            if (efi.contains(QStringLiteral("BOOT"))) {
                const QHash<QString, Rec> boot = isoDir(f, efi.value(QStringLiteral("BOOT")));
                if (boot.contains(QStringLiteral("BOOTAA64.EFI"))) arch = QStringLiteral("aarch64");
                else if (boot.contains(QStringLiteral("BOOTX64.EFI"))) arch = QStringLiteral("x86_64");
            }
        }
    } else {
        arch = gptArch(f);
        image = true;
    }
    // Words in the volume's name and the file's name
    const QString words = (label + u' ' + fi.fileName()).toLower();
    if (arch.isEmpty()) {
        if (words.contains(QLatin1String("arm64")) || words.contains(QLatin1String("aarch64")) || words.contains(QLatin1String("a64fre")))
            arch = QStringLiteral("aarch64");
        else if (words.contains(QLatin1String("amd64")) || words.contains(QLatin1String("x86_64")) || words.contains(QLatin1String("x64fre"))
                 || words.contains(QLatin1String("x86-64")) || words.contains(QLatin1String("_x64")))
            arch = QStringLiteral("x86_64");
    }
    if (words.contains(QLatin1String("cccoma")) || words.contains(QLatin1String("win11")) || words.contains(QLatin1String("windows"))) {
        kind = QStringLiteral("windows");
        os = arch == QLatin1String("aarch64") ? QStringLiteral("Windows 11 for Arm") : QStringLiteral("Windows 11");
    } else if (words.contains(QLatin1String("zirah"))) {
        kind = QStringLiteral("zirah");
        os = QStringLiteral("Zirah");
        static const QRegularExpression v(QStringLiteral("zirah[_-]([0-9]+(\\.[0-9]+)+)"));
        if (const auto m = v.match(fi.fileName().toLower()); m.hasMatch()) os += u' ' + m.captured(1);
    } else {
        kind = QStringLiteral("linux");
        static const QList<QPair<QString, QString>> known = {
            {QStringLiteral("ubuntu"), QStringLiteral("Ubuntu")}, {QStringLiteral("debian"), QStringLiteral("Debian")},
            {QStringLiteral("fedora"), QStringLiteral("Fedora")}, {QStringLiteral("opensuse"), QStringLiteral("openSUSE")},
            {QStringLiteral("alpine"), QStringLiteral("Alpine Linux")}, {QStringLiteral("arch"), QStringLiteral("Arch Linux")},
            {QStringLiteral("rocky"), QStringLiteral("Rocky Linux")}, {QStringLiteral("alma"), QStringLiteral("AlmaLinux")},
            {QStringLiteral("mint"), QStringLiteral("Linux Mint")}, {QStringLiteral("freebsd"), QStringLiteral("FreeBSD")}};
        for (const auto &k : known)
            if (words.contains(k.first)) { os = k.second; break; }
        if (os == QLatin1String("FreeBSD")) kind = QStringLiteral("other");
        static const QRegularExpression ver(QStringLiteral("([0-9]{1,2}(\\.[0-9]{1,2})+)"));
        if (!os.isEmpty()) {
            if (const auto m = ver.match(label.isEmpty() ? fi.fileName() : label); m.hasMatch()) os += u' ' + m.captured(1);
            if (words.contains(QLatin1String(" lts")) || words.contains(QLatin1String("lts "))) os += QStringLiteral(" LTS");
            if (words.contains(QLatin1String("desktop"))) os += QStringLiteral(" desktop");
        }
        if (os.isEmpty()) {
            os = label.isEmpty() ? fi.completeBaseName() : label;
            if (label.isEmpty() || !QRegularExpression(QStringLiteral("[a-zA-Z]")).match(label).hasMatch()) kind = QStringLiteral("other");
        }
    }
    out[QStringLiteral("found")] = true;
    out[QStringLiteral("label")] = label;
    out[QStringLiteral("arch")] = arch;
    out[QStringLiteral("kind")] = kind;
    out[QStringLiteral("os")] = os;
    out[QStringLiteral("image")] = image;
    out[QStringLiteral("fits")] = arch.isEmpty() || arch == hostArch();
    return out;
}

QStringList qemuArgs(const QString &name, const QJsonObject &cfg, const Firmware &fw, bool kvm, int isoFd, QString *error)
{
    const QString arch = cfg.value(QLatin1String("arch")).toString(hostArch());
    const QString kind = cfg.value(QLatin1String("kind")).toString();
    const bool windows = kind == QLatin1String("windows");
    const bool arm = arch == QLatin1String("aarch64");
    const QString dir = dirOf(name), rt = runDir(name);
    const int cores = qBound(1, cfg.value(QLatin1String("cores")).toInt(2), 64);
    const int mem = qBound(256, cfg.value(QLatin1String("memoryMB")).toInt(2048), 1 << 20);
    if (arch != hostArch()) {
        if (error) *error = QStringLiteral("%1 is made for %2 chips; virtual machines for other chips come later.").arg(name, archWords(arch));
        return {};
    }
    QStringList a;
    a << QStringLiteral("-name") << QStringLiteral("guest=%1,process=zirah-vm-%1,debug-threads=on").arg(name)
      << QStringLiteral("-nodefaults") << QStringLiteral("-no-user-config")
      << QStringLiteral("-msg") << QStringLiteral("timestamp=on")
      // QEMU's own walls: no new programs, no privileges, no old system calls
      << QStringLiteral("-sandbox") << QStringLiteral("on,obsolete=deny,elevateprivileges=deny,spawn=deny,resourcecontrol=deny");

    // The machine. Its memory is shared (memfd) so the shared folders'
    // helper (virtiofsd, vhost-user) can reach it.
    QString machine = arm ? QStringLiteral("virt") : QStringLiteral("q35");
    machine += kvm ? QStringLiteral(",accel=kvm") : QStringLiteral(",accel=tcg");
    if (arm) machine += kvm ? QStringLiteral(",gic-version=host") : QStringLiteral(",gic-version=3");
    if (!arm && fw.smm) machine += QStringLiteral(",smm=on");
    machine += QStringLiteral(",pflash0=fw-code,pflash1=fw-vars,memory-backend=mem0");
    a << QStringLiteral("-machine") << machine;
    QString cpu = kvm ? QStringLiteral("host") : (arm ? QStringLiteral("max,pauth-impdef=on") : QStringLiteral("max"));
    if (windows && kvm && !arm) cpu += QStringLiteral(",hv_relaxed,hv_vapic,hv_spinlocks=0x1fff,hv_time,hv_vpindex,hv_synic,hv_stimer");
    a << QStringLiteral("-cpu") << cpu << QStringLiteral("-smp") << QString::number(cores) << QStringLiteral("-m") << QStringLiteral("%1M").arg(mem);
    a << QStringLiteral("-object") << QStringLiteral("memory-backend-memfd,id=mem0,size=%1M,share=on").arg(mem);
    if (!arm && fw.smm) a << QStringLiteral("-global") << QStringLiteral("driver=cfi.pflash01,property=secure,value=on");
    if (windows) a << QStringLiteral("-rtc") << QStringLiteral("base=localtime");

    // Firmware: its code read-only (shared by every VM: not locked), its
    // settings in the VM's folder
    a << QStringLiteral("-blockdev") << jsonArg({{"driver", "file"}, {"filename", fw.code}, {"node-name", "fw-code-file"}, {"read-only", true}, {"locking", "off"}});
    a << QStringLiteral("-blockdev") << jsonArg({{"driver", fw.codeFormat}, {"file", "fw-code-file"}, {"node-name", "fw-code"}, {"read-only", true}});
    a << QStringLiteral("-blockdev") << jsonArg({{"driver", "file"}, {"filename", dir + QStringLiteral("/vars.qcow2")}, {"node-name", "fw-vars-file"}});
    a << QStringLiteral("-blockdev") << jsonArg({{"driver", "qcow2"}, {"file", "fw-vars-file"}, {"node-name", "fw-vars"}});

    // Its disk. Windows has no virtio drivers until the drivers disc, so its
    // disk is NVMe (in Windows itself); other systems get virtio.
    a << QStringLiteral("-blockdev") << jsonArg({{"driver", "file"}, {"filename", dir + QStringLiteral("/disk.qcow2")}, {"node-name", "disk-file"}, {"discard", "unmap"}});
    a << QStringLiteral("-blockdev") << jsonArg({{"driver", "qcow2"}, {"file", "disk-file"}, {"node-name", "disk"}, {"discard", "unmap"}});
    a << QStringLiteral("-device") << (windows ? QStringLiteral("nvme,drive=disk,serial=zirah-%1,bootindex=1").arg(name)
                                               : QStringLiteral("virtio-blk-pci,drive=disk,bootindex=1"));

    // USB: keyboard and pointer (work in every system and firmware without
    // drivers), the disc as a USB CD drive, and devices given later
    a << QStringLiteral("-device") << QStringLiteral("qemu-xhci,id=xhci,p2=8,p3=8");
    a << QStringLiteral("-device") << QStringLiteral("usb-tablet,bus=xhci.0") << QStringLiteral("-device") << QStringLiteral("usb-kbd,bus=xhci.0");
    if (isoFd >= 0) {
        a << QStringLiteral("-add-fd") << QStringLiteral("fd=%1,set=1,opaque=disc").arg(isoFd);
        a << QStringLiteral("-blockdev") << jsonArg({{"driver", "file"}, {"filename", "/dev/fdset/1"}, {"node-name", "disc-file"}, {"read-only", true}, {"locking", "off"}});
        a << QStringLiteral("-blockdev") << jsonArg({{"driver", "raw"}, {"file", "disc-file"}, {"node-name", "disc"}, {"read-only", true}});
        a << QStringLiteral("-device") << QStringLiteral("usb-bot,id=cdusb,bus=xhci.0") << QStringLiteral("-device") << QStringLiteral("scsi-cd,id=cd0,bus=cdusb.0,drive=disc,bootindex=2");
    }
    // A ready-made Linux's first-start settings (cloud-init's NoCloud seed,
    // a small read-only FAT drive labelled "cidata")
    if (QFileInfo(dir + QStringLiteral("/seed")).isDir()) {
        a << QStringLiteral("-blockdev") << jsonArg({{"driver", "vvfat"}, {"dir", dir + QStringLiteral("/seed")}, {"label", "cidata"}, {"node-name", "seed"}, {"read-only", true}});
        a << QStringLiteral("-device") << QStringLiteral("virtio-blk-pci,drive=seed");
    }

    // The screen: QEMU's D-Bus display, one connection per client handed over
    // through the control socket (p2p), no GL
    if (arm) a << QStringLiteral("-device") << (windows ? QStringLiteral("ramfb") : QStringLiteral("virtio-gpu-pci,id=video0,xres=1280,yres=800"));
    else a << QStringLiteral("-device") << QStringLiteral("virtio-vga,id=video0,xres=1280,yres=800");
    a << QStringLiteral("-display") << (cfg.value(QLatin1String("sound")).toBool(true) ? QStringLiteral("dbus,p2p=yes,gl=off,audiodev=snd0") : QStringLiteral("dbus,p2p=yes,gl=off"));
    if (cfg.value(QLatin1String("sound")).toBool(true)) {
        a << QStringLiteral("-audiodev") << QStringLiteral("dbus,id=snd0");
        a << QStringLiteral("-device") << QStringLiteral("intel-hda,id=hda") << QStringLiteral("-device") << QStringLiteral("hda-output,audiodev=snd0,bus=hda.0");
    }
    // Copy and paste with the system inside (its spice-vdagent), and QEMU's
    // guest agent (qemu-guest-agent, or the drivers disc's on Windows): when
    // Lockers copies the VM while it runs (zirah-lockers backup), the system
    // inside finishes writing first, so the copy is clean (qga.sock)
    a << QStringLiteral("-device") << QStringLiteral("virtio-serial-pci,id=vser0");
    if (cfg.value(QLatin1String("clipboard")).toBool(true)) {
        a << QStringLiteral("-chardev") << QStringLiteral("qemu-vdagent,id=vdagent,clipboard=on,mouse=off");
        a << QStringLiteral("-device") << QStringLiteral("virtserialport,bus=vser0.0,chardev=vdagent,name=com.redhat.spice.0");
    }
    a << QStringLiteral("-chardev") << QStringLiteral("socket,id=qga,path=%1/qga.sock,server=on,wait=off").arg(rt);
    a << QStringLiteral("-device") << QStringLiteral("virtserialport,bus=vser0.0,chardev=qga,name=org.qemu.guest_agent.0");

    // Network: passt, as the person, so the app firewall sees it (and names
    // it after the VM); nothing comes in unless a port is added
    if (cfg.value(QLatin1String("network")).toString(QStringLiteral("online")) == QLatin1String("online")) {
        a << QStringLiteral("-netdev") << QStringLiteral("stream,id=net0,server=off,addr.type=unix,addr.path=%1").arg(passtSocket(name));
        // romfile=: no network boot ROM (UEFI has its own driver; arm64's QEMU has no iPXE)
        a << QStringLiteral("-device") << QStringLiteral("%1,netdev=net0,romfile=").arg(windows && !arm ? QStringLiteral("e1000e") : QStringLiteral("virtio-net-pci"));
    }

    // The virtual security chip (swtpm, its state in the VM's folder)
    if (cfg.value(QLatin1String("tpm")).toBool()) {
        a << QStringLiteral("-chardev") << QStringLiteral("socket,id=chrtpm,path=%1/swtpm.sock").arg(rt);
        a << QStringLiteral("-tpmdev") << QStringLiteral("emulator,id=tpm0,chardev=chrtpm");
        a << QStringLiteral("-device") << (arm ? QStringLiteral("tpm-tis-device,tpmdev=tpm0") : QStringLiteral("tpm-crb,tpmdev=tpm0"));
    }

    // Shared folders (virtio-fs; one virtiofsd each, started by zirah-vm)
    const QJsonArray shares = cfg.value(QLatin1String("shares")).toArray();
    for (const QJsonValue &v : shares) {
        const QJsonObject s = v.toObject();
        const QString tag = s.value(QLatin1String("tag")).toString();
        a << QStringLiteral("-chardev") << QStringLiteral("socket,id=fs-%1,path=%2/fs-%1.sock").arg(tag, rt);
        a << QStringLiteral("-device") << QStringLiteral("vhost-user-fs-pci,id=share-%1,chardev=fs-%1,tag=%1").arg(tag);
    }
    // Spare slots for folders shared and devices given while it runs
    for (int i = 1; i <= 4; ++i)
        a << QStringLiteral("-device") << QStringLiteral("pcie-root-port,id=hp%1,chassis=%1").arg(i);

    if (!windows) a << QStringLiteral("-device") << QStringLiteral("virtio-rng-pci");

    // Control: one socket for Lockers, one for the VM's window, one for its
    // copies (zirah-lockers backup; each socket serves one at a time)
    a << QStringLiteral("-chardev") << QStringLiteral("socket,id=qmp-app,path=%1/qmp-app.sock,server=on,wait=off").arg(rt)
      << QStringLiteral("-mon") << QStringLiteral("chardev=qmp-app,mode=control");
    a << QStringLiteral("-chardev") << QStringLiteral("socket,id=qmp-win,path=%1/qmp-win.sock,server=on,wait=off").arg(rt)
      << QStringLiteral("-mon") << QStringLiteral("chardev=qmp-win,mode=control");
    a << QStringLiteral("-chardev") << QStringLiteral("socket,id=qmp-copy,path=%1/qmp-copy.sock,server=on,wait=off").arg(rt)
      << QStringLiteral("-mon") << QStringLiteral("chardev=qmp-copy,mode=control");

    const QString loadvm = cfg.value(QLatin1String("loadOnStart")).toString();
    if (!loadvm.isEmpty()) a << QStringLiteral("-loadvm") << loadvm;
    return a;
}
}   // namespace vm
