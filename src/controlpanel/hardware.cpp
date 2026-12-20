#include "hardware.h"
#include "memory.h"
#include "sysfacts.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QSet>
#include <QSysInfo>
#include <QTextStream>
#include <QtConcurrent>

using ferrix::readLine;

HardwareInfo::HardwareInfo(QObject *parent) : QObject(parent) { refresh(); }

void HardwareInfo::refresh()
{
    if (m_running) return;
    m_running = true;
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher] {
        m_data = watcher->result();
        m_ready = true;
        m_running = false;
        watcher->deleteLater();
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run(&HardwareInfo::collect));
}

namespace
{
// Names from pci.ids / usb.ids: "vendor" lines start at column 0, "device"
// lines with one tab. Only the ids asked for are kept.
struct IdNames
{
    QHash<QString, QString> vendors, devices;   // "8086" → name, "8086:a0f0" → name
};
IdNames readIds(const QStringList &files, const QSet<QString> &wanted)
{
    IdNames out;
    for (const QString &file : files) {
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        QString vendor;
        bool keepVendor = false;
        while (!f.atEnd()) {
            const QByteArray raw = f.readLine();
            if (raw.isEmpty() || raw.startsWith('#')) continue;
            if (raw.startsWith("C ")) break;   // device classes follow; not needed
            if (raw.at(0) != '\t') {
                vendor = QString::fromLatin1(raw.left(4)).toLower();
                keepVendor = wanted.contains(vendor);
                if (keepVendor) out.vendors.insert(vendor, QString::fromUtf8(raw.mid(6)).trimmed());
            } else if (keepVendor && raw.size() > 7 && raw.at(1) != '\t') {
                const QString id = vendor + ":" + QString::fromLatin1(raw.mid(1, 4)).toLower();
                if (wanted.contains(id)) out.devices.insert(id, QString::fromUtf8(raw.mid(7)).trimmed());
            }
        }
        if (!out.vendors.isEmpty()) break;
    }
    return out;
}

QString hexId(const QString &path) { return readLine(path).remove("0x").toLower(); }
QString driverOf(const QString &devicePath)
{
    return QFileInfo(QFile::symLinkTarget(devicePath + "/driver")).fileName();
}

// Kernel module licences: GPL-compatible ones are free software.
QString licenceOf(const QString &driver, QHash<QString, QString> &cache)
{
    if (driver.isEmpty()) return {};
    if (cache.contains(driver)) return cache.value(driver);
    QString module = QFileInfo(QFile::symLinkTarget("/sys/bus/pci/drivers/" + driver + "/module")).fileName();
    if (module.isEmpty()) module = QFileInfo(QFile::symLinkTarget("/sys/bus/usb/drivers/" + driver + "/module")).fileName();
    if (module.isEmpty()) module = driver;
    QProcess p;
    p.start("modinfo", {"-F", "license", module});
    p.waitForFinished(2000);
    QString lic = QString::fromUtf8(p.readAllStandardOutput()).trimmed().section('\n', 0, 0);
    if (lic.isEmpty()) lic = "GPL";   // built into the kernel: GPL like the kernel
    cache.insert(driver, lic);
    return lic;
}
bool isFree(const QString &licence)
{
    return licence.contains("GPL") || licence.contains("BSD") || licence.contains("MIT") || licence.contains("MPL");
}

QString shorten(QString vendor)
{
    // "Intel Corporation" → "Intel"; "NVIDIA Corporation" → "NVIDIA"
    for (const char *suffix : {" Corporation", " Corp.", " Inc.", ", Inc.", " Co., Ltd.", " Technology", " Semiconductor Co., Ltd.", " Limited", " Ltd."})
        if (vendor.endsWith(QLatin1String(suffix))) vendor.chop(qstrlen(suffix));
    if (vendor.startsWith("Advanced Micro Devices")) return "AMD";
    if (vendor.startsWith("Red Hat")) return "Red Hat";
    return vendor.trimmed();
}

// What a device is, from its PCI class
QString pciGroup(const QString &cls)
{
    const QString c = cls.left(2);
    if (c == "03") return "Graphics";
    if (c == "01") return "Storage";
    if (c == "02" || c == "0d") return "Network";
    if (c == "04") return "Sound and camera";
    if (c == "0c" && cls.mid(2, 2) == "03") return "USB controllers";
    if (c == "06") return "";        // bridges: plumbing, not shown
    return "Other devices";
}
}

