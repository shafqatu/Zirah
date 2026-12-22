#include "parts.h"

#include "healthwords.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QStandardPaths>
#include <functional>
#include <memory>

namespace
{
const QString kHelper = QStringLiteral("/usr/libexec/zirah/zirah-parts-helper");
const QString kUd = QStringLiteral("org.freedesktop.UDisks2");
const QString kBlock = QStringLiteral("org.freedesktop.UDisks2.Block");
const QString kFs = QStringLiteral("org.freedesktop.UDisks2.Filesystem");
const QString kTable = QStringLiteral("org.freedesktop.UDisks2.PartitionTable");
const QString kCrypt = QStringLiteral("org.freedesktop.UDisks2.Encrypted");
constexpr qint64 kMiB = 1 << 20;
constexpr qint64 kGB = 1000LL * 1000 * 1000;

using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

// Development: ZIRAH_PARTS_HELPER names a program run directly, without pkexec
QString devHelper() { return qEnvironmentVariable("ZIRAH_PARTS_HELPER"); }

QString bytesText(const QVariant &v)
{
    QByteArray b = v.toByteArray();
    while (b.endsWith('\0')) b.chop(1);
    return QString::fromUtf8(b);
}
QStringList byteLists(const QVariant &v)
{
    QStringList out;
    const QDBusArgument arg = v.value<QDBusArgument>();
    if (arg.currentType() == QDBusArgument::ArrayType) {
        arg.beginArray();
        while (!arg.atEnd()) {
            QByteArray b;
            arg >> b;
            while (b.endsWith('\0')) b.chop(1);
            out << QString::fromUtf8(b);
        }
        arg.endArray();
    } else {
        for (const QVariant &x : v.toList()) out << bytesText(x);
    }
    return out;
}
QString udWhy(const QDBusMessage &r)
{
    QString m = r.errorMessage();
    const int colon = m.lastIndexOf(QLatin1String(": "));
    if (colon > 0 && colon < m.size() - 2) m = m.mid(colon + 2);
    return m.isEmpty() ? r.errorName() : m;
}
QString fsWords(const QString &fs)
{
    if (fs == QLatin1String("ext4")) return QStringLiteral("ext4");
    if (fs == QLatin1String("ntfs")) return QStringLiteral("NTFS");
    if (fs == QLatin1String("vfat")) return QStringLiteral("FAT32");
    if (fs == QLatin1String("exfat")) return QStringLiteral("exFAT");
    if (fs == QLatin1String("crypto_LUKS")) return PartsModel::tr("Encrypted");
    if (fs == QLatin1String("swap")) return PartsModel::tr("Swap");
    if (fs == QLatin1String("btrfs")) return QStringLiteral("Btrfs");
    if (fs == QLatin1String("xfs")) return QStringLiteral("XFS");
    if (fs == QLatin1String("BitLocker")) return QStringLiteral("BitLocker");
    if (fs == QLatin1String("iso9660")) return PartsModel::tr("Disc image");
    return fs;
}
// The steps a change goes through, as the helper names its stages
QVariantList stepsFor(const QString &kind)
{
    auto s = [](const char *id, const QString &text) { return QVariantMap{{"id", QString::fromLatin1(id)}, {"text", text}}; };
    if (kind == QLatin1String("shrink-windows"))
        return {s("check", PartsModel::tr("Checking Windows’ part")), s("move", PartsModel::tr("Moving files from its end, inside Windows’ part")),
                s("table", PartsModel::tr("Making the part smaller")), s("recheck", PartsModel::tr("Checking Windows’ part again"))};
    if (kind == QLatin1String("make-place"))
        return {s("table", PartsModel::tr("Adding the new part")), s("format", PartsModel::tr("Making its file system")), s("open", PartsModel::tr("Opening it in Files"))};
    if (kind == QLatin1String("set-up"))
        return {s("table", PartsModel::tr("Making the new parts")), s("format", PartsModel::tr("Making their file systems")), s("open", PartsModel::tr("Opening them in Files"))};
    if (kind == QLatin1String("erase") || kind == QLatin1String("erase-drive"))
        return {s("close", PartsModel::tr("Closing what’s open on it")), s("erase", PartsModel::tr("Erasing")),
                s("format", PartsModel::tr("Making its file system")), s("open", PartsModel::tr("Opening it in Files"))};
    if (kind == QLatin1String("grow-files"))
        return {s("table", PartsModel::tr("Growing the part")), s("lock", PartsModel::tr("Growing its encryption")), s("fs", PartsModel::tr("Growing its file system"))};
    if (kind == QLatin1String("restart-to-stick"))
        return {s("entry", PartsModel::tr("Telling the computer to start from the stick next"))};
    // Zirah's own swap part (zirah-parts-helper swap-size): made another size, or removed
    if (kind == QLatin1String("swap-size"))
        return {s("off", PartsModel::tr("Moving what’s in it back into memory")), s("table", PartsModel::tr("Changing the part’s size")),
                s("blank", PartsModel::tr("Making it blank")), s("on", PartsModel::tr("Turning it on with a new key"))};
    if (kind == QLatin1String("swap-remove"))
        return {s("off", PartsModel::tr("Moving what’s in it back into memory")), s("table", PartsModel::tr("Removing the part"))};
    return {};
}
QString titleFor(const QString &kind)
{
    if (kind == QLatin1String("shrink-windows")) return PartsModel::tr("Making Windows smaller");
    if (kind == QLatin1String("make-place")) return PartsModel::tr("Making a place for files");
    if (kind == QLatin1String("set-up")) return PartsModel::tr("Setting up the disk");
    if (kind == QLatin1String("erase") || kind == QLatin1String("erase-drive")) return PartsModel::tr("Erasing the drive");
    if (kind == QLatin1String("grow-files")) return PartsModel::tr("Growing Your files");
    if (kind == QLatin1String("restart-to-stick")) return PartsModel::tr("Getting ready to start from the stick");
    if (kind == QLatin1String("swap-size")) return PartsModel::tr("Changing the swap part");
    if (kind == QLatin1String("swap-remove")) return PartsModel::tr("Removing the swap part");
    return {};
}
}   // namespace

