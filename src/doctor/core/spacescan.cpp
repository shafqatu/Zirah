// SPDX-License-Identifier: GPL-3.0-or-later
#include "spacescan.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QVariantMap>

#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace doctor::space
{
namespace
{
QString tr(const char *text) { return QCoreApplication::translate("SpaceScan", text); }
bool halted(const std::atomic_bool *stop) { return stop && stop->load(std::memory_order_relaxed); }

qint64 mtimeOf(const struct stat &sb) { return qint64(sb.st_mtime); }
qint64 atimeOf(const struct stat &sb) { return qint64(sb.st_atime); }

// One walk's shared state: its file system, the hard links already counted
struct Walk
{
    dev_t device = 0;
    QSet<QPair<quint64, quint64>> links;
    const std::atomic_bool *stop = nullptr;
    qint64 count = 0;
    std::function<void(qint64)> seen;
    void tick()
    {
        if (++count % 2000 == 0 && seen) seen(count);
    }
    // A file's blocks, once for all its hard links
    qint64 bytesOf(const struct stat &sb)
    {
        if (sb.st_nlink > 1 && !S_ISDIR(sb.st_mode)) {
            const auto id = qMakePair(quint64(sb.st_dev), quint64(sb.st_ino));
            if (links.contains(id)) return 0;
            links.insert(id);
        }
        return qint64(sb.st_blocks) * 512;
    }
};

constexpr int kDeepest = 64;

// A folder's size by its descriptor (closed here), its own file system only
Size walkSize(int fd, Walk &w, int depth)
{
    Size out;
    DIR *d = fdopendir(fd);
    if (!d) { ::close(fd); return out; }
    while (dirent *e = readdir(d)) {
        if (halted(w.stop)) break;
        if (std::strcmp(e->d_name, ".") == 0 || std::strcmp(e->d_name, "..") == 0) continue;
        struct stat sb;
        if (fstatat(dirfd(d), e->d_name, &sb, AT_SYMLINK_NOFOLLOW) != 0) continue;
        w.tick();
        out.newest = qMax(out.newest, mtimeOf(sb));
        if (S_ISDIR(sb.st_mode)) {
            if (sb.st_dev != w.device || depth >= kDeepest) continue;
            const int sub = openat(dirfd(d), e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (sub < 0) continue;
            const Size s = walkSize(sub, w, depth + 1);
            out.bytes += s.bytes + qint64(sb.st_blocks) * 512;
            out.files += s.files;
            out.newest = qMax(out.newest, s.newest);
        } else {
            out.bytes += w.bytesOf(sb);
            ++out.files;
        }
    }
    closedir(d);
    return out;
}

// ---- the home walk ----

struct HomeWalk : Walk
{
    QString downloads;
    qint64 before = 0;
    HomeScan *out = nullptr;
};

// A folder of the person's (fd closed here): its size and newest change; old downloads
// and old build folders noted on the way. `inBuild`: inside a build folder already.
Size walkHome(int fd, const QString &path, HomeWalk &w, int depth, bool inDownloads, bool inBuild)
{
    Size out;
    DIR *d = fdopendir(fd);
    if (!d) { ::close(fd); return out; }
    struct Entry
    {
        QByteArray name;
        struct stat sb;
    };
    QList<Entry> entries;
    while (dirent *e = readdir(d)) {
        if (std::strcmp(e->d_name, ".") == 0 || std::strcmp(e->d_name, "..") == 0) continue;
        Entry en;
        en.name = QByteArray(e->d_name);
        if (fstatat(dirfd(d), e->d_name, &en.sb, AT_SYMLINK_NOFOLLOW) != 0) continue;
        entries << en;
    }
    QSet<QString> names;
    for (const Entry &en : std::as_const(entries)) names << QString::fromUtf8(en.name);
    for (const Entry &en : std::as_const(entries)) {
        if (halted(w.stop)) { w.out->stopped = true; break; }
        w.tick();
        const QString name = QString::fromUtf8(en.name);
        const QString child = path + u'/' + name;
        out.newest = qMax(out.newest, mtimeOf(en.sb));
        if (S_ISDIR(en.sb.st_mode)) {
            if (en.sb.st_dev != w.device || depth >= kDeepest) continue;
            const int sub = openat(dirfd(d), en.name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (sub < 0) continue;
            const QString kind = inBuild ? QString() : buildKind(name, names);
            const Size s = walkHome(sub, child, w, depth + 1, inDownloads || child == w.downloads, inBuild || !kind.isEmpty());
            out.bytes += s.bytes + qint64(en.sb.st_blocks) * 512;
            out.files += s.files;
            out.newest = qMax(out.newest, s.newest);
            if (!kind.isEmpty()) {
                // Untouched: nothing inside it changed, nor the project's own files beside it
                qint64 project = 0;
                for (const Entry &o : std::as_const(entries))
                    if (o.name != en.name) project = qMax(project, mtimeOf(o.sb));
                const qint64 touched = qMax(qMax(s.newest, mtimeOf(en.sb)), project);
                if (touched < w.before && s.bytes > 0)
                    w.out->builds << Found{child, s.bytes + qint64(en.sb.st_blocks) * 512, touched, kind};
            }
        } else {
            const qint64 bytes = w.bytesOf(en.sb);
            out.bytes += bytes;
            ++out.files;
            // Downloads not changed nor opened for 90 days, as Disks counts them; partial ones are the temporary files'
            if (inDownloads && S_ISREG(en.sb.st_mode) && !name.startsWith(u'.') && !isPartial(name)
                && mtimeOf(en.sb) < w.before && atimeOf(en.sb) < w.before && bytes > 0)
                w.out->downloads << Found{child, bytes, qMax(mtimeOf(en.sb), atimeOf(en.sb)), QStringLiteral("file")};
        }
    }
    closedir(d);
    return out;
}

int openFolder(const QString &path)
{
    return ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
}

QString readSmall(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(4096)).trimmed() : QString();
}
}

Disk diskOf(const QString &path)
{
    Disk d;
    struct statvfs v;
    if (::statvfs(QFile::encodeName(path).constData(), &v) != 0) return d;
    d.total = qint64(v.f_blocks) * qint64(v.f_frsize);
    d.free = qint64(v.f_bavail) * qint64(v.f_frsize);
    // Used as the person sees it: what isn't free to them (the root's reserve counts as used)
    d.used = qMax<qint64>(0, d.total - d.free);
    return d;
}

quint64 deviceOf(const QString &path)
{
    struct stat sb;
    return ::stat(QFile::encodeName(path).constData(), &sb) == 0 ? quint64(sb.st_dev) : 0;
}

Size sizeOf(const QString &path, const std::atomic_bool *stop)
{
    struct stat sb;
    if (::lstat(QFile::encodeName(path).constData(), &sb) != 0) return {};
    if (!S_ISDIR(sb.st_mode)) return {qint64(sb.st_blocks) * 512, 1, mtimeOf(sb)};
    Walk w;
    w.device = sb.st_dev;
    w.stop = stop;
    const int fd = openFolder(path);
    if (fd < 0) return {};
    Size s = walkSize(fd, w, 0);
    s.bytes += qint64(sb.st_blocks) * 512;
    s.newest = qMax(s.newest, mtimeOf(sb));
    return s;
}

bool isPartial(const QString &name)
{
    // The ones Zirah Downloads knows (src/downloads/engine.cpp, withoutPartial)
    static const char *const kEnds[] = {".crdownload", ".part", ".partial", ".download", ".opdownload"};
    for (const char *e : kEnds) {
        const QLatin1String end(e);
        if (name.size() > end.size() && name.endsWith(end, Qt::CaseInsensitive)) return true;
    }
    return false;
}

QString buildKind(const QString &name, const QSet<QString> &beside)
{
    if (name == QLatin1String("node_modules") && beside.contains(QStringLiteral("package.json"))) return QStringLiteral("node");
    if (name == QLatin1String("target") && (beside.contains(QStringLiteral("Cargo.toml")) || beside.contains(QStringLiteral("pom.xml"))))
        return QStringLiteral("rust");
    if (name == QLatin1String("build")) {
        static const QStringList kProject{QStringLiteral("CMakeLists.txt"), QStringLiteral("meson.build"), QStringLiteral("build.gradle"),
                                          QStringLiteral("build.gradle.kts"), QStringLiteral("pyproject.toml"), QStringLiteral("setup.py")};
        for (const QString &p : kProject)
            if (beside.contains(p)) return QStringLiteral("build");
    }
    return {};
}

HomeScan scanHome(const QString &home, const QString &downloads, const QStringList &skip, qint64 before,
                  const std::function<void(qint64)> &seen, const std::atomic_bool *stop)
{
    HomeScan out;
    struct stat top;
    if (::stat(QFile::encodeName(home).constData(), &top) != 0) return out;
    HomeWalk w;
    w.device = top.st_dev;
    w.stop = stop;
    w.seen = seen;
    w.downloads = QDir::cleanPath(downloads);
    w.before = before;
    w.out = &out;
    // The home folder's own things, one by one: hidden ones are settings and caches, not the person's files
    const QDir dir(home);
    for (const QString &name : dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System)) {
        if (halted(stop)) { out.stopped = true; break; }
        const QString path = QDir::cleanPath(home + u'/' + name);
        if (skip.contains(path)) continue;
        struct stat sb;
        if (::lstat(QFile::encodeName(path).constData(), &sb) != 0) continue;
        if (S_ISDIR(sb.st_mode)) {
            if (sb.st_dev != w.device) continue;
            const int fd = openFolder(path);
            if (fd < 0) continue;
            const Size s = walkHome(fd, path, w, 1, path == w.downloads, false);
            out.files += s.bytes + qint64(sb.st_blocks) * 512;
            out.count += s.files;
        } else {
            out.files += w.bytesOf(sb);
            ++out.count;
        }
    }
    // The biggest first
    auto bigger = [](const Found &a, const Found &b) { return a.bytes > b.bytes; };
    std::sort(out.downloads.begin(), out.downloads.end(), bigger);
    std::sort(out.builds.begin(), out.builds.end(), bigger);
    if (seen) seen(w.count);
    return out;
}

// ---- Lockers ----

Images parseSystemDf(const QByteArray &json)
{
    Images out;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError) return out;
    auto num = [](const QJsonObject &o, const char *k) { return qint64(o.value(QLatin1String(k)).toDouble()); };
    if (doc.isArray()) {
        // podman system df --format json: one summary each for images, containers and volumes
        for (const QJsonValue &v : doc.array()) {
            const QJsonObject o = v.toObject();
            const QString type = o.value(QLatin1String("Type")).toString();
            const qint64 size = num(o, "RawSize");
            if (type == QLatin1String("Images")) {
                out.known = true;
                out.imageBytes = size;
                out.unusedBytes = num(o, "RawReclaimable");
                out.unused = qMax(0, o.value(QLatin1String("Total")).toInt() - o.value(QLatin1String("Active")).toInt());
            } else if (type == QLatin1String("Containers")) {
                out.containerBytes = size;
            } else if (type.contains(QLatin1String("Volumes"))) {
                out.volumeBytes = size;
            }
        }
        return out;
    }
    // Podman's API (/system/df), as Lockers reads it: images no container uses are the unused ones
    const QJsonObject o = doc.object();
    if (!o.contains(QLatin1String("Images"))) return out;
    out.known = true;
    for (const QJsonValue &v : o.value(QLatin1String("Images")).toArray()) {
        const QJsonObject i = v.toObject();
        const qint64 size = num(i, "Size");
        out.imageBytes += size;
        if (i.value(QLatin1String("Containers")).toInt() == 0) {
            out.unusedBytes += size;
            ++out.unused;
        }
    }
    for (const QJsonValue &v : o.value(QLatin1String("Containers")).toArray()) out.containerBytes += num(v.toObject(), "RWSize");
    for (const QJsonValue &v : o.value(QLatin1String("Volumes")).toArray()) out.volumeBytes += num(v.toObject(), "Size");
    return out;
}

