// Files' drives: what's plugged in, from the mounted file systems (their
// free space) and from udisks2 (drives that aren't open yet, blank ones, and
// which drive each one is on); opening, ejecting and formatting them through
// udisks2 on the system bus, so polkit decides who may (Ferrix's own password
// prompt answers when it asks; a stick you plugged in needs no password).
//
// ext4 drives aren't mounted by themselves: e2fsprogs' udev rule
// (64-ext4.rules) asks udisks2 not to, because a crafted ext4 file system
// can attack the kernel. So they're listed here as "closed", and a click
// opens them.
#include "../diskhealth/healthwords.h"
#include "fileops.h"
#include "folder.h"
#include "netmounts.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStorageInfo>
#include <algorithm>
#include <cmath>
#include <memory>

namespace
{
const QString kUd = QStringLiteral("org.freedesktop.UDisks2");
const QString kBlock = QStringLiteral("org.freedesktop.UDisks2.Block");
const QString kFs = QStringLiteral("org.freedesktop.UDisks2.Filesystem");
const QString kPart = QStringLiteral("org.freedesktop.UDisks2.Partition");
const QString kTable = QStringLiteral("org.freedesktop.UDisks2.PartitionTable");
const QString kDrive = QStringLiteral("org.freedesktop.UDisks2.Drive");
const QString kCrypt = QStringLiteral("org.freedesktop.UDisks2.Encrypted");
constexpr qint64 kMiB = 1 << 20;

using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

QString tr(const char *text)
{
    return QCoreApplication::translate("FileOps", text);
}

/** udisks2 sends paths as bytes with a closing NUL */
QString bytesText(const QVariant &v)
{
    QByteArray b = v.toByteArray();
    while (b.endsWith('\0')) b.chop(1);
    return QString::fromUtf8(b);
}

/** ...and lists of them (a file system's mount points) */
QStringList byteLists(const QVariant &v)
{
    QList<QByteArray> list;
    if (v.userType() == qMetaTypeId<QDBusArgument>()) v.value<QDBusArgument>() >> list;
    QStringList out;
    for (QByteArray b : std::as_const(list)) {
        while (b.endsWith('\0')) b.chop(1);
        out << QString::fromUtf8(b);
    }
    return out;
}

/** What people call a file system */
QString fsName(const QString &type)
{
    if (type == QLatin1String("vfat")) return QStringLiteral("FAT");
    if (type == QLatin1String("exfat")) return QStringLiteral("exFAT");
    if (type == QLatin1String("ntfs")) return QStringLiteral("NTFS");
    if (type == QLatin1String("btrfs")) return QStringLiteral("Btrfs");
    if (type == QLatin1String("xfs")) return QStringLiteral("XFS");
    if (type == QLatin1String("iso9660") || type == QLatin1String("udf")) return tr("Disc image");
    return type;
}

/** Why udisks2 said no, in words for the person */
QString why(const QDBusMessage &reply)
{
    const QString name = reply.errorName();
    if (name.endsWith(QLatin1String("Dismissed"))) return tr("the password wasn’t given.");
    if (name.contains(QLatin1String("NotAuthorized"))) return tr("you weren’t allowed to.");
    if (name.endsWith(QLatin1String("Cancelled"))) return tr("it was cancelled.");
    if (name.endsWith(QLatin1String("DeviceBusy"))) return tr("an app is still using it.");
    if (name == QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown")) return tr("udisks isn’t installed.");
    if (name == QLatin1String("org.freedesktop.DBus.Error.NoReply")) return tr("it took too long.");
    QString text = reply.errorMessage().simplified();
    // "Error mounting /dev/sda at …: wrong fs type" → what comes after the device
    const int colon = text.lastIndexOf(QLatin1String(": "));
    if (colon > 0 && colon < text.size() - 2) text = text.mid(colon + 2);
    return text.isEmpty() ? tr("something went wrong.") : text;
}
}

void FileOps::healthDetails(const QString &key) const { diskhealth::openDetails(key); }

void FileOps::udisksChanged()
{
    m_udSoon.start();
}

void FileOps::pollDrives()
{
    rebuildDrives();
    refreshUdisks();
}

void FileOps::refreshUdisks()
{
    if (m_udAsking) { m_udSoon.start(); return; }
    m_udAsking = true;
    const QDBusMessage m = QDBusMessage::createMethodCall(kUd, QStringLiteral("/org/freedesktop/UDisks2"),
                                                          QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                                          QStringLiteral("GetManagedObjects"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        m_udAsking = false;
        const QDBusMessage reply = w->reply();
        QList<UdBlock> blocks;
        QHash<QString, UdDrive> drives;
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            Objects objects;
            reply.arguments().at(0).value<QDBusArgument>() >> objects;
            for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
                const QString path = it.key().path();
                const Interfaces &ifs = it.value();
                if (ifs.contains(kDrive)) {
                    const QVariantMap d = ifs.value(kDrive);
                    UdDrive drive;
                    drive.object = path;
                    drive.vendor = d.value("Vendor").toString().simplified();
                    drive.model = d.value("Model").toString().simplified();
                    drive.size = d.value("Size").toLongLong();
                    drive.media = d.value("MediaAvailable", true).toBool();
                    drives.insert(path, drive);
                }
                if (!ifs.contains(kBlock)) continue;
                const QVariantMap b = ifs.value(kBlock);
                UdBlock block;
                block.object = path;
                block.device = bytesText(b.value("Device"));
                block.drive = b.value("Drive").value<QDBusObjectPath>().path();
                block.label = b.value("IdLabel").toString();
                block.fsType = b.value("IdType").toString();
                block.usage = b.value("IdUsage").toString();
                block.size = b.value("Size").toLongLong();
                block.system = b.value("HintSystem").toBool();
                block.ignore = b.value("HintIgnore").toBool();
                block.autoMount = b.value("HintAuto").toBool();
                block.partition = ifs.contains(kPart);
                if (block.partition) block.table = ifs.value(kPart).value("Table").value<QDBusObjectPath>().path();
                block.hasTable = ifs.contains(kTable);
                block.hasFs = ifs.contains(kFs);
                if (block.hasFs) block.mounts = byteLists(ifs.value(kFs).value("MountPoints"));
                if (block.drive == QLatin1String("/")) block.drive.clear();
                block.backing = b.value("CryptoBackingDevice").value<QDBusObjectPath>().path();
                if (block.backing == QLatin1String("/")) block.backing.clear();
                if (ifs.contains(kCrypt)) {
                    block.encrypted = true;
                    block.cleartext = ifs.value(kCrypt).value("CleartextDevice").value<QDBusObjectPath>().path();
                    if (block.cleartext == QLatin1String("/")) block.cleartext.clear();
                }
                blocks << block;
            }
            // An unlocked drive's file system belongs to the drive its locked part is on
            for (UdBlock &b : blocks) {
                if (b.backing.isEmpty() || !b.drive.isEmpty()) continue;
                for (const UdBlock &o : std::as_const(blocks))
                    // (udisks2 calls every unlocked side a system device; it's as much the
                    // system's as the drive it's on)
                    if (o.object == b.backing) { b.drive = o.drive; b.system = o.system; b.ignore = o.ignore; b.autoMount = o.autoMount; b.encrypted = true; }
            }
        }
        m_blocks = blocks;
        m_udDrives = drives;
        rebuildDrives();
    });
}