PartsModel::PartsModel(QObject *parent) : QObject(parent)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(1500);
    // Only once the Parts tab has looked (the Space tab alone never runs the helper)
    connect(&m_soon, &QTimer::timeout, this, [this] { if (!m_running && m_looked) look(); });
    m_power.setInterval(15000);
    connect(&m_power, &QTimer::timeout, this, &PartsModel::readPower);
    m_power.start();
    readPower();
    // A drive plugged in or taken out: look again
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(kUd, QStringLiteral("/org/freedesktop/UDisks2"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                QStringLiteral("InterfacesAdded"), this, SLOT(udisksChanged()));
    bus.connect(kUd, QStringLiteral("/org/freedesktop/UDisks2"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                QStringLiteral("InterfacesRemoved"), this, SLOT(udisksChanged()));
}

void PartsModel::udisksChanged() { m_soon.start(); }

void PartsModel::readPower()
{
    bool battery = false, discharging = false, mains = false;
    const QDir dir(QStringLiteral("/sys/class/power_supply"));
    for (const QString &n : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        auto read = [&](const char *f) {
            QFile file(dir.filePath(n) + QLatin1Char('/') + QLatin1String(f));
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).trimmed() : QString();
        };
        const QString type = read("type");
        if (type == QLatin1String("Battery") && read("scope") != QLatin1String("Device")) {
            battery = true;
            if (read("status") == QLatin1String("Discharging")) discharging = true;
        } else if ((type == QLatin1String("Mains") || type.startsWith(QLatin1String("USB"))) && read("online") == QLatin1String("1")) {
            mains = true;
        }
    }
    const bool now = battery && discharging && !mains;
    if (now != m_onBattery) { m_onBattery = now; emit powerChanged(); }
}

QString PartsModel::size(double bytes) const
{
    if (bytes <= 0) return QStringLiteral("0 B");
    const char *units[] = {"B", "kB", "MB", "GB", "TB"};
    double v = bytes;
    int u = 0;
    while (v >= 1000 && u < 4) { v /= 1000; ++u; }
    const QLocale l;
    return (v < 10 && u > 0 ? l.toString(v, 'f', 1) : l.toString(qRound64(v))) + QLatin1Char(' ') + QLatin1String(units[u]);
}

void PartsModel::look()
{
    if (m_looking) { m_lookAgain = true; return; }
    m_looking = true;
    emit lookingChanged();
    m_lookOut.clear();
    m_look = new QProcess(this);
    m_look->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_look, &QProcess::readyReadStandardOutput, this, [this] { m_lookOut += m_look->readAllStandardOutput(); });
    connect(m_look, &QProcess::finished, this, [this](int code) {
        m_lookOut += m_look->readAllStandardOutput();
        m_look->deleteLater();
        m_look = nullptr;
        m_looking = false;
        const QJsonObject o = QJsonDocument::fromJson(m_lookOut).object();
        if (o.contains(QLatin1String("disks"))) {
            m_lookError.clear();
            build(m_lookOut);
        } else {
            m_lookError = o.value(QLatin1String("error")).toString();
            if (m_lookError.isEmpty())
                m_lookError = code == 126 || code == 127 ? tr("Looking at the disks wasn’t allowed.") : tr("The disks couldn’t be looked at.");
            m_looked = true;
            emit disksChanged();
        }
        emit lookingChanged();
        if (m_lookAgain) { m_lookAgain = false; look(); }
    });
    connect(m_look, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart || !m_look) return;
        m_look->deleteLater();
        m_look = nullptr;
        m_looking = false;
        m_looked = true;
        m_lookError = tr("Disks’ helper couldn’t start.");
        emit disksChanged();
        emit lookingChanged();
    });
    if (!devHelper().isEmpty()) m_look->start(devHelper(), {QStringLiteral("look")});
    else m_look->start(QStringLiteral("pkexec"), {kHelper, QStringLiteral("look")});
}