QList<Box> parseBoxes(const QByteArray &json)
{
    QList<Box> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).array()) {
        const QJsonObject c = v.toObject();
        const QJsonObject labels = c.value(QLatin1String("Labels")).toObject();
        if (labels.value(QLatin1String("org.zirah.box")).toString() != QLatin1String("1")) continue;
        Box b;
        const QJsonArray names = c.value(QLatin1String("Names")).toArray();
        b.name = names.isEmpty() ? c.value(QLatin1String("Names")).toString() : names.first().toString();
        if (b.name.isEmpty()) continue;
        b.system = labels.value(QLatin1String("org.zirah.box.system")).toString();
        b.running = c.value(QLatin1String("State")).toString() == QLatin1String("running");
        // Podman writes the zero time (year 1) for "never"; those are below 0 and drop out here
        for (const char *k : {"StartedAt", "ExitedAt", "Created"}) b.lastUsed = qMax(b.lastUsed, qint64(c.value(QLatin1String(k)).toDouble()));
        const QJsonObject size = c.value(QLatin1String("Size")).toObject();
        b.bytes = qint64(size.value(QLatin1String("rwSize")).toDouble(size.value(QLatin1String("RwSize")).toDouble()));
        out << b;
    }
    return out;
}

bool boxIsOld(const Box &b, qint64 since)
{
    // Not known when it was last used: not old, as far as Doctor can tell
    return !b.running && b.lastUsed > 0 && b.lastUsed < since;
}