QString FileOps::wholeDiskOf(const QString &drive) const
{
    if (drive.isEmpty()) return {};
    for (const UdBlock &b : m_blocks)
        if (b.drive == drive && !b.partition) return b.object;
    return {};
}

QVariantMap FileOps::findDrive(const QString &key) const
{
    for (const QVariant &d : m_drives) {
        const QVariantMap m = d.toMap();
        if (m.value("key").toString() == key) return m;
    }
    return {};
}

void FileOps::rebuildDrives()
{
    const QString user = qEnvironmentVariable("USER");
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QSet<QString> listed;   // drives with a row
    // Each disk's health, as Ferrix's disk watcher found it: only what needs care is shown
    QHash<QString, QVariantMap> care;
    QVariantMap systemCare;
    for (const QVariant &v : diskhealth::drives()) {
        const QVariantMap h = v.toMap();
        const QString tone = h.value("tone").toString();
        if (tone != QLatin1String("warn") && tone != QLatin1String("bad")) continue;
        const QVariantMap c{{"health", tone}, {"healthText", h.value("pill")}, {"healthKey", h.value("key")}};
        care.insert(h.value("path").toString(), c);
        if (h.value("system").toBool()) systemCare = c;
    }

    auto blockAt = [this](const QString &device) -> const UdBlock * {
        const QString real = QFileInfo(device).canonicalFilePath();
        for (const UdBlock &b : m_blocks)
            if (b.device == device || (!real.isEmpty() && b.device == real)) return &b;
        return nullptr;
    };
    // "SanDisk Ultra · 32 GB": the drive a row is on
    auto driveText = [this](const QString &drive) {
        const UdDrive d = m_udDrives.value(drive);
        QString name = d.model.startsWith(d.vendor) ? d.model : (d.vendor + " " + d.model).simplified();
        QStringList parts;
        if (!name.isEmpty()) parts << name;
        if (d.size > 0) parts << FolderModel::sizeText(d.size);
        return parts.join(" · ");
    };
    // What every row says about its drive: which one, its other parts (what
    // formatting it erases too), whether it can be formatted, what's going on
    auto addDrive = [&](QVariantMap &m, const UdBlock *b) {
        const QString drive = b ? b->drive : QString();
        QStringList others;
        if (b) {
            for (const UdBlock &o : std::as_const(m_blocks))
                if (o.drive == drive && o.object != b->object && o.usage == QLatin1String("filesystem"))
                    others << (o.label.isEmpty() ? tr("a %1 part").arg(FolderModel::sizeText(o.size)) : "“" + o.label + "”");
        }
        const QString busy = m_driveBusy.value(drive);
        m.insert("drive", drive);
        m.insert("driveText", drive.isEmpty() ? QString() : driveText(drive));
        m.insert("others", others);
        m.insert("busy", busy);
        m.insert("canFormat", b && !b->system && !wholeDiskOf(drive).isEmpty() && busy.isEmpty());
        m.insert("encrypted", b && b->encrypted);
        const QVariantMap needs = care.value(drive);
        for (auto it = needs.cbegin(); it != needs.cend(); ++it) m.insert(it.key(), it.value());
        if (!drive.isEmpty()) listed.insert(drive);
    };

    QVariantList list;
    // Open: mounted for you under /media/NAME
    const QStringList places = user.isEmpty() ? QStringList() : netmounts::below(netmounts::table(), {"/media/" + user, "/run/media/" + user});
    for (const QString &root : places) {
        const QStorageInfo v(root);
        if (!v.isValid() || !v.isReady() || v.rootPath() != root) continue;
        const qint64 total = v.bytesTotal(), free = qRound64(double(v.bytesAvailable()) / 1e7) * 10'000'000;
        const QString name = v.displayName().isEmpty() || v.displayName() == root ? QFileInfo(root).fileName() : v.displayName();
        const UdBlock *b = blockAt(QString::fromUtf8(v.device()));
        QVariantMap m{{"key", root}, {"state", "open"}, {"name", name}, {"path", root}, {"device", QString::fromUtf8(v.device())},
                      {"total", double(total)}, {"free", double(free)},
                      {"freeText", FolderModel::sizeText(free)}, {"totalText", FolderModel::sizeText(total)},
                      {"used", total > 0 ? std::round(double(total - v.bytesFree()) / double(total) * 1000) / 1000 : 0.0},
                      {"readOnly", v.isReadOnly()},
                      {"fsText", fsName(b ? b->fsType : QString::fromUtf8(v.fileSystemType()))},
                      {"label", b ? b->label : name}};
        addDrive(m, b);
        list << m;
    }
    // Closed: a file system on a drive you plugged in, not mounted (ext4, or
    // one you closed). One the desktop mounts by itself gets a moment first,
    // so it doesn't show up closed for an instant.
    QHash<QString, qint64> closedSince;
    for (const UdBlock &b : std::as_const(m_blocks)) {
        if (!b.hasFs || b.usage != QLatin1String("filesystem") || b.system || b.ignore || b.drive.isEmpty() || !b.mounts.isEmpty()) continue;
        if (b.autoMount && m_driveBusy.value(b.drive).isEmpty()) {
            const qint64 since = m_closedSince.value(b.object, now);
            closedSince.insert(b.object, since);
            if (now - since < 2500) { m_udSoon.start(); continue; }
        }
        const QString name = b.label.isEmpty() ? tr("%1 Drive").arg(FolderModel::sizeText(b.size)) : b.label;
        QVariantMap m{{"key", b.device}, {"state", "closed"}, {"name", name}, {"path", QString()}, {"device", b.device},
                      {"total", double(b.size)}, {"free", 0.0}, {"freeText", QString()}, {"totalText", FolderModel::sizeText(b.size)},
                      {"used", 0.0}, {"readOnly", false}, {"fsText", fsName(b.fsType)}, {"label", b.label}};
        addDrive(m, &b);
        list << m;
    }
    m_closedSince = closedSince;
    // Locked: protected with a password, not unlocked yet
    for (const UdBlock &b : std::as_const(m_blocks)) {
        if (!b.encrypted || b.usage != QLatin1String("crypto") || !b.cleartext.isEmpty() || b.system || b.ignore || b.drive.isEmpty()) continue;
        const QString name = b.label.isEmpty() ? tr("%1 Drive").arg(FolderModel::sizeText(b.size)) : b.label;
        QVariantMap m{{"key", b.device}, {"state", "locked"}, {"name", name}, {"path", QString()}, {"device", b.device},
                      {"total", double(b.size)}, {"free", 0.0}, {"freeText", QString()}, {"totalText", FolderModel::sizeText(b.size)},
                      {"used", 0.0}, {"readOnly", false}, {"fsText", QString()}, {"label", b.label}};
        addDrive(m, &b);
        list << m;
    }
    // Blank: a drive you plugged in with nothing at all on it, to format
    for (const UdBlock &b : std::as_const(m_blocks)) {
        if (b.partition || b.system || b.ignore || b.drive.isEmpty() || b.size <= 0 || listed.contains(b.drive)) continue;
        if (!m_udDrives.value(b.drive).media) continue;
        const bool anything = std::any_of(m_blocks.cbegin(), m_blocks.cend(), [&b](const UdBlock &o) {
            return o.drive == b.drive && !o.usage.isEmpty();
        });
        if (anything) continue;
        QVariantMap m{{"key", b.device}, {"state", "blank"}, {"name", tr("%1 Drive").arg(FolderModel::sizeText(b.size))},
                      {"path", QString()}, {"device", b.device}, {"total", double(b.size)}, {"free", 0.0}, {"freeText", QString()},
                      {"totalText", FolderModel::sizeText(b.size)}, {"used", 0.0}, {"readOnly", false}, {"fsText", QString()},
                      {"label", QString()}};
        addDrive(m, &b);
        list << m;
    }
    // A drive being formatted keeps its row while its parts come and go
    for (auto it = m_formatName.cbegin(); it != m_formatName.cend(); ++it) {
        if (listed.contains(it.key())) continue;
        list << QVariantMap{{"key", "format:" + it.key()}, {"state", "blank"}, {"name", it.value()}, {"path", QString()},
                            {"device", QString()}, {"total", 0.0}, {"free", 0.0}, {"freeText", QString()}, {"totalText", QString()},
                            {"used", 0.0}, {"readOnly", false}, {"fsText", QString()}, {"label", QString()}, {"drive", it.key()},
                            {"driveText", QString()}, {"others", QStringList()}, {"busy", "formatting"}, {"canFormat", false}};
    }
    std::stable_sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("name").toString().localeAwareCompare(b.toMap().value("name").toString()) < 0;
    });
    // Your home folder's disk, to the nearest 10 MB (so it doesn't flicker)
    QVariantMap disk = volumeOf(QDir::homePath());
    if (!disk.isEmpty()) disk.insert("used", std::round(disk.value("used").toDouble() * 1000) / 1000);
    if (!disk.isEmpty())
        for (auto it = systemCare.cbegin(); it != systemCare.cend(); ++it) disk.insert(it.key(), it.value());
    if (list == m_drives && disk == m_disk) return;
    m_drives = list;
    m_disk = disk;
    emit drivesChanged();
}