// The helper's look, made into what the window draws: each disk's name and
// line, and its parts and empty space in order, merged where Zirah's system
// copies are three partitions each, every one with its words
void PartsModel::build(const QByteArray &json)
{
    const QJsonObject all = QJsonDocument::fromJson(json).object();
    const bool rootEncrypted = all.value(QLatin1String("rootEncrypted")).toBool();
    // Your files' kind: ext4, or btrfs or XFS (Install Zirah's "Choose my own")
    const QString rootFs = all.value(QLatin1String("rootFs")).toString();
    const QString rootFsName = rootFs == QLatin1String("xfs") ? QStringLiteral("XFS") : rootFs.isEmpty() ? QStringLiteral("ext4") : rootFs;
    // Why Zirah's own swap part stayed off this start (the helper's words), if it did
    const QString swapOff = all.value(QLatin1String("swapOff")).toString();
    QHash<QString, QVariantMap> health;
    for (const QVariant &v : diskhealth::drives()) {
        const QVariantMap h = v.toMap();
        health.insert(h.value(QStringLiteral("device")).toString(), h);
    }
    QVariantList out;
    int inside = 0;
    QJsonArray disks = all.value(QLatin1String("disks")).toArray();
    // This computer's disk first, then the others inside it, then plugged-in ones
    QList<QJsonObject> sorted;
    for (const QJsonValue &v : disks) sorted << v.toObject();
    std::stable_sort(sorted.begin(), sorted.end(), [](const QJsonObject &a, const QJsonObject &b) {
        auto rank = [](const QJsonObject &d) { return d.value(QLatin1String("system")).toBool() ? 0 : d.value(QLatin1String("removable")).toBool() ? 2 : 1; };
        return rank(a) < rank(b);
    });
    for (const QJsonObject &d : sorted) {
        const QString path = d.value(QLatin1String("path")).toString();
        const bool system = d.value(QLatin1String("system")).toBool();
        const bool removable = d.value(QLatin1String("removable")).toBool();
        const bool stick = d.value(QLatin1String("stick")).toBool();
        const bool rotational = d.value(QLatin1String("rotational")).toBool();
        const double total = d.value(QLatin1String("size")).toDouble();
        const QJsonObject win = d.value(QLatin1String("windows")).toObject();
        const bool hasWindows = !win.isEmpty();
        QString model = d.value(QLatin1String("model")).toString();
        const QString vendor = d.value(QLatin1String("vendor")).toString();
        if (!vendor.isEmpty() && !vendor.startsWith(QLatin1String("0x")) && !model.startsWith(vendor, Qt::CaseInsensitive) && vendor != QLatin1String("ATA"))
            model = vendor + QLatin1Char(' ') + model;
        model = model.simplified();

        QString title, glyph, kindWords;
        if (system) title = tr("This computer");
        else if (stick) title = tr("Zirah USB stick");
        else if (removable) title = model.isEmpty() ? tr("USB drive") : model;
        else {
            ++inside;
            title = inside == 1 ? tr("Second disk") : inside == 2 ? tr("Third disk") : tr("Disk %1").arg(inside + 1);
        }
        glyph = stick ? QStringLiteral("stick") : removable ? QStringLiteral("usb") : rotational ? QStringLiteral("hdd") : QStringLiteral("ssd");
        if (removable) kindWords = tr("USB drive · plugged in");
        else if (d.value(QLatin1String("tran")).toString() == QLatin1String("nvme")) kindWords = tr("NVMe solid-state disk");
        else if (rotational) kindWords = system ? tr("hard disk") : tr("hard disk inside this computer");
        else kindWords = system ? tr("solid-state disk") : tr("solid-state disk inside this computer");
        // (a plugged-in drive is already called by its model)
        const QString line = model.isEmpty() || removable ? kindWords : model + QStringLiteral(" · ") + kindWords;

        // Parts and gaps, in order along the disk
        struct Seg { double start; QVariantMap m; };
        QList<Seg> segs;
        const QJsonArray parts = d.value(QLatin1String("parts")).toArray();
        double filesFree = -1, filesEnd = -1, roomAfterFiles = 0;
        QString windowsPart;
        bool anyPart = false;
        for (int i = 0; i < parts.size(); ++i) {
            const QJsonObject p = parts.at(i).toObject();
            const QString role = p.value(QLatin1String("role")).toString();
            const QString fs = p.value(QLatin1String("fs")).toString();
            const double start = p.value(QLatin1String("start")).toDouble();
            double partSize = p.value(QLatin1String("size")).toDouble();
            const double used = p.value(QLatin1String("used")).toDouble();
            const bool running = p.value(QLatin1String("running")).toBool();
            const QString version = p.value(QLatin1String("version")).toString();
            const QString slot = p.value(QLatin1String("slot")).toString();
            QStringList mounts;
            for (const QJsonValue &m : p.value(QLatin1String("mounts")).toArray()) mounts << m.toString();
            anyPart = true;
            // A system copy is three partitions (usr, its verity, its signature): one on the ruler
            if (role == QLatin1String("zirah") && !segs.isEmpty()) {
                QVariantMap &last = segs.last().m;
                if (last.value("role") == role && last.value("slot") == slot) {
                    last["size"] = last.value("size").toDouble() + partSize;
                    continue;
                }
            }
            QString name, detail, why, cls, fsText = fsWords(fs);
            bool locked = p.value(QLatin1String("locked")).toBool();
            const QString label = p.value(QLatin1String("label")).toString(), fsLabel = p.value(QLatin1String("fsLabel")).toString();
            if (role == QLatin1String("esp")) {
                cls = QStringLiteral("sys");
                name = tr("Start-up");
                const bool zirahHere = d.value(QLatin1String("zirah")).toBool() || system;
                if (stick) {
                    detail = tr("Starts Zirah from the stick");
                    why = tr("The stick’s own start files. Disks doesn’t change them; erase the whole stick instead.");
                } else if (hasWindows && zirahHere) {
                    detail = tr("Windows and Zirah start from here");
                    why = tr("The computer’s firmware starts Windows and Zirah from here. A change could stop both from starting.");
                } else {
                    detail = zirahHere ? tr("Zirah starts from here") : hasWindows ? tr("Windows starts from here") : tr("The computer starts from here");
                    why = tr("The computer’s firmware starts the system from here. A change could stop it from starting.");
                }
            } else if (role == QLatin1String("msr")) {
                cls = QStringLiteral("wsys");
                name = tr("Windows reserved");
                detail = tr("Kept empty for Windows");
                why = tr("Windows keeps this small part empty for its own use. It holds no files.");
            } else if (role == QLatin1String("winre")) {
                cls = QStringLiteral("wsys");
                name = tr("Windows recovery");
                detail = tr("Windows repairs itself from here");
                why = tr("Windows repairs and resets itself from here. Zirah leaves it as Windows made it.");
            } else if (role == QLatin1String("zirah-boot")) {
                cls = QStringLiteral("sys");
                name = tr("Zirah start files");
                detail = tr("Zirah’s start menu and kernels");
                why = tr("Zirah’s start menu and kernels, signed. They’re here because Windows’ start-up part is too small for them.");
            } else if (role == QLatin1String("zirah")) {
                cls = QStringLiteral("sys");
                name = slot == QLatin1String("a") ? tr("Zirah system · copy A") : tr("Zirah system · copy B");
                if (stick || !system) {
                    detail = version.isEmpty() ? tr("Empty") : tr("Version %1").arg(version);
                    why = stick ? tr("The USB stick’s own Zirah. Disks doesn’t change it; erase the whole stick instead.")
                                : tr("Another Zirah, on this disk. Disks doesn’t change it; erase the whole disk instead.");
                } else if (running) {
                    detail = tr("Running now · version %1").arg(version);
                    why = tr("Zirah runs from this copy. It’s signed and checked at every start, and its size is fixed so any update fits.");
                } else {
                    detail = version.isEmpty() ? tr("The spare · empty until the next update") : tr("The spare · keeps %1 to go back to").arg(version);
                    why = version.isEmpty() ? tr("The spare copy: the next update is written here.")
                                            : tr("The spare copy: it keeps version %1 to go back to, and the next update is written here.").arg(version);
                }
            } else if (role == QLatin1String("files")) {
                cls = QStringLiteral("files");
                if (running) {
                    name = tr("Your files");
                    detail = tr("Home, apps and settings");
                    fsText = rootEncrypted ? tr("Encrypted · %1").arg(rootFsName) : rootFsName;
                    filesFree = used >= 0 ? partSize - used : -1;
                    filesEnd = start + partSize;
                } else {
                    name = stick ? tr("The stick’s files") : tr("Another Zirah’s files");
                    detail = stick ? tr("What you saved while running from the stick") : tr("Home, apps and settings of another Zirah");
                    why = stick ? tr("The stick’s own files. Disks doesn’t change them; erase the whole stick instead.")
                                : tr("Another Zirah’s files. Disks doesn’t change them; erase the whole disk instead.");
                    locked = true;
                }
            } else if (role == QLatin1String("windows")) {
                cls = QStringLiteral("win");
                name = tr("Windows (C:)");
                detail = win.value(QLatin1String("version")).toString();
                windowsPart = p.value(QLatin1String("path")).toString();
            } else if (role == QLatin1String("bitlocker")) {
                cls = QStringLiteral("win");
                name = tr("Windows (BitLocker)");
                detail = tr("Locked with BitLocker");
                why = tr("BitLocker keeps this part locked. Turn BitLocker off in Windows to change it.");
            } else if (role == QLatin1String("ntfs")) {
                cls = QStringLiteral("win");
                name = !fsLabel.isEmpty() ? fsLabel : !label.isEmpty() ? label : tr("Windows data");
                detail = tr("A Windows part (NTFS)");
            } else if (role == QLatin1String("place")) {
                const bool mine = p.value(QLatin1String("placeKind")).toString() == QLatin1String("zirah");
                cls = mine ? QStringLiteral("new") : QStringLiteral("plain");
                name = p.value(QLatin1String("placeName")).toString();
                detail = mine ? tr("Encrypted · opens with Your files") : tr("Shared with Windows and Macs");
                fsText = mine ? tr("Encrypted · ext4") : QStringLiteral("exFAT");
            } else if (role == QLatin1String("zirah-swap")) {
                // Zirah's own (Install Zirah made it): Disks can change its size or remove it
                cls = QStringLiteral("swap");
                name = tr("Swap");
                detail = running ? tr("Encrypted with a new key at every start") : tr("Off this time");
                fsText = running ? tr("%1 in use").arg(size(std::max(0.0, used))) : QString();
                why = running ? QString() : swapOff;
            } else if (role == QLatin1String("swap")) {
                cls = QStringLiteral("other");
                name = tr("Swap");
                detail = tr("Room for memory that overflows");
                why = tr("Linux uses it as extra memory right now.");
            } else if (role == QLatin1String("data")) {
                const bool everywhere = fs == QLatin1String("exfat") || fs == QLatin1String("vfat");
                const bool luks = fs == QLatin1String("crypto_LUKS");
                cls = everywhere ? QStringLiteral("plain") : luks ? QStringLiteral("new") : QStringLiteral("other");
                name = !fsLabel.isEmpty() ? fsLabel : !label.isEmpty() ? label : tr("%1 part").arg(fsWords(fs));
                detail = everywhere ? tr("A place for files that works everywhere")
                       : luks ? (removable ? tr("Locked with a password · Linux only") : tr("Encrypted place for files"))
                              : tr("A place for files (%1)").arg(fsWords(fs));
            } else {
                cls = QStringLiteral("other");
                name = !label.isEmpty() ? label : tr("Unknown part");
                detail = tr("Nothing Zirah can read");
            }
            if (locked && why.isEmpty()) why = tr("Zirah is using it now.");
            QVariantMap m{{"key", p.value(QLatin1String("path")).toString()}, {"kind", "part"}, {"role", role}, {"cls", cls}, {"name", name},
                          {"detail", detail}, {"why", why}, {"locked", locked}, {"size", partSize}, {"used", used},
                          {"fsText", fsText}, {"fs", fs}, {"path", p.value(QLatin1String("path")).toString()}, {"mounts", mounts},
                          {"running", running}, {"slot", slot}, {"version", version}, {"start", start}, {"number", p.value(QLatin1String("number")).toInt()},
                          {"placeKind", p.value(QLatin1String("placeKind")).toString()}};
            segs << Seg{start, m};
        }
        for (const QJsonValue &v : d.value(QLatin1String("gaps")).toArray()) {
            const QJsonObject g = v.toObject();
            const double start = g.value(QLatin1String("start")).toDouble(), gapSize = g.value(QLatin1String("size")).toDouble();
            const bool afterFiles = filesEnd >= 0 && start - filesEnd < 4 * kMiB;
            if (afterFiles) roomAfterFiles = gapSize;
            QString detail = afterFiles ? tr("Right after Your files") : anyPart ? tr("Not used") : tr("No parts yet");
            if (afterFiles && d.value(QLatin1String("misplaced")).toBool()) detail = tr("Left over from the copy onto this disk");
            segs << Seg{start, QVariantMap{{"key", QStringLiteral("gap:%1").arg(qint64(start))}, {"kind", "gap"}, {"role", "gap"}, {"cls", "free"},
                                           {"name", tr("Empty")}, {"detail", detail}, {"why", QString()}, {"locked", false}, {"size", gapSize},
                                           {"used", -1.0}, {"start", start}, {"afterFiles", afterFiles}, {"path", QString()}, {"mounts", QStringList()}}};
        }
        std::stable_sort(segs.begin(), segs.end(), [](const Seg &a, const Seg &b) { return a.start < b.start; });
        QVariantList segments;
        double freeAll = 0;
        QStringList openAt;
        for (const Seg &s : segs) {
            segments << s.m;
            if (s.m.value("kind") == QLatin1String("gap")) freeAll += s.m.value("size").toDouble();
            for (const QString &m : s.m.value("mounts").toStringList())
                if (m == QLatin1String("/") || m.startsWith(QLatin1String("/media/")) || m.startsWith(QLatin1String("/run/media/"))) openAt << m;
        }
        // Only "/" for this computer's disk (the Space tab looks at the home folder)
        if (system) openAt = {QStringLiteral("/")};

        // The sidebar's line and tag
        QString sub, tagKind, tagText;
        if (system) {
            sub = filesFree >= 0 ? tr("%1 free in Your files").arg(size(filesFree)) : QString();
            if (roomAfterFiles >= kGB) sub += (sub.isEmpty() ? QString() : QStringLiteral(" · ")) + tr("%1 unused").arg(size(roomAfterFiles));
            if (roomAfterFiles >= kGB) { tagKind = QStringLiteral("new"); tagText = tr("Room to grow"); }
            else if (hasWindows) { tagKind = QStringLiteral("lk"); tagText = tr("Zirah and Windows"); }
        } else if (stick) {
            sub = tr("Repair starts from here");
        } else if (!anyPart) {
            sub = model.isEmpty() ? tr("Nothing on it") : tr("%1 · nothing on it").arg(model);
            if (!removable) { tagKind = QStringLiteral("new"); tagText = tr("Not set up"); }
        } else {
            double freeIn = 0;
            bool known = false;
            for (const Seg &s : segs)
                if (s.m.value("kind") == QLatin1String("part") && s.m.value("used").toDouble() >= 0 && !s.m.value("locked").toBool()) {
                    freeIn += s.m.value("size").toDouble() - s.m.value("used").toDouble();
                    known = true;
                }
            // Another Zirah (installed here before, or on a disk moved over): locked, said so
            bool zirahHere = false;
            for (const Seg &s : segs)
                if (s.m.value("role") == QLatin1String("zirah")) zirahHere = true;
            sub = known ? tr("%1 free").arg(size(freeIn)) : zirahHere ? tr("Another Zirah, locked") : tr("%1 parts").arg(parts.size());
            if (removable) sub += QStringLiteral(" · ") + tr("Removable");
            if (hasWindows || zirahHere) {
                tagKind = QStringLiteral("lk");
                tagText = hasWindows && zirahHere ? tr("Zirah and Windows") : hasWindows ? tr("Windows") : tr("Zirah");
            }
        }

        // Windows: can it give room, and if not, why not
        QVariantMap windows;
        if (hasWindows) {
            const double wsize = win.value(QLatin1String("size")).toDouble(), keep = win.value(QLatin1String("minKeep")).toDouble();
            QString whyNot;
            if (win.value(QLatin1String("bitlocker")).toBool()) whyNot = tr("BitLocker is on: turn it off in Windows first.");
            else if (win.value(QLatin1String("hibernated")).toBool())
                whyNot = tr("Windows didn’t shut down fully. Start Windows, then hold Shift while you choose Shut down.");
            else if (!win.value(QLatin1String("readable")).toBool()) whyNot = tr("Windows’ part couldn’t be read.");
            else if (!win.value(QLatin1String("tools")).toBool()) whyNot = tr("ntfsresize isn’t on this system (Debian package ntfs-3g).");
            else if (keep + kGB > wsize) whyNot = tr("Windows has no room to give.");
            windows = QVariantMap{{"part", windowsPart.isEmpty() ? win.value(QLatin1String("partition")).toString() : windowsPart},
                                  {"version", win.value(QLatin1String("version")).toString()}, {"size", wsize},
                                  {"used", win.value(QLatin1String("used")).toDouble()}, {"minKeep", keep}, {"canShrink", whyNot.isEmpty()},
                                  {"whyNot", whyNot}, {"fastStartup", win.value(QLatin1String("fastStartup")).toBool()}};
        }
        const QVariantMap h = health.value(path);
        out << QVariantMap{{"path", path}, {"name", d.value(QLatin1String("name")).toString()}, {"title", title}, {"model", model}, {"line", line},
                           {"glyph", glyph}, {"size", total}, {"sizeText", size(total)}, {"system", system}, {"removable", removable}, {"stick", stick},
                           {"zirah", d.value(QLatin1String("zirah")).toBool()}, {"pttype", d.value(QLatin1String("pttype")).toString()},
                           {"empty", !anyPart}, {"backup", d.value(QLatin1String("backup")).toBool()}, {"misplaced", d.value(QLatin1String("misplaced")).toBool()},
                           {"segments", segments}, {"freeBytes", freeAll}, {"roomAfterFiles", roomAfterFiles}, {"windows", windows},
                           {"sub", sub}, {"tagKind", tagKind}, {"tagText", tagText}, {"openAt", openAt},
                           {"health", h.value(QStringLiteral("pill")).toString()}, {"healthTone", h.value(QStringLiteral("tone")).toString()},
                           {"rootEncrypted", rootEncrypted}, {"rootFs", rootFs},
                           {"canErase", !system}};
    }
    m_disks = out;
    m_looked = true;
    m_lookedAt = QLocale().toString(QTime::currentTime(), QLocale::ShortFormat);
    emit disksChanged();
}

