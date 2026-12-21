#include "scanner.h"
#include "../diskhealth/healthwords.h"
#include "opener.h"
#include "sysfacts.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QLocale>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QtConcurrent>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

struct DirNode
{
    QString name;
    qint64 size = 0;          // bytes on disk
    qint64 files = 0;
    bool dir = false;
    QList<QSharedPointer<DirNode>> children;
};

namespace
{
using zirah::humanSize;

struct ScanState
{
    dev_t device = 0;
    QSet<QPair<dev_t, ino_t>> seenLinks;
    QAtomicInt *counter = nullptr;
    QAtomicInt *cancel = nullptr;
    qint64 cutoff = 0;              // old downloads: not changed since
    QString downloads;
    qint64 oldDownloads = 0;
    int oldDownloadCount = 0;
    QList<QPair<QString, qint64>> buildFolders;
};

// Walk one folder; files count by the space they take on disk, hard links
// once, other file systems (mounted drives) not at all.
QSharedPointer<DirNode> walk(int parentFd, const QByteArray &name, const QString &path, ScanState &st, int depth, bool inDownloads)
{
    auto node = QSharedPointer<DirNode>::create();
    node->name = QString::fromUtf8(name);
    node->dir = true;
    const int fd = openat(parentFd, name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return node;
    DIR *d = fdopendir(fd);
    if (!d) { close(fd); return node; }
    bool cargo = false;
    while (dirent *e = readdir(d)) {
        if (st.cancel && st.cancel->loadRelaxed()) break;
        const QByteArray child(e->d_name);
        if (child == "." || child == "..") continue;
        struct stat sb;
        if (fstatat(fd, e->d_name, &sb, AT_SYMLINK_NOFOLLOW) != 0) continue;
        if (st.counter) st.counter->fetchAndAddRelaxed(1);
        if (S_ISDIR(sb.st_mode)) {
            if (sb.st_dev != st.device) continue;
            const QString childPath = path + "/" + QString::fromUtf8(child);
            auto sub = walk(fd, child, childPath, st, depth + 1, inDownloads || childPath == st.downloads);
            if (child == "node_modules" || child == "__pycache__" || child == ".gradle") st.buildFolders << qMakePair(childPath, sub->size);
            node->size += sub->size;
            node->files += sub->files;
            // Keep the tree to a sensible depth; deeper sizes still count
            if (depth < 7) node->children << sub;
        } else {
            if (sb.st_nlink > 1) {
                const auto id = qMakePair(sb.st_dev, sb.st_ino);
                if (st.seenLinks.contains(id)) continue;
                st.seenLinks.insert(id);
            }
            const qint64 bytes = qint64(sb.st_blocks) * 512;
            node->size += bytes;
            node->files += 1;
            if (child == "Cargo.toml") cargo = true;
            if (inDownloads && S_ISREG(sb.st_mode) && sb.st_mtime < st.cutoff && sb.st_atime < st.cutoff) {
                st.oldDownloads += bytes;
                ++st.oldDownloadCount;
            }
            if (depth < 7 && bytes > 0) {
                auto f = QSharedPointer<DirNode>::create();
                f->name = QString::fromUtf8(child);
                f->size = bytes;
                f->files = 1;
                node->children << f;
            }
        }
    }
    closedir(d);
    if (cargo)
        for (const auto &c : node->children)
            if (c->dir && c->name == "target") st.buildFolders << qMakePair(path + "/target", c->size);
    return node;
}

qint64 sizeOf(const QString &path)
{
    ScanState st;
    struct stat sb;
    if (stat(path.toUtf8().constData(), &sb) != 0) return 0;
    st.device = sb.st_dev;
    const int dirFd = open(QFileInfo(path).path().toUtf8().constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dirFd < 0) return 0;
    const qint64 size = walk(dirFd, QFileInfo(path).fileName().toUtf8(), path, st, 99, false)->size;
    close(dirFd);
    return size;
}
}

DiskScanner::DiskScanner(QObject *parent)
    : QObject(parent), m_counter(new QAtomicInt(0)), m_cancel(new QAtomicInt(0))
{
    loadDrives();
    // The disk watcher writes its findings every 10 minutes (a new file each time: the folder is watched)
    auto *health = new QFileSystemWatcher(this);
    const QString healthDir = QFileInfo(diskhealth::runFile()).path();
    if (QFileInfo::exists(healthDir)) health->addPath(healthDir);
    auto *healthSoon = new QTimer(this);
    healthSoon->setSingleShot(true);
    healthSoon->setInterval(1000);
    connect(health, &QFileSystemWatcher::directoryChanged, healthSoon, qOverload<>(&QTimer::start));
    connect(healthSoon, &QTimer::timeout, this, &DiskScanner::loadDrives);
    auto *tick = new QTimer(this);
    tick->setInterval(300);
    connect(tick, &QTimer::timeout, this, [this] { if (m_scanning) emit progress(); });
    tick->start();
    rescan();
}

DiskScanner::~DiskScanner() { m_cancel->storeRelaxed(1); }

int DiskScanner::scanned() const { return m_counter->loadRelaxed(); }

void DiskScanner::loadDrives()
{
    // "/" and drives the person mounted (USB sticks, other disks)
    m_drives.clear();
    QFile f("/proc/self/mountinfo");
    QStringList mounts{"/"};
    if (f.open(QIODevice::ReadOnly))
        // readAll, not atEnd(): /proc files report size 0 (QFile::atEnd() is true at once)
        for (const QByteArray &row : f.readAll().split('\n')) {
            const QStringList p = QString::fromUtf8(row).split(' ');
            if (p.size() < 10) continue;
            const QString at = p.at(4);
            const int dash = p.indexOf("-");
            const QString source = dash > 0 ? p.value(dash + 2) : QString();
            if (!source.startsWith("/dev/")) continue;
            if (at.startsWith("/media/") || at.startsWith("/run/media/") || at.startsWith("/mnt/")) mounts << QString(at).replace("\\040", " ");
        }
    // Each disk's health, by where its file systems are mounted ("/": the system disk)
    const QVariantList health = diskhealth::drives();
    auto healthOf = [&health](const QString &mount) -> QVariantMap {
        for (const QVariant &v : health) {
            const QVariantMap h = v.toMap();
            if (mount == QLatin1String("/") ? h.value("system").toBool() : h.value("mounts").toStringList().contains(mount)) return h;
        }
        return {};
    };
    for (const QString &m : mounts) {
        struct statvfs vfs;
        if (statvfs(m.toUtf8().constData(), &vfs) != 0) continue;
        const qint64 total = qint64(vfs.f_blocks) * vfs.f_frsize, free = qint64(vfs.f_bavail) * vfs.f_frsize;
        const bool root = m == "/";
        const QString label = root ? tr("This computer · %1").arg(humanSize(total)) : tr("%1 · %2").arg(QFileInfo(m).fileName(), humanSize(total));
        QVariantMap h = healthOf(m);
        if (!h.isEmpty()) {
            const QString level = h.value("level").toString();
            const bool bad = h.value("bad").toDouble() > 0 || h.value("badWeek").toDouble() > 0;
            h.insert("weeks", diskhealth::weekly(h.value("key").toString(), bad ? QStringLiteral("bad") : QStringLiteral("media")));
            h.insert("weeksOf", bad ? QStringLiteral("bad") : QStringLiteral("media"));
        }
        m_drives << QVariantMap{{"mount", m}, {"label", label}, {"total", total}, {"free", free}, {"root", root},
                                {"note", root ? (zirah::rootIsEncrypted() ? tr("Encrypted") : tr("Not encrypted")) : tr("Removable")},
                                {"health", h}};
    }
    emit drivesChanged();
}

void DiskScanner::healthDetails(const QString &key) const { diskhealth::openDetails(key); }
void DiskScanner::backUpNow() const { diskhealth::backUpNow(); }

void DiskScanner::setDrive(const QString &mount)
{
    if (mount == m_drive) return;
    m_drive = mount;
    emit driveChanged();
    rescan();
}

QString DiskScanner::rootName() const { return m_drive == "/" ? tr("Home") : QFileInfo(m_drive).fileName(); }

void DiskScanner::rescan()
{
    loadDrives();
    m_cancel->storeRelaxed(1);
    m_cancel = QSharedPointer<QAtomicInt>(new QAtomicInt(0));
    m_counter = QSharedPointer<QAtomicInt>(new QAtomicInt(0));
    m_scanning = true;
    emit scanningChanged();
    // On this computer the map is your home folder; on other drives, all of it.
    m_scanRoot = m_drive == "/" ? QDir::homePath() : m_drive;
    const QString root = m_scanRoot;
    const bool isRoot = m_drive == "/";
    auto counter = m_counter, cancel = m_cancel;
    using Result = QPair<QSharedPointer<DirNode>, QVariantMap>;
    auto *w = new QFutureWatcher<Result>(this);
    connect(w, &QFutureWatcher<Result>::finished, this, [this, w, cancel] {
        w->deleteLater();
        if (cancel->loadRelaxed()) return;   // replaced by a newer scan
        finish(w->result().first, w->result().second);
    });
    w->setFuture(QtConcurrent::run([root, isRoot, counter, cancel] {
        ScanState st;
        struct stat sb;
        stat(root.toUtf8().constData(), &sb);
        st.device = sb.st_dev;
        st.counter = counter.data();
        st.cancel = cancel.data();
        st.cutoff = QDateTime::currentDateTime().addDays(-90).toSecsSinceEpoch();
        st.downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        const int parentFd = open(QFileInfo(root).path().toUtf8().constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        auto tree = walk(parentFd, QFileInfo(root).fileName().toUtf8(), root, st, 0, false);
        if (parentFd >= 0) close(parentFd);
        QVariantMap extra{{"oldDownloads", st.oldDownloads}, {"oldDownloadCount", st.oldDownloadCount}};
        qint64 build = 0;
        QVariantList folders;
        std::sort(st.buildFolders.begin(), st.buildFolders.end(), [](auto a, auto b) { return a.second > b.second; });
        // Only the outermost ones (node_modules inside node_modules count once)
        QStringList taken;
        for (const auto &bf : st.buildFolders) {
            bool inside = false;
            for (const QString &t : taken) inside = inside || bf.first.startsWith(t + "/");
            if (inside) continue;
            taken << bf.first;
            build += bf.second;
            folders << QVariantMap{{"path", bf.first}, {"size", bf.second}, {"sizeText", humanSize(bf.second)}};
        }
        extra["buildSize"] = build;
        extra["buildFolders"] = folders;
        if (isRoot) {
            extra["apps"] = sizeOf("/usr") + sizeOf("/opt");
        }
        return Result(tree, extra);
    }));
}

void DiskScanner::finish(QSharedPointer<DirNode> root, const QVariantMap &extra)
{
    m_root = root;
    m_scanning = false;
    ++m_revision;
    m_lastScan = QLocale().toString(QTime::currentTime(), "HH:mm");
    QVariantMap drive;
    for (const QVariant &d : m_drives) if (d.toMap().value("mount") == m_drive) drive = d.toMap();
    const qint64 total = drive.value("total").toLongLong(), free = drive.value("free").toLongLong();
    const qint64 used = qMax<qint64>(0, total - free);
    auto part = [total](const QString &label, qint64 bytes, int hue) {
        return QVariantMap{{"label", label}, {"bytes", bytes}, {"text", humanSize(bytes)}, {"share", total ? double(bytes) / total : 0}, {"hue", hue}};
    };
    m_overall.clear();
    if (m_drive == "/") {
        const qint64 mine = qMin(used, root->size);
        const qint64 apps = qMin(used - mine, extra.value("apps").toLongLong());
        m_overall << part(tr("Your files"), mine, 0) << part(tr("Apps"), apps, 2) << part(tr("Zirah system and other"), used - mine - apps, 6);
    } else {
        m_overall << part(tr("Files"), used, 0);
    }
    m_overall << part(tr("Free"), free, -1);

    // Ways to free space, with what each would give back
    m_tips.clear();
    if (m_drive == "/") {
        const QString trash = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Trash";
        const qint64 trashSize = sizeOf(trash + "/files");
        m_tips << QVariantMap{{"id", "trash"}, {"title", tr("Empty the Trash")}, {"detail", tr("Things you already deleted")},
                              {"bytes", trashSize}, {"size", humanSize(trashSize)}, {"action", trashSize > 0 ? tr("Empty Trash…") : QString()}};
        const qint64 old = extra.value("oldDownloads").toLongLong();
        m_tips << QVariantMap{{"id", "downloads"}, {"title", tr("Old downloads")},
                              {"detail", zirah::plural(extra.value("oldDownloadCount").toInt(), tr("1 file in Downloads you haven't opened in 90 days"),
                                                        tr("%1 files in Downloads you haven't opened in 90 days"))},
                              {"bytes", old}, {"size", humanSize(old)}, {"action", old > 0 ? tr("Review…") : QString()},
                              {"path", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)}};
        const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
        const qint64 thumbs = sizeOf(cache + "/thumbnails");
        const qint64 caches = sizeOf(cache) - thumbs;
        m_tips << QVariantMap{{"id", "thumbnails"}, {"title", tr("Thumbnails")}, {"detail", tr("Small pictures of your files; Files makes them again when needed")},
                              {"bytes", thumbs}, {"size", humanSize(thumbs)}, {"action", thumbs > 0 ? tr("Clear") : QString()}};
        m_tips << QVariantMap{{"id", "caches"}, {"title", tr("App caches")}, {"detail", tr("Apps rebuild these when needed. Clear an app's cache while it isn't running.")},
                              {"bytes", caches}, {"size", humanSize(qMax<qint64>(0, caches))}, {"action", caches > 0 ? tr("Review…") : QString()}};
        const QVariantList folders = extra.value("buildFolders").toList();
        if (!folders.isEmpty())
            m_tips << QVariantMap{{"id", "build"}, {"title", tr("Project build folders")},
                                  {"detail", zirah::plural(folders.size(), tr("1 folder (node_modules, target…) that its project can make again"),
                                                            tr("%1 folders (node_modules, target…) that their projects can make again"))},
                                  {"bytes", extra.value("buildSize")}, {"size", humanSize(extra.value("buildSize").toLongLong())},
                                  {"action", tr("Review…")}, {"folders", folders}};
    }
    emit scanningChanged();
    emit scanned_();
}

QVariantList DiskScanner::children(const QStringList &path, int limit) const
{
    QVariantList out;
    if (!m_root) return out;
    const DirNode *node = m_root.data();
    for (const QString &name : path) {
        const DirNode *next = nullptr;
        for (const auto &c : node->children) if (c->name == name && c->dir) { next = c.data(); break; }
        if (!next) return out;
        node = next;
    }
    QList<const DirNode *> kids;
    for (const auto &c : node->children) if (c->size > 0) kids << c.data();
    std::sort(kids.begin(), kids.end(), [](const DirNode *a, const DirNode *b) { return a->size > b->size; });
    qint64 rest = 0;
    int restCount = 0;
    for (int i = 0; i < kids.size(); ++i) {
        if (i < limit) {
            const DirNode *k = kids.at(i);
            out << QVariantMap{{"name", k->name}, {"size", k->size}, {"sizeText", humanSize(k->size)}, {"dir", k->dir && !k->children.isEmpty()},
                               {"files", k->files}};
        } else { rest += kids.at(i)->size; ++restCount; }
    }
    if (restCount)
        out << QVariantMap{{"name", zirah::plural(restCount, tr("1 more item"), tr("%1 more items"))}, {"size", rest}, {"sizeText", humanSize(rest)},
                           {"dir", false}, {"rest", true}};
    return out;
}

QString DiskScanner::fullPath(const QStringList &path) const
{
    return path.isEmpty() ? m_scanRoot : m_scanRoot + "/" + path.join('/');
}

void DiskScanner::showInFiles(const QString &path) const
{
    zirah::launchApp("org.zirah.Files", {path});
}

QString DiskScanner::emptyTrash()
{
    const QString trash = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Trash";
    bool ok = true;
    for (const QString &sub : {QStringLiteral("files"), QStringLiteral("info")}) {
        QDir d(trash + "/" + sub);
        for (const QFileInfo &fi : d.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
            if (fi.isDir() && !fi.isSymLink()) ok = QDir(fi.filePath()).removeRecursively() && ok;
            else ok = QFile::remove(fi.filePath()) && ok;
        }
    }
    rescan();
    return ok ? QString() : tr("Some things in the Trash couldn't be deleted.");
}

QString DiskScanner::clearThumbnails()
{
    const QString thumbs = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/thumbnails";
    const bool ok = QDir(thumbs).removeRecursively();
    rescan();
    return ok ? QString() : tr("Some thumbnails couldn't be removed.");
}