void FileOps::udCall(const QString &object, const QString &interface, const QString &method, const QVariantList &args,
                     std::function<void(const QDBusMessage &)> then, int timeout)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kUd, object, interface, method);
    m.setArguments(args);
    m.setInteractiveAuthorizationAllowed(true);   // Ferrix's password prompt answers if polkit asks
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, timeout), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, then] {
        w->deleteLater();
        then(w->reply());
    });
}

void FileOps::unmountAll(const QString &drive, const QString &name, std::function<void(const QString &)> then)
{
    QStringList objects;
    for (const UdBlock &b : std::as_const(m_blocks))
        if (b.drive == drive && b.hasFs && !b.mounts.isEmpty()) objects << b.object;
    // One after another; the first that can't be closed stops it
    auto step = std::make_shared<std::function<void(int)>>();
    std::weak_ptr<std::function<void(int)>> weak = step;
    *step = [this, objects, name, then, weak](int i) {
        if (i >= objects.size()) { then({}); return; }
        auto self = weak.lock();
        udCall(objects.at(i), kFs, QStringLiteral("Unmount"), {QVariantMap{}}, [self, i, name, then](const QDBusMessage &r) {
            if (r.type() == QDBusMessage::ErrorMessage && !r.errorName().endsWith(QLatin1String("NotMounted"))) {
                then(r.errorName().endsWith(QLatin1String("DeviceBusy")) ? tr("An app is still using “%1”. Close it, then try again.").arg(name)
                                                                         : tr("“%1” couldn’t be closed: %2").arg(name, why(r)));
                return;
            }
            (*self)(i + 1);
        });
    };
    (*step)(0);
}