// ---- changes ----

QVariantMap PartsModel::job() const
{
    if (m_kind.isEmpty()) return {};
    return QVariantMap{{"kind", m_kind}, {"title", titleFor(m_kind)}, {"stage", m_stage}, {"pct", m_pct}, {"message", m_message},
                       {"running", m_running}, {"done", m_done}, {"error", m_error}, {"disk", m_disk},
                       {"started", QLocale().toString(m_started.time(), QLocale::ShortFormat)},
                       {"elapsed", m_started.isValid() ? m_started.secsTo(QDateTime::currentDateTime()) : 0},
                       {"steps", stepsFor(m_kind)}, {"result", m_result}};
}

void PartsModel::startJob(const QString &kind, const QStringList &args, const QByteArray &input)
{
    if (m_running) return;
    m_kind = kind;
    m_running = true;
    m_done = false;
    m_error.clear();
    m_result.clear();
    m_stage = stepsFor(kind).value(0).toMap().value("id").toString();
    m_pct = 0;
    m_message = tr("Waiting for your password");
    m_started = QDateTime::currentDateTime();
    m_buffer.clear();
    emit jobChanged();
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_proc, &QProcess::readyReadStandardOutput, this, &PartsModel::readJob);
    connect(m_proc, &QProcess::finished, this, [this](int code) { jobDone(code); });
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) jobDone(127); });
    if (!devHelper().isEmpty()) {
        m_proc->start(devHelper(), args);
    } else {
        // Kept awake, and the computer doesn't sleep or shut down halfway
        m_proc->start(QStringLiteral("systemd-inhibit"),
                      QStringList{QStringLiteral("--what=sleep:shutdown:idle:handle-lid-switch"), QStringLiteral("--who=Disks"),
                                  QStringLiteral("--why=") + titleFor(kind), QStringLiteral("--mode=block"), QStringLiteral("pkexec"), kHelper} + args);
    }
    if (!input.isEmpty()) m_proc->write(input);
    m_proc->closeWriteChannel();
}