// ---- apps ----

QSet<QString> parseFlatpakList(const QByteArray &out)
{
    static const QRegularExpression kId(QStringLiteral("^[A-Za-z0-9_\\-]+(\\.[A-Za-z0-9_\\-]+)+$"));
    QSet<QString> ids;
    for (const QByteArray &line : out.split('\n')) {
        const QString id = QString::fromUtf8(line).trimmed();
        if (kId.match(id).hasMatch()) ids << id;
    }
    return ids;
}

QString nameFromId(const QString &id)
{
    QString last = id.section(u'.', -1);
    if (last.isEmpty()) return id;
    // "PadTool" → "Pad Tool", "old_chat" → "Old chat"
    last.replace(u'_', u' ').replace(u'-', u' ');
    QString out;
    for (qsizetype i = 0; i < last.size(); ++i) {
        const QChar c = last.at(i);
        if (i > 0 && c.isUpper() && last.at(i - 1).isLower()) out += u' ';
        out += c;
    }
    out[0] = out.at(0).toUpper();
    return out;
}

QList<Leftover> findLeftovers(const QString &varApp, const QSet<QString> &installed, const QStringList &appRoots, qint64 now)
{
    QList<Leftover> out;
    const QDir dir(varApp);
    for (const QFileInfo &fi : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden)) {
        if (fi.isSymLink()) continue;
        const QString id = fi.fileName();
        if (installed.contains(id)) continue;
        bool there = false;
        for (const QString &root : appRoots) there = there || QFileInfo::exists(root + u'/' + id);
        if (there) continue;
        const Size s = sizeOf(fi.absoluteFilePath());
        if (s.newest > now - 2 * kDay) continue;
        out << Leftover{id, nameFromId(id), fi.absoluteFilePath(), s.bytes};
    }
    std::sort(out.begin(), out.end(), [](const Leftover &a, const Leftover &b) { return a.bytes > b.bytes; });
    return out;
}