void FileOps::lockAll(const QString &drive, std::function<void()> then)
{
    QStringList objects;
    for (const UdBlock &b : std::as_const(m_blocks))
        if (b.drive == drive && b.usage == QLatin1String("crypto") && !b.cleartext.isEmpty()) objects << b.object;
    auto step = std::make_shared<std::function<void(int)>>();
    std::weak_ptr<std::function<void(int)>> weak = step;
    *step = [this, objects, then, weak](int i) {
        if (i >= objects.size()) { then(); return; }
        auto self = weak.lock();
        udCall(objects.at(i), kCrypt, QStringLiteral("Lock"), {QVariantMap{}}, [self, i](const QDBusMessage &) { (*self)(i + 1); });
    };
    (*step)(0);
}

QString FileOps::unlockDrive(const QString &key, const QString &password)
{
    const QVariantMap d = findDrive(key);
    if (d.isEmpty()) return tr("That drive isn’t plugged in any more.");
    if (d.value("state") != QLatin1String("locked")) return openDrive(key);
    const QString drive = d.value("drive").toString(), name = d.value("name").toString();
    if (!m_driveBusy.value(drive).isEmpty()) return {};
    QString object;
    for (const UdBlock &b : std::as_const(m_blocks))
        if (b.device == key && b.encrypted) object = b.object;
    if (object.isEmpty()) return tr("“%1” can’t be unlocked.").arg(name);
    m_driveBusy.insert(drive, "opening");
    rebuildDrives();
    udCall(object, kCrypt, QStringLiteral("Unlock"), {password, QVariantMap{}}, [this, drive, key, name](const QDBusMessage &r) {
        if (r.type() == QDBusMessage::ErrorMessage || r.arguments().isEmpty()) {
            m_driveBusy.remove(drive);
            pollDrives();
            const QString m = r.errorMessage();
            const bool wrong = m.contains(QLatin1String("not permitted")) || m.contains(QLatin1String("No key")) || m.contains(QLatin1String("passphrase"), Qt::CaseInsensitive);
            emit driveOpened(key, {}, wrong ? tr("That isn’t the password for “%1”.").arg(name) : tr("“%1” couldn’t be unlocked: %2").arg(name, why(r)));
            return;
        }
        // Unlocked: its file system opens as any drive's does
        mountObject(r.arguments().at(0).value<QDBusObjectPath>().path(), [this, drive, key, name](const QString &path, const QString &error) {
            m_driveBusy.remove(drive);
            pollDrives();
            emit driveOpened(key, path, error.isEmpty() ? QString() : tr("“%1” is unlocked, but couldn’t be opened: %2").arg(name, error));
        });
    }, 60000);
    return {};
}