void PartsModel::readJob()
{
    if (!m_proc) return;
    m_buffer += m_proc->readAllStandardOutput();
    int nl;
    bool changed = false;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(nl);
        m_buffer.remove(0, nl + 1);
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        if (o.isEmpty()) continue;
        if (o.contains(QLatin1String("error"))) m_error = o.value(QLatin1String("error")).toString();
        else if (o.value(QLatin1String("ok")).toBool()) { m_done = true; m_result = o.toVariantMap(); m_pct = 100; }
        else if (o.contains(QLatin1String("stage"))) {
            const QString stage = o.value(QLatin1String("stage")).toString();
            if (stage != QLatin1String("done")) m_stage = stage;
            m_pct = o.value(QLatin1String("pct")).toInt();
            m_message = o.value(QLatin1String("message")).toString();
        }
        changed = true;
    }
    if (changed) emit jobChanged();
}

void PartsModel::jobDone(int exitCode)
{
    if (m_proc) {
        readJob();
        m_proc->deleteLater();
        m_proc = nullptr;
    }
    if (!m_done && m_error.isEmpty())
        m_error = exitCode == 126 || exitCode == 127 ? tr("Nothing was changed: an administrator’s password wasn’t given.") : tr("The helper stopped without saying why.");
    finishJob(m_error, m_result);
}