// ---- the Trash ----

Trash readTrash(const QString &trashDir)
{
    Trash t;
    const QString files = trashDir + QStringLiteral("/files");
    const Size s = sizeOf(files);
    const QDir fd(files);
    t.count = int(fd.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).size());
    if (t.count == 0) return t;
    t.bytes = s.bytes;
    const QDir info(trashDir + QStringLiteral("/info"));
    for (const QFileInfo &fi : info.entryInfoList({QStringLiteral("*.trashinfo")}, QDir::Files | QDir::Hidden)) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        for (const QByteArray &line : f.read(8192).split('\n')) {
            if (!line.startsWith("DeletionDate=")) continue;
            const QDateTime when = QDateTime::fromString(QString::fromUtf8(line.mid(13)).trimmed(), Qt::ISODate);
            if (when.isValid() && (t.oldest == 0 || when.toSecsSinceEpoch() < t.oldest)) t.oldest = when.toSecsSinceEpoch();
        }
    }
    return t;
}

bool emptyTrash(const QString &trashDir, QString *why)
{
    bool ok = true;
    for (const QString &sub : {QStringLiteral("files"), QStringLiteral("info"), QStringLiteral("expunged")}) {
        const QDir d(trashDir + u'/' + sub);
        for (const QFileInfo &fi : d.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
            if (fi.isDir() && !fi.isSymLink()) ok = QDir(fi.absoluteFilePath()).removeRecursively() && ok;
            else ok = QFile::remove(fi.absoluteFilePath()) && ok;
        }
    }
    QFile::remove(trashDir + QStringLiteral("/directorysizes"));
    if (!ok && why) *why = tr("Some things in the Trash couldn’t be deleted.");
    return ok;
}

// ---- AI models ----