void FileOps::mountObject(const QString &object, std::function<void(const QString &, const QString &)> then)
{
    udCall(object, kFs, QStringLiteral("Mount"), {QVariantMap{}}, [this, object, then](const QDBusMessage &r) {
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) { then(r.arguments().at(0).toString(), {}); return; }
        if (!r.errorName().endsWith(QLatin1String("AlreadyMounted"))) { then({}, why(r)); return; }
        // The desktop got there first: where did it put it?
        udCall(object, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"), {kFs, QStringLiteral("MountPoints")},
               [then](const QDBusMessage &p) {
                   const QStringList mounts = p.arguments().isEmpty() ? QStringList()
                                                                       : byteLists(p.arguments().at(0).value<QDBusVariant>().variant());
                   then(mounts.value(0), mounts.isEmpty() ? tr("it closed again.") : QString());
               });
    });
}

QString FileOps::eject(const QString &key)
{
    const QVariantMap d = findDrive(key);
    if (d.isEmpty()) return tr("That isn’t a drive.");
    const QString drive = d.value("drive").toString(), name = d.value("name").toString(), path = d.value("path").toString();
    if (drive.isEmpty()) return tr("“%1” couldn’t be ejected: udisks isn’t answering.").arg(name);
    if (!m_driveBusy.value(drive).isEmpty()) return {};
    m_driveBusy.insert(drive, "ejecting");
    rebuildDrives();
    auto finish = [this, drive, key, path](const QString &message) {
        m_driveBusy.remove(drive);
        pollDrives();
        emit ejected(path.isEmpty() ? key : path, message);
    };
    // Every part of it closed, then the drive powered off so it can be pulled
    // out (a drive that can't be powered off is just safe to pull out)
    unmountAll(drive, name, [this, drive, name, finish](const QString &error) {
        if (!error.isEmpty()) { finish(error); return; }
        // A protected drive is locked again first
        lockAll(drive, [this, drive, name, finish] {
            udCall(drive, kDrive, QStringLiteral("PowerOff"), {QVariantMap{}},
                   [finish, name](const QDBusMessage &) { finish(tr("You can take out “%1” now.").arg(name)); });
        });
    });
    return {};
}