void PartsModel::finishJob(const QString &error, const QVariantMap &result)
{
    m_running = false;
    m_error = error;
    m_done = error.isEmpty();
    m_result = result;
    if (m_done) m_pct = 100;
    emit jobChanged();
    if (m_done && m_kind == QLatin1String("restart-to-stick")) {
        QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot"), QStringLiteral("--no-wall")});
        return;
    }
    look();
}

void PartsModel::clearJob()
{
    if (m_running) return;
    m_kind.clear();
    m_error.clear();
    m_done = false;
    emit jobChanged();
}

void PartsModel::shrinkWindows(const QString &disk, const QString &part, double bytes)
{
    m_disk = disk;
    startJob(QStringLiteral("shrink-windows"), {QStringLiteral("shrink-windows"), disk, part, QString::number(qint64(bytes) / kMiB * kMiB)});
}

void PartsModel::makePlace(const QString &disk, double start, double bytes, const QString &kind, const QString &name)
{
    m_disk = disk;
    startJob(QStringLiteral("make-place"),
             {QStringLiteral("make-place"), disk, QString::number(qint64(start)), QString::number(qint64(bytes)), kind, name.simplified()});
}

void PartsModel::setUp(const QString &disk, const QString &kind, const QString &name, double firstBytes, const QString &name2)
{
    m_disk = disk;
    QStringList args{QStringLiteral("set-up"), disk, kind, name.simplified()};
    // In bytes as the slider has them (whole GB): the helper rounds up to whole MiB
    if (!name2.trimmed().isEmpty()) args << QString::number(qint64(firstBytes)) << name2.simplified();
    startJob(QStringLiteral("set-up"), args);
}