QVariantMap HardwareInfo::collect()
{
    QVariantMap out;
    QHash<QString, QString> licences;
    QMap<QString, QVariantList> groups;   // label → rows
    QStringList groupOrder{"Processor", "Memory", "Graphics", "Storage", "Network", "Sound and camera", "USB devices",
                           "USB controllers", "Other devices", "Firmware"};
    QVariantList drivers, recommended;
    QSet<QString> driverSeen;
    auto addDriver = [&](const QString &module, const QString &device) {
        if (module.isEmpty() || driverSeen.contains(module)) return;
        driverSeen.insert(module);
        const QString lic = licenceOf(module, licences);
        drivers << QVariantMap{{"module", module}, {"device", device}, {"licence", lic}, {"free", isFree(lic)}};
    };
    auto chipFor = [&](const QString &driver) -> QPair<QString, QString> {
        if (driver.isEmpty()) return {QObject::tr("No driver"), "warn"};
        const QString lic = licenceOf(driver, licences);
        return {driver + " · " + (isFree(lic) ? QObject::tr("free") : QObject::tr("non-free")), isFree(lic) ? "ok" : "none"};
    };
    auto row = [&](const QString &group, const QString &name, const QString &detail, const QString &driver,
                   const QString &kindOverride = {}, const QString &chipOverride = {}) {
        const auto chip = chipFor(driver);
        groups[group] << QVariantMap{{"name", name}, {"detail", detail},
                                     {"driver", chipOverride.isEmpty() ? chip.first : chipOverride},
                                     {"kind", kindOverride.isEmpty() ? chip.second : kindOverride}, {"action", false}};
    };

    // ---- processor ----------------------------------------------------------
    QString cpuModel, cpuVendor;
    int cpus = QThread::idealThreadCount(), cores = 0, sockets = 1, threadsPerCore = 1;
    double maxMhz = 0;
    {
        QProcess p;
        p.start("lscpu", {"-J"});
        p.waitForFinished(4000);
        const QJsonArray rows = QJsonDocument::fromJson(p.readAllStandardOutput()).object().value("lscpu").toArray();
        std::function<void(const QJsonArray &)> walk = [&](const QJsonArray &a) {
            for (const QJsonValue &v : a) {
                const QJsonObject o = v.toObject();
                const QString f = o.value("field").toString().remove(':');
                const QString d = o.value("data").toString();
                if (f == "Model name" && cpuModel.isEmpty()) cpuModel = d;
                else if (f == "Vendor ID") cpuVendor = d;
                else if (f == "CPU(s)") cpus = d.toInt();
                else if (f == "Core(s) per socket" || f == "Core(s) per cluster") cores = qMax(cores, d.toInt());
                else if (f == "Socket(s)" || f == "Cluster(s)") sockets = qMax(1, d.toInt());
                else if (f == "Thread(s) per core") threadsPerCore = qMax(1, d.toInt());
                else if (f == "CPU max MHz") maxMhz = QLocale::c().toDouble(d);
                if (o.contains("children")) walk(o.value("children").toArray());
            }
        };
        walk(rows);
    }
    if (cpuModel.isEmpty() || cpuModel == "-") cpuModel = cpuVendor.isEmpty() ? QSysInfo::currentCpuArchitecture() : cpuVendor;
    const int coreCount = cores > 0 ? cores * sockets : cpus;
    QString cpuDetail = coreCount == cpus ? ferrix::plural(cpus, QObject::tr("1 core"), QObject::tr("%1 cores"))
                                          : QObject::tr("%1 cores, %2 threads").arg(coreCount).arg(cpus);
    if (maxMhz > 0) cpuDetail += ", " + QObject::tr("up to %1 GHz").arg(QLocale().toString(maxMhz / 1000.0, 'f', 1));
    cpuDetail += " · " + QSysInfo::currentCpuArchitecture();
    const QString cpufreq = readLine("/sys/devices/system/cpu/cpu0/cpufreq/scaling_driver");
    row("Processor", cpuModel, cpuDetail, cpufreq, cpufreq.isEmpty() ? "none" : QString(),
        cpufreq.isEmpty() ? QObject::tr("No speed control") : QString());
    if (!cpufreq.isEmpty()) addDriver(cpufreq, QObject::tr("Processor speed"));

    // ---- memory --------------------------------------------------------------
    const ferrix::Memory memory = ferrix::memoryNow();

    // ---- PCI devices -----------------------------------------------------------
    struct Pci { QString path, cls, vendor, device, driver; };
    QList<Pci> pci;
    QSet<QString> wantedPci;
    for (const QFileInfo &fi : QDir("/sys/bus/pci/devices").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        Pci d{fi.filePath(), hexId(fi.filePath() + "/class").rightJustified(6, '0'), hexId(fi.filePath() + "/vendor"),
              hexId(fi.filePath() + "/device"), driverOf(fi.filePath())};
        // virtio: the PCI part is only transport; the device's own driver sits below it
        if (d.driver == "virtio-pci")
            for (const QString &sub : QDir(fi.filePath()).entryList({"virtio*"}, QDir::Dirs | QDir::NoDotAndDotDot))
                if (const QString inner = driverOf(fi.filePath() + "/" + sub); !inner.isEmpty()) { d.driver = inner; break; }
        pci << d;
        wantedPci << d.vendor << d.vendor + ":" + d.device;
    }
    const IdNames pciNames = readIds({"/usr/share/misc/pci.ids", "/usr/share/hwdata/pci.ids"}, wantedPci);
    auto pciName = [&](const Pci &d) {
        const QString v = shorten(pciNames.vendors.value(d.vendor, QObject::tr("Unknown maker") + " " + d.vendor));
        const QString n = pciNames.devices.value(d.vendor + ":" + d.device, QObject::tr("device %1").arg(d.device));
        return v + " " + n;
    };
    QStringList gpuNames;
    QVariantList gpuList;   // [{ slot, name, maker, model, driver }] for Drivers' card
    QHash<QString, QString> nameByPath;
    for (const Pci &d : pci) {
        const QString group = pciGroup(d.cls);
        const QString name = pciName(d);
        nameByPath.insert(QFileInfo(d.path).canonicalFilePath(), name);
        if (group.isEmpty()) continue;
        // Virtual machines: virtio devices are listed by what they are
        // (disk, network card) further down; only a virtual GPU stays here.
        if ((d.vendor == "1af4" || d.vendor == "1b36") && group != "Graphics") continue;
        if (group == "Graphics") {
            gpuNames << name;
            gpuList << QVariantMap{{"slot", QFileInfo(d.path).fileName()}, {"name", name},
                                   {"maker", shorten(pciNames.vendors.value(d.vendor))},
                                   {"model", pciNames.devices.value(d.vendor + ":" + d.device)}, {"driver", d.driver},
                                   {"vendorId", d.vendor}};
        }
        QString detail = QObject::tr("PCI Express") + " · " + QFileInfo(d.path).fileName();
        const bool nvidia = d.vendor == "10de" && group == "Graphics";
        const bool needsBetter = nvidia && d.driver != "nvidia";
        if (nvidia && d.driver == "nouveau") detail = QObject::tr("Runs on the free nouveau driver, which is slower and saves less power");
        groups[group] << QVariantMap{{"name", name}, {"detail", detail},
                                     {"driver", needsBetter && d.driver == "nouveau" ? QObject::tr("nouveau · free, slower") : chipFor(d.driver).first},
                                     {"kind", needsBetter ? "warn" : chipFor(d.driver).second}, {"action", needsBetter}};
        addDriver(d.driver, name);
        if (nvidia) {
            recommended << QVariantMap{
                {"device", name}, {"name", QObject::tr("NVIDIA driver")}, {"licence", QObject::tr("Non-free")},
                {"why", QObject::tr("Full speed for games, video and CUDA, with power saving. The free driver runs this GPU slowly.")},
                {"status", d.driver == "nvidia" ? QObject::tr("Installed and in use.")
                                                 : QObject::tr("Comes as a signed Ferrix add-on (Drivers). Until it’s installed, the free driver keeps this GPU working.")},
                {"installed", d.driver == "nvidia"}, {"canInstall", true}};
        } else if (d.driver.isEmpty() && group != "USB controllers") {
            recommended << QVariantMap{
                {"device", name}, {"name", QObject::tr("No driver for this device")}, {"licence", ""},
                {"why", QObject::tr("Ferrix doesn't have a driver for it, so it isn't used.")},
                {"status", QObject::tr("If Ferrix gets a driver for it, it comes as a signed add-on and is offered here.")},
                {"installed", false}, {"canInstall", false}};
        }
    }

    // ---- storage ---------------------------------------------------------------
    const bool encrypted = ferrix::rootIsEncrypted();
    qint64 storageTotal = 0;
    QStringList storageNames;
    for (const QFileInfo &fi : QDir("/sys/block").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString n = fi.fileName();
        if (n.startsWith("loop") || n.startsWith("ram") || n.startsWith("zram") || n.startsWith("dm-") || n.startsWith("md")) continue;
        const qint64 bytes = readLine(fi.filePath() + "/size").toLongLong() * 512;
        if (bytes <= 0) continue;
        const bool removable = readLine(fi.filePath() + "/removable") == "1";
        const bool rotational = readLine(fi.filePath() + "/queue/rotational") == "1";
        QString model = readLine(fi.filePath() + "/device/model");
        const QString vendor = readLine(fi.filePath() + "/device/vendor");
        QString driver = driverOf(fi.filePath() + "/device");
        if (n.startsWith("nvme")) driver = "nvme";
        if (n.startsWith("vd")) driver = "virtio_blk";
        if (model.isEmpty()) model = n.startsWith("vd") ? QObject::tr("Virtual disk") : (n.startsWith("sr") ? QObject::tr("Optical drive") : n);
        if (!vendor.isEmpty() && vendor != "ATA" && !vendor.startsWith("0x") && !model.startsWith(vendor)) model = vendor + " " + model;
        QStringList detail{ferrix::humanSize(bytes)};
        detail << (n.startsWith("nvme") ? QObject::tr("NVMe SSD") : n.startsWith("vd") ? QObject::tr("virtual")
                   : rotational ? QObject::tr("hard disk") : QObject::tr("solid state"));
        if (removable) detail << QObject::tr("removable");
        else storageTotal += bytes;
        if (!removable) storageNames << model;
        row(removable ? "USB devices" : "Storage", model, detail.join(" · "), driver);
        addDriver(driver, model);
    }

    // ---- network ---------------------------------------------------------------
    for (const QFileInfo &fi : QDir("/sys/class/net").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString n = fi.fileName();
        if (!QFileInfo::exists(fi.filePath() + "/device")) continue;   // lo, bridges, VPNs
        const bool wifi = QFileInfo::exists(fi.filePath() + "/wireless") || QFileInfo::exists(fi.filePath() + "/phy80211");
        const QString dev = QFileInfo(fi.filePath() + "/device").canonicalFilePath();
        const QString driver = driverOf(fi.filePath() + "/device");
        QString name = nameByPath.value(dev);
        if (name.isEmpty()) name = QFileInfo(dev).fileName().startsWith("virtio") ? QObject::tr("Virtual network card") : n;
        // PCI network cards were listed already; give them their role instead
        QVariantList &rows = groups["Network"];
        bool found = false;
        for (QVariant &r : rows) {
            QVariantMap m = r.toMap();
            if (m.value("name") == name) { m["detail"] = (wifi ? QObject::tr("Wi-Fi") : QObject::tr("Wired network")) + " · " + n; r = m; found = true; }
        }
        if (!found) { row("Network", name, (wifi ? QObject::tr("Wi-Fi") : QObject::tr("Wired network")) + " · " + n, driver); addDriver(driver, name); }
    }

    // ---- sound and camera --------------------------------------------------------
    {
        QFile f("/proc/asound/cards");
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            for (const QString &l : QString::fromUtf8(f.readAll()).split('\n')) {
                const auto m = QRegularExpression("^\\s*(\\d+) \\[[^\\]]*\\]: (\\S+) - (.*)$").match(l);
                if (!m.hasMatch()) continue;
                const QString driver = driverOf("/sys/class/sound/card" + m.captured(1) + "/device");
                const QString name = m.captured(3).trimmed();
                bool listed = false;
                for (const QVariant &r : groups.value("Sound and camera")) listed = listed || r.toMap().value("name").toString().contains(name);
                if (!listed) { row("Sound and camera", name, QObject::tr("Speakers, headphones and microphones"), driver); addDriver(driver, name); }
            }
        }
    }
    for (const QFileInfo &fi : QDir("/sys/class/video4linux").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        if (readLine(fi.filePath() + "/index") != "0") continue;
        const QString driver = driverOf(fi.filePath() + "/device");
        row("Sound and camera", readLine(fi.filePath() + "/name"), QObject::tr("Camera"), driver);
        addDriver(driver, QObject::tr("Camera"));
    }

    // ---- USB devices -------------------------------------------------------------
    struct Usb { QString path, vendor, product, maker, name, driver; };
    QList<Usb> usb;
    QSet<QString> wantedUsb;
    for (const QFileInfo &fi : QDir("/sys/bus/usb/devices").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString n = fi.fileName();
        if (n.startsWith("usb") || n.contains(':')) continue;   // root hubs and interfaces
        Usb d{fi.filePath(), hexId(fi.filePath() + "/idVendor"), hexId(fi.filePath() + "/idProduct"),
              readLine(fi.filePath() + "/manufacturer"), readLine(fi.filePath() + "/product"), {}};
        if (readLine(fi.filePath() + "/bDeviceClass") == "09") continue;   // hubs
        // The driver of its first interface that has one
        for (const QFileInfo &itf : QDir(fi.filePath()).entryInfoList({n + ":*"}, QDir::Dirs | QDir::System)) {
            d.driver = driverOf(itf.filePath());
            if (!d.driver.isEmpty()) break;
        }
        usb << d;
        wantedUsb << d.vendor << d.vendor + ":" + d.product;
    }
    const IdNames usbNames = readIds({"/usr/share/misc/usb.ids", "/var/lib/usbutils/usb.ids", "/usr/share/hwdata/usb.ids"}, wantedUsb);
    for (const Usb &d : usb) {
        QString name = d.name;
        if (name.isEmpty()) name = usbNames.devices.value(d.vendor + ":" + d.product, QObject::tr("USB device %1:%2").arg(d.vendor, d.product));
        QString maker = d.maker.isEmpty() ? usbNames.vendors.value(d.vendor) : d.maker;
        maker = shorten(maker);
        if (!maker.isEmpty() && !name.startsWith(maker)) name = maker + " " + name;
        const QString detail = QObject::tr("USB") + " · " + d.vendor + ":" + d.product;
        row("USB devices", name, detail, d.driver);
        addDriver(d.driver, name);
    }

    // ---- firmware --------------------------------------------------------------
    {
        const QString biosVendor = readLine("/sys/class/dmi/id/bios_vendor");
        const QString biosVersion = readLine("/sys/class/dmi/id/bios_version");
        const bool efi = QFileInfo::exists("/sys/firmware/efi");
        const int sb = ferrix::secureBootState();
        const QString tpm = ferrix::tpmVersion();
        QStringList detail;
        detail << (sb == 1 ? QObject::tr("Secure Boot on") : sb == 0 ? QObject::tr("Secure Boot off") : QObject::tr("No Secure Boot"));
        detail << (tpm.isEmpty() ? QObject::tr("no TPM") : QObject::tr("TPM %1").arg(tpm));
        QString name = (efi ? QStringLiteral("UEFI") : QStringLiteral("BIOS"));
        if (!biosVendor.isEmpty()) name += " · " + biosVendor;
        if (!biosVersion.isEmpty()) name += " " + biosVersion;
        groups["Firmware"] << QVariantMap{{"name", name}, {"detail", detail.join(" · ")},
                                          {"driver", sb == 1 ? QObject::tr("Secure Boot on") : QObject::tr("Firmware")},
                                          {"kind", sb == 1 ? "ok" : "none"}, {"action", false}};
        const QString product = readLine("/sys/class/dmi/id/product_name");
        const QString maker = readLine("/sys/class/dmi/id/sys_vendor");
        if (!product.isEmpty()) out["machine"] = (maker.isEmpty() ? product : maker + " " + product);
    }

    // ---- summary -----------------------------------------------------------------
    QVariantList summary;
    summary << QVariantMap{{"label", QObject::tr("Processor")}, {"value", ferrix::plural(coreCount, QObject::tr("1 core"), QObject::tr("%1 cores"))}, {"sub", cpuModel}};
    summary << QVariantMap{{"label", QObject::tr("Memory")}, {"value", ferrix::memorySize(memory.installed)},
                           {"sub", QObject::tr("%1 in use").arg(ferrix::memorySize(memory.used))}};
    summary << QVariantMap{{"label", QObject::tr("Graphics")},
                           {"value", gpuNames.size() <= 1 ? (gpuNames.isEmpty() ? QObject::tr("None found") : QObject::tr("1 GPU")) : QObject::tr("%1 GPUs").arg(gpuNames.size())},
                           {"sub", gpuNames.join(" · ")}};
    summary << QVariantMap{{"label", QObject::tr("Storage")}, {"value", ferrix::humanSize(storageTotal)},
                           {"sub", encrypted ? QObject::tr("Encrypted") : QObject::tr("Not encrypted")}};
    out["summary"] = summary;
    out["facts"] = QVariantMap{{"machine", out.value("machine")}, {"cpuModel", cpuModel}, {"cores", coreCount}, {"threads", cpus},
                               {"arch", QSysInfo::currentCpuArchitecture()}, {"memTotal", memory.installed}, {"memUsed", memory.used},
                               // (in words too, so that every page writes them alike)
                               {"memTotalText", ferrix::memorySize(memory.installed)}, {"memUsedText", ferrix::memorySize(memory.used)},
                               {"storageTotal", storageTotal}, {"gpus", gpuNames.size()}, {"gpuList", gpuList}, {"encrypted", encrypted},
                               {"secureBoot", ferrix::secureBootState()}, {"tpm", ferrix::tpmVersion()},
                               {"efi", QFileInfo::exists("/sys/firmware/efi")}};

    QVariantList groupList;
    QString report = QObject::tr("Hardware of %1").arg(out.value("machine", QSysInfo::machineHostName()).toString()) + "\n";
    report += ferrix::osPrettyName() + " · Linux " + QSysInfo::kernelVersion() + " · " + QSysInfo::currentCpuArchitecture() + "\n";
    report += QObject::tr("Memory: %1").arg(ferrix::memorySize(memory.installed)) + "\n";
    for (const QString &g : groupOrder) {
        const QVariantList rows = groups.value(g);
        if (rows.isEmpty()) continue;
        groupList << QVariantMap{{"label", QObject::tr(g.toUtf8().constData())}, {"key", g}, {"rows", rows}};
        report += "\n" + g + "\n";
        for (const QVariant &r : rows) {
            const QVariantMap m = r.toMap();
            report += "  " + m.value("name").toString() + " — " + m.value("detail").toString() + " — " + m.value("driver").toString() + "\n";
        }
    }
    out["groups"] = groupList;
    out["recommended"] = recommended;
    std::sort(drivers.begin(), drivers.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("module").toString() < b.toMap().value("module").toString();
    });
    out["drivers"] = drivers;
    out["report"] = report;
    return out;
}