QString FileOps::openDrive(const QString &key)
{
    const QVariantMap d = findDrive(key);
    if (d.isEmpty()) return tr("That drive isn’t plugged in any more.");
    if (d.value("state") == QLatin1String("open")) { emit driveOpened(key, d.value("path").toString(), {}); return {}; }
    if (d.value("state") != QLatin1String("closed")) return {};
    const QString drive = d.value("drive").toString(), name = d.value("name").toString();
    if (!m_driveBusy.value(drive).isEmpty()) return {};
    QString object;
    for (const UdBlock &b : std::as_const(m_blocks))
        if (b.device == key && b.hasFs) object = b.object;
    if (object.isEmpty()) return tr("“%1” can’t be opened.").arg(name);
    m_driveBusy.insert(drive, "opening");
    rebuildDrives();
    mountObject(object, [this, drive, key, name](const QString &path, const QString &error) {
        m_driveBusy.remove(drive);
        pollDrives();
        emit driveOpened(key, path, error.isEmpty() ? QString() : tr("“%1” couldn’t be opened: %2").arg(name, error));
    });
    return {};
}

QString FileOps::format(const QString &key, const QString &type, const QString &label, const QString &password)
{
    const QVariantMap d = findDrive(key);
    if (d.isEmpty()) return tr("That drive isn’t plugged in any more.");
    const QString drive = d.value("drive").toString(), name = d.value("name").toString();
    if (!d.value("canFormat").toBool()) return tr("“%1” can’t be formatted.").arg(name);
    if (type != QLatin1String("exfat") && type != QLatin1String("vfat") && type != QLatin1String("ext4"))
        return tr("Ferrix can’t make that kind of drive.");
    const QString whole = wholeDiskOf(drive);
    qint64 size = 0;
    for (const UdBlock &b : std::as_const(m_blocks))
        if (b.object == whole) size = b.size;
    if (size < 16 * kMiB) return tr("“%1” is too small to format.").arg(name);

    // The name, as each file system allows: FAT 11 capitals, exFAT 15, ext4 16 bytes
    QString clean = label.simplified();
    if (type == QLatin1String("vfat")) clean = clean.toUpper().remove(QRegularExpression(R"([*?.,;:/\\|+=<>\[\]"])")).left(11);
    else if (type == QLatin1String("exfat")) clean = clean.left(15);
    else while (clean.toUtf8().size() > 16) clean.chop(1);
    const QString shown = clean.isEmpty() ? name : clean;

    // A new partition table (erasing what was there; GPT past 2 TB, where
    // the old one can't reach), then one partition filling the drive with
    // the file system on it, 1 MiB in, as every system expects
    const bool gpt = size > (qint64(2) << 40);
    const QString partType = type == QLatin1String("ext4") ? (gpt ? "0fc63daf-8483-4772-8e79-3d69d8477de4" : "0x83")
                                                           : (gpt ? "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7" : (type == QLatin1String("vfat") ? "0x0c" : "0x07"));
    const quint64 partSize = quint64((size - 2 * kMiB) / kMiB * kMiB);
    QVariantMap fsOptions{{"label", clean}};
    if (type == QLatin1String("ext4")) fsOptions.insert("take-ownership", true);   // yours, not root's
    // Protected with a password: LUKS2 (Linux's own; Windows and Mac can't open it)
    const bool locked = !password.isEmpty();
    if (locked) {
        if (password.size() < 8) return tr("Use a password of at least 8 characters.");
        fsOptions.insert("encrypt.passphrase", password);
        fsOptions.insert("encrypt.type", "luks2");
    }

    m_driveBusy.insert(drive, "formatting");
    m_formatName.insert(drive, name);
    rebuildDrives();
    auto finish = [this, drive, key](const QString &path, const QString &message) {
        m_driveBusy.remove(drive);
        m_formatName.remove(drive);
        pollDrives();
        emit formatted(key, path, message);
    };
    constexpr int kLong = 10 * 60 * 1000;   // a big drive takes a while
    unmountAll(drive, name, [=, this](const QString &error) {
        if (!error.isEmpty()) { finish({}, error); return; }
        lockAll(drive, [=, this] {
        // (no "tear-down": it edits /etc/fstab and so wants the admin
        // password; everything on the drive is closed already)
        udCall(whole, kBlock, QStringLiteral("Format"), {QString(gpt ? "gpt" : "dos"), QVariantMap{}},
               [=, this](const QDBusMessage &r) {
                   if (r.type() == QDBusMessage::ErrorMessage) { finish({}, tr("“%1” couldn’t be formatted: %2").arg(name, why(r))); return; }
                   const QVariantList args{QVariant::fromValue<quint64>(kMiB), QVariant::fromValue<quint64>(partSize), partType,
                                           QString(), QVariantMap{}, type, fsOptions};
                   udCall(whole, kTable, QStringLiteral("CreatePartitionAndFormat"), args, [=, this](const QDBusMessage &r) {
                       if (r.type() == QDBusMessage::ErrorMessage || r.arguments().isEmpty()) {
                           finish({}, tr("“%1” couldn’t be formatted: %2").arg(name, why(r)));
                           return;
                       }
                       const QString part = r.arguments().at(0).value<QDBusObjectPath>().path();
                       auto open = [=, this](const QString &fsObject) {
                           mountObject(fsObject, [=](const QString &path, const QString &error) {
                               finish(path, error.isEmpty() ? (locked ? tr("“%1” is ready, protected with your password.").arg(shown) : tr("“%1” is ready.").arg(shown))
                                                            : tr("“%1” is formatted, but couldn’t be opened: %2").arg(shown, error));
                           });
                       };
                       if (!locked) { open(part); return; }
                       // Protected: the file system is on its unlocked side (unlocked
                       // after formatting; unlocked here if it isn't)
                       udCall(part, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"), {kCrypt, QStringLiteral("CleartextDevice")},
                              [=, this](const QDBusMessage &g) {
                                  const QString clear = g.arguments().isEmpty() ? QString()
                                      : g.arguments().at(0).value<QDBusVariant>().variant().value<QDBusObjectPath>().path();
                                  if (!clear.isEmpty() && clear != QLatin1String("/")) { open(clear); return; }
                                  udCall(part, kCrypt, QStringLiteral("Unlock"), {password, QVariantMap{}}, [=](const QDBusMessage &u) {
                                      if (u.type() == QDBusMessage::ErrorMessage || u.arguments().isEmpty()) { finish({}, tr("“%1” is formatted and locked.").arg(shown)); return; }
                                      open(u.arguments().at(0).value<QDBusObjectPath>().path());
                                  }, 60000);
                              });
                   }, kLong);
               }, kLong);
        });
    });
    return {};
}