void PartsModel::erase(const QString &disk, const QString &kind, const QString &name, const QString &password)
{
    m_disk = disk;
    bool removable = false;
    for (const QVariant &v : std::as_const(m_disks))
        if (v.toMap().value("path").toString() == disk) removable = v.toMap().value("removable").toBool();
    if (removable) { eraseRemovable(disk, kind, name.simplified(), password); return; }
    startJob(QStringLiteral("erase"), {QStringLiteral("erase"), disk, kind, name.simplified()});
}

void PartsModel::growFiles()
{
    for (const QVariant &v : std::as_const(m_disks))
        if (v.toMap().value("system").toBool()) m_disk = v.toMap().value("path").toString();
    startJob(QStringLiteral("grow-files"), {QStringLiteral("grow-files")});
}

// Zirah's own swap part made `bytes` big (whole GB), or removed (0)
void PartsModel::swapSize(double bytes)
{
    for (const QVariant &v : std::as_const(m_disks))
        if (v.toMap().value("system").toBool()) m_disk = v.toMap().value("path").toString();
    startJob(bytes > 0 ? QStringLiteral("swap-size") : QStringLiteral("swap-remove"),
             {QStringLiteral("swap-size"), QString::number(qint64(std::max(0.0, bytes)))});
}

void PartsModel::restartToStick(const QString &disk)
{
    m_disk = disk;
    startJob(QStringLiteral("restart-to-stick"), {QStringLiteral("restart-to-stick"), disk});
}

// ---- a drive you plugged in: erased through udisks2, as Files formats it ----