QList<Model> idleModels(const QByteArray &statusJson)
{
    QList<Model> out;
    const QJsonObject o = QJsonDocument::fromJson(statusJson).object();
    for (const QJsonValue &v : o.value(QLatin1String("models")).toArray()) {
        const QJsonObject m = v.toObject();
        if (!m.value(QLatin1String("installed")).toBool() || m.value(QLatin1String("inUse")).toBool()) continue;
        const QString id = m.value(QLatin1String("id")).toString();
        if (id.isEmpty()) continue;
        out << Model{id, m.value(QLatin1String("name")).toString(id), m.value(QLatin1String("since")).toString(),
                     qint64(m.value(QLatin1String("bytes")).toDouble())};
    }
    return out;
}

// ---- the bar ----

QVariantList segments(const Disk &disk, const QList<QPair<QString, qint64>> &parts)
{
    static const QStringList kOrder{QStringLiteral("system"), QStringLiteral("apps"), QStringLiteral("files"), QStringLiteral("lockers"),
                                    QStringLiteral("cango")};
    auto nameOf = [](const QString &kind) {
        if (kind == QLatin1String("system")) return tr("System (sealed)");
        if (kind == QLatin1String("apps")) return tr("Apps");
        if (kind == QLatin1String("files")) return tr("Your files");
        if (kind == QLatin1String("lockers")) return tr("Lockers");
        if (kind == QLatin1String("cango")) return tr("Can go");
        return tr("Other");
    };
    QVariantList out;
    if (disk.total <= 0) return out;
    qint64 left = disk.used;
    for (const QString &kind : kOrder) {
        qint64 bytes = 0;
        for (const auto &p : parts)
            if (p.first == kind) bytes += qMax<qint64>(0, p.second);
        // Never more than what's used: sizes come from different counts
        bytes = qMin(bytes, left);
        if (bytes <= 0) continue;
        left -= bytes;
        out << QVariantMap{{"name", nameOf(kind)}, {"bytes", bytes}, {"share", double(bytes) / double(disk.total)}, {"kind", kind}};
    }
    if (left > 0)
        out << QVariantMap{{"name", nameOf(QStringLiteral("other"))}, {"bytes", left}, {"share", double(left) / double(disk.total)},
                           {"kind", QStringLiteral("other")}};
    return out;
}

QString diskModel(const QString &path, const QString &root)
{
    // The mount that holds `path`, and the device behind it
    QFile mi(root + QStringLiteral("/proc/self/mountinfo"));
    if (!mi.open(QIODevice::ReadOnly)) return {};
    QString best, source;
    for (const QByteArray &row : mi.readAll().split('\n')) {
        const QStringList p = QString::fromUtf8(row).split(u' ');
        const int dash = int(p.indexOf(QStringLiteral("-")));
        if (p.size() < 10 || dash < 6) continue;
        const QString at = QString(p.at(4)).replace(QStringLiteral("\\040"), QStringLiteral(" "));
        const bool holds = path == at || path.startsWith(at == QLatin1String("/") ? at : at + u'/');
        if (!holds || at.size() < best.size()) continue;
        best = at;
        source = p.value(dash + 2);
    }
    if (!source.startsWith(QLatin1String("/dev/"))) return {};
    const QString blocks = root + QStringLiteral("/sys/class/block/");
    QString name = QFileInfo(source).fileName();
    if (source.startsWith(QLatin1String("/dev/mapper/"))) {
        // An encrypted disk: the dm device whose name it is
        const QString wanted = name;
        name.clear();
        for (const QString &b : QDir(blocks).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System))
            if (readSmall(blocks + b + QStringLiteral("/dm/name")) == wanted) name = b;
        if (name.isEmpty()) return {};
    }
    // Down through what it's made of (an encrypted disk, a volume) to a partition, then its disk
    for (int hops = 0; hops < 8; ++hops) {
        const QStringList under = QDir(blocks + name + QStringLiteral("/slaves")).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System);
        if (under.isEmpty()) break;
        name = under.first();
    }
    if (QFileInfo::exists(blocks + name + QStringLiteral("/partition"))) {
        const QString real = QFileInfo(blocks + name).canonicalFilePath();
        const QString parent = real.isEmpty() ? QString() : QFileInfo(QFileInfo(real).path()).fileName();
        if (!parent.isEmpty() && QFileInfo::exists(blocks + parent)) name = parent;
        else name.remove(QRegularExpression(QStringLiteral("(?<=\\d)p\\d+$|(?<=[a-z])\\d+$")));
    }
    for (const char *file : {"/device/model", "/device/name"}) {
        QString model = readSmall(blocks + name + QLatin1String(file));
        model.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
        if (!model.isEmpty()) return model;
    }
    return {};
}
}