void PartsModel::eraseRemovable(const QString &disk, const QString &kind, const QString &name, const QString &password)
{
    if (m_running) return;
    m_kind = QStringLiteral("erase-drive");
    m_running = true;
    m_done = false;
    m_error.clear();
    m_result.clear();
    m_stage = QStringLiteral("close");
    m_pct = 3;
    m_message = tr("Closing what’s open on it");
    m_started = QDateTime::currentDateTime();
    emit jobChanged();
    if (kind == QLatin1String("password") && password.size() < 8) { finishJob(tr("Use a password of at least 8 characters.")); return; }

    auto call = [this](const QString &object, const QString &interface, const QString &method, const QVariantList &args,
                       std::function<void(const QDBusMessage &)> then, int timeout = 120000) {
        QDBusMessage m = QDBusMessage::createMethodCall(kUd, object, interface, method);
        m.setArguments(args);
        m.setInteractiveAuthorizationAllowed(true);   // Zirah's password prompt answers if polkit asks
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, timeout), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [w, then] { w->deleteLater(); then(w->reply()); });
    };
    // Everything udisks2 knows, to find the drive's parts and what's open on them
    call(QStringLiteral("/org/freedesktop/UDisks2"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects"), {},
         [=, this](const QDBusMessage &reply) {
             if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) { finishJob(tr("udisks2 isn’t answering.")); return; }
             Objects objects;
             reply.arguments().at(0).value<QDBusArgument>() >> objects;
             QString whole, drive;
             for (auto it = objects.cbegin(); it != objects.cend(); ++it)
                 if (it.value().contains(kBlock) && bytesText(it.value().value(kBlock).value("Device")) == disk) {
                     whole = it.key().path();
                     drive = it.value().value(kBlock).value("Drive").value<QDBusObjectPath>().path();
                 }
             if (whole.isEmpty() || drive.isEmpty() || drive == QLatin1String("/")) { finishJob(tr("That drive isn’t plugged in any more.")); return; }
             qint64 size = 0;
             QStringList mounted, unlocked;
             for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
                 const Interfaces &ifs = it.value();
                 if (!ifs.contains(kBlock)) continue;
                 QString owner = ifs.value(kBlock).value("Drive").value<QDBusObjectPath>().path();
                 const QString backing = ifs.value(kBlock).value("CryptoBackingDevice").value<QDBusObjectPath>().path();
                 // An unlocked side belongs to the drive its locked part is on
                 if ((owner.isEmpty() || owner == QLatin1String("/")) && !backing.isEmpty() && backing != QLatin1String("/"))
                     owner = objects.value(QDBusObjectPath(backing)).value(kBlock).value("Drive").value<QDBusObjectPath>().path();
                 if (owner != drive) continue;
                 if (it.key().path() == whole) size = ifs.value(kBlock).value("Size").toLongLong();
                 if (ifs.contains(kFs) && !byteLists(ifs.value(kFs).value("MountPoints")).isEmpty()) mounted << it.key().path();
                 if (ifs.contains(kCrypt)) {
                     const QString clear = ifs.value(kCrypt).value("CleartextDevice").value<QDBusObjectPath>().path();
                     if (!clear.isEmpty() && clear != QLatin1String("/")) unlocked << it.key().path();
                 }
             }
             if (size < 16 * kMiB) { finishJob(tr("That drive is too small to erase into a place for files.")); return; }
             // One after another: close, lock, then a new table and the place
             auto steps = std::make_shared<QList<std::function<void(std::function<void()>)>>>();
             for (const QString &o : mounted)
                 steps->append([=, this](std::function<void()> next) {
                     call(o, kFs, QStringLiteral("Unmount"), {QVariantMap{}}, [=, this](const QDBusMessage &r) {
                         if (r.type() == QDBusMessage::ErrorMessage && !r.errorName().endsWith(QLatin1String("NotMounted"))) {
                             finishJob(r.errorName().endsWith(QLatin1String("DeviceBusy")) ? tr("An app is still using the drive. Close it, then try again.")
                                                                                            : tr("The drive couldn’t be closed: %1").arg(udWhy(r)));
                             return;
                         }
                         next();
                     });
                 });
             for (const QString &o : unlocked)
                 steps->append([=](std::function<void()> next) { call(o, kCrypt, QStringLiteral("Lock"), {QVariantMap{}}, [next](const QDBusMessage &) { next(); }); });
             steps->append([=, this](std::function<void()> next) {
                 m_stage = QStringLiteral("erase");
                 m_pct = 25;
                 m_message = tr("Erasing");
                 emit jobChanged();
                 // GPT: Windows, Macs and Linux all read it, at any size
                 call(whole, kBlock, QStringLiteral("Format"), {QStringLiteral("gpt"), QVariantMap{}}, [=, this](const QDBusMessage &r) {
                     if (r.type() == QDBusMessage::ErrorMessage) { finishJob(tr("The drive couldn’t be erased: %1").arg(udWhy(r))); return; }
                     next();
                 }, 10 * 60 * 1000);
             });
             steps->append([=, this](std::function<void()>) {
                 m_stage = QStringLiteral("format");
                 m_pct = 55;
                 m_message = tr("Making its file system");
                 emit jobChanged();
                 const bool locked = kind == QLatin1String("password");
                 const QString type = locked ? QStringLiteral("ext4") : QStringLiteral("exfat");
                 QVariantMap fsOptions{{"label", locked ? QString::fromUtf8(name.toUtf8().left(16)) : name.left(15)}};
                 if (locked) {
                     fsOptions.insert("take-ownership", true);
                     fsOptions.insert("encrypt.passphrase", password);
                     fsOptions.insert("encrypt.type", "luks2");
                 }
                 const quint64 partSize = quint64((size - 2 * kMiB) / kMiB * kMiB);
                 const QVariantList args{QVariant::fromValue<quint64>(kMiB), QVariant::fromValue<quint64>(partSize),
                                         locked ? QStringLiteral("0fc63daf-8483-4772-8e79-3d69d8477de4") : QStringLiteral("ebd0a0a2-b9e5-4433-87c0-68b6b72699c7"),
                                         name.left(36), QVariantMap{}, type, fsOptions};
                 call(whole, kTable, QStringLiteral("CreatePartitionAndFormat"), args, [=, this](const QDBusMessage &r) {
                     if (r.type() == QDBusMessage::ErrorMessage || r.arguments().isEmpty()) {
                         finishJob(tr("The drive was erased, but its new place couldn’t be made: %1").arg(udWhy(r)));
                         return;
                     }
                     m_stage = QStringLiteral("open");
                     m_pct = 90;
                     m_message = tr("Opening it in Files");
                     emit jobChanged();
                     const QString part = r.arguments().at(0).value<QDBusObjectPath>().path();
                     auto mountIt = [=, this](const QString &fsObject) {
                         call(fsObject, kFs, QStringLiteral("Mount"), {QVariantMap{}}, [=, this](const QDBusMessage &m) {
                             m_message = m.arguments().isEmpty() ? tr("“%1” is ready; Files opens it when you click it there").arg(name.left(36))
                                                                 : tr("“%1” is ready").arg(name.left(36));
                             finishJob({}, QVariantMap{{"path", m.arguments().isEmpty() ? QString() : m.arguments().at(0).toString()}});
                         });
                     };
                     if (!locked) { mountIt(part); return; }
                     call(part, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"), {kCrypt, QStringLiteral("CleartextDevice")},
                          [=, this](const QDBusMessage &g) {
                              const QString clear = g.arguments().isEmpty() ? QString()
                                                                            : g.arguments().at(0).value<QDBusVariant>().variant().value<QDBusObjectPath>().path();
                              if (!clear.isEmpty() && clear != QLatin1String("/")) { mountIt(clear); return; }
                              call(part, kCrypt, QStringLiteral("Unlock"), {password, QVariantMap{}}, [=, this](const QDBusMessage &u) {
                                  if (u.type() == QDBusMessage::ErrorMessage || u.arguments().isEmpty()) { finishJob({}); return; }
                                  mountIt(u.arguments().at(0).value<QDBusObjectPath>().path());
                              }, 60000);
                          });
                 }, 10 * 60 * 1000);
             });
             // Each step's "next" holds the runner, so it lives while a call is out
             auto run = std::make_shared<std::function<void(int)>>();
             std::weak_ptr<std::function<void(int)>> weak = run;
             *run = [steps, weak](int i) {
                 auto self = weak.lock();
                 if (!self || i >= steps->size()) return;
                 steps->at(i)([self, i] { (*self)(i + 1); });
             };
             (*run)(0);
         });
}

// ---- small things ----

void PartsModel::openReadOnly(const QString &part)
{
    const QString name = QFileInfo(part).fileName();
    QString object = QStringLiteral("/org/freedesktop/UDisks2/block_devices/");
    for (const QChar c : name) object += c.isLetterOrNumber() && c.unicode() < 128 ? QString(c) : QStringLiteral("_%1").arg(c.unicode(), 2, 16, QLatin1Char('0'));
    QDBusMessage m = QDBusMessage::createMethodCall(kUd, object, kFs, QStringLiteral("Mount"));
    m.setArguments({QVariantMap{{"options", QStringLiteral("ro")}}});
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 60000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
            const QString at = r.arguments().at(0).toString();
            QProcess::startDetached(QStringLiteral("zirah-files"), {at});
            emit opened(at, {});
            look();
        } else {
            emit opened({}, tr("It couldn’t be opened: %1").arg(udWhy(r)));
        }
    });
}

void PartsModel::openSecurity() const
{
    QProcess::startDetached(QStringLiteral("zirah-control-panel"), {QStringLiteral("--page"), QStringLiteral("security")});
}
void PartsModel::backUpNow() const { diskhealth::backUpNow(); }
bool PartsModel::backupSetUp() const { return diskhealth::backupSetUp(); }
