#include "archives.h"
#include "origin.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>
#ifdef ZIRAH_HAVE_ARCHIVE
#include <archive.h>
#include <archive_entry.h>
#include <sys/stat.h>
#endif

namespace
{
QString tr(const char *text)
{
    return QCoreApplication::translate("FileOps", text);
}

// Archives (many files inside), longest first so ".tar.gz" wins over ".gz"
const QStringList kArchives{".tar.gz", ".tar.xz", ".tar.bz2", ".tar.zst", ".tar.lz", ".tar.lzma", ".tar.lz4", ".tar.z",
                            ".tgz", ".txz", ".tbz2", ".tbz", ".tzst", ".tlz", ".taz",
                            ".tar", ".zip", ".rar", ".7z", ".cab", ".lha", ".lzh", ".cpio", ".xar", ".iso"};
// One compressed file: unpacks to that file ("log.txt.gz" to "log.txt")
const QStringList kSingles{".gz", ".bz2", ".xz", ".zst", ".lz4", ".lzma", ".lz", ".z"};

QString suffixOf(const QString &path)
{
    const QString lower = path.toLower();
    for (const QString &s : kArchives)
        if (lower.endsWith(s)) return s;
    for (const QString &s : kSingles)
        if (lower.endsWith(s)) return s;
    return {};
}

bool isSingle(const QString &path)
{
    return kSingles.contains(suffixOf(path));
}
}

namespace archives
{
bool available()
{
#ifdef ZIRAH_HAVE_ARCHIVE
    return true;
#else
    return false;
#endif
}

bool isArchive(const QString &path)
{
    return available() && !suffixOf(path).isEmpty() && QFileInfo(path).isFile();
}

bool unpacksOnOpen(const QString &path)
{
    // A disc image is more often written to a stick than unpacked
    return isArchive(path) && suffixOf(path) != QLatin1String(".iso");
}

#ifdef ZIRAH_HAVE_ARCHIVE
namespace
{
struct Reader {
    archive *a = archive_read_new();
    ~Reader() { archive_read_free(a); }
};
struct DiskWriter {
    archive *a = archive_write_disk_new();
    ~DiskWriter() { archive_write_free(a); }
};
struct ZipWriter {
    archive *a = archive_write_new();
    ~ZipWriter() { archive_write_free(a); }
};

bool openReader(archive *a, const QString &path)
{
    archive_read_support_filter_all(a);
    archive_read_support_format_all(a);
    return archive_read_open_filename(a, QFile::encodeName(path).constData(), 1 << 16) == ARCHIVE_OK;
}

QString entryName(archive_entry *e)
{
    const char *utf8 = archive_entry_pathname_utf8(e);
    if (utf8) return QString::fromUtf8(utf8);
    const char *raw = archive_entry_pathname(e);
    return raw ? QFile::decodeName(raw) : QString();
}

// A path inside the archive as one under the folder it unpacks into: a
// leading '/' is dropped (an archive made with absolute paths unpacks under
// the folder, as tar does), "." parts too; one with ".." in it gives ""
// (left out: it could point anywhere)
QString insidePath(const QString &name)
{
    QStringList kept;
    for (const QString &part : name.split(u'/', Qt::SkipEmptyParts)) {
        if (part == QLatin1String(".")) continue;
        if (part == QLatin1String("..")) return {};
        kept << part;
    }
    return kept.join(u'/');
}
}
#endif

#ifdef ZIRAH_HAVE_ARCHIVE
namespace
{
// One compressed file (.gz, .xz, …): the file inside, beside it
JobResult extractSingle(const QString &archivePath, JobState *s)
{
    JobResult result;
    const QFileInfo info(archivePath);
    const QString dir = info.absolutePath();
    QString base = info.fileName().left(info.fileName().size() - suffixOf(archivePath).size());
    if (base.isEmpty()) base = QCoreApplication::translate("FileOps", "Unpacked");
    const QString made = dir + "/" + jobs::uniqueIn(dir, base);
    const qint64 room = QStorageInfo(dir).bytesAvailable();
    s->total = info.size();
    s->itemsTotal = 1;
    s->counting = false;
    s->setCurrent(QFileInfo(made).fileName());
    Reader in;
    archive_read_support_filter_all(in.a);
    archive_read_support_format_raw(in.a);
    archive_entry *entry = nullptr;
    QString failure;
    QFile out(made);
    if (archive_read_open_filename(in.a, QFile::encodeName(archivePath).constData(), 1 << 16) != ARCHIVE_OK
        || archive_read_next_header(in.a, &entry) != ARCHIVE_OK)
        failure = tr("“%1” can’t be opened: it may be damaged, or not what its name says.").arg(info.fileName());
    else if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        failure = tr("Nothing can be put in “%1”.").arg(QFileInfo(dir).fileName());
    qint64 written = 0;
    while (failure.isEmpty()) {
        const void *block;
        size_t size;
        la_int64_t offset;
        const int r = archive_read_data_block(in.a, &block, &size, &offset);
        if (r == ARCHIVE_EOF) break;
        if (r < ARCHIVE_WARN) { failure = tr("“%1” is damaged: %2").arg(info.fileName(), QString::fromUtf8(archive_error_string(in.a))); break; }
        if (!s->keepGoing()) break;
        written += qint64(size);
        if (room >= 0 && written > room) { failure = tr("There isn’t room to unpack “%1”.").arg(info.fileName()); break; }
        if (out.write(static_cast<const char *>(block), qint64(size)) != qint64(size)) { failure = tr("Couldn't unpack “%1”.").arg(info.fileName()); break; }
        s->done = archive_filter_bytes(in.a, -1);
    }
    out.close();
    if (s->cancel || !failure.isEmpty()) {
        QFile::remove(made);
        result.stopped = s->cancel;
        result.message = s->cancel ? tr("Stopped. Nothing was unpacked.") : failure;
        return result;
    }
    origin::Marks::of(archivePath, false).put(made);   // it came from where the archive did
    s->itemsDone = 1;
    result.made << made;
    result.message = tr("Unpacked “%1”.").arg(QFileInfo(made).fileName());
    return result;
}
}
#endif

JobResult extract(const QString &archivePath, JobState *s)
{
    JobResult result;
#ifdef ZIRAH_HAVE_ARCHIVE
    if (isSingle(archivePath)) return extractSingle(archivePath, s);
    const QFileInfo info(archivePath);
    const QString dir = info.absolutePath();
    const QString base = info.fileName().left(info.fileName().size() - suffixOf(archivePath).size());
    // Unpacked into a hidden folder first; it gets its real name at the end
    const QString work = dir + "/" + jobs::uniqueIn(dir, "." + base + ".unpacking");
    if (!QDir().mkdir(work)) { result.message = tr("Nothing can be put in “%1”.").arg(QFileInfo(dir).fileName()); return result; }
    // The folder by its real path: libarchive checks every folder on the way
    // for links (SECURE_SYMLINKS), so a linked ~/Downloads would refuse all
    const QString root = QFileInfo(work).canonicalFilePath();
    if (root.isEmpty()) { QDir().rmdir(work); result.message = tr("Nothing can be put in “%1”.").arg(QFileInfo(dir).fileName()); return result; }
    const qint64 room = QStorageInfo(dir).bytesAvailable();
    s->total = info.size();
    s->itemsTotal = 1;
    s->counting = false;

    Reader in;
    DiskWriter out;
    // Every path is made absolute under `root` below, after its own '/' and
    // ".." were dealt with (insidePath), so not SECURE_NOABSOLUTEPATHS: it
    // refused every entry, and nothing was unpacked
    archive_write_disk_set_options(out.a, ARCHIVE_EXTRACT_TIME | ARCHIVE_EXTRACT_SECURE_SYMLINKS | ARCHIVE_EXTRACT_SECURE_NODOTDOT
                                              | ARCHIVE_EXTRACT_NO_OVERWRITE);
    QString failure;
    qint64 written = 0;
    if (!openReader(in.a, archivePath)) failure = tr("“%1” can’t be opened: it may be damaged, or not what its name says.").arg(info.fileName());
    archive_entry *entry = nullptr;
    while (failure.isEmpty()) {
        const int r = archive_read_next_header(in.a, &entry);
        if (r == ARCHIVE_EOF) break;
        if (r < ARCHIVE_WARN) { failure = tr("“%1” is damaged: %2").arg(info.fileName(), QString::fromUtf8(archive_error_string(in.a))); break; }
        if (!s->keepGoing()) break;
        if (archive_entry_is_encrypted(entry)) { failure = tr("“%1” is protected with a password. Files can’t unpack those yet.").arg(info.fileName()); break; }
        // Only files, folders and links; no devices, pipes or setuid bits
        const mode_t type = archive_entry_filetype(entry);
        if (type != AE_IFREG && type != AE_IFDIR && type != AE_IFLNK) continue;
        const QString name = insidePath(entryName(entry));
        if (name.isEmpty()) continue;   // the folder itself, or a path with ".."
        s->setCurrent(QFileInfo(name).fileName());
        archive_entry_set_pathname_utf8(entry, (root + "/" + name).toUtf8().constData());
        // A hard link only to another file unpacked here
        if (const char *link = archive_entry_hardlink_utf8(entry)) {
            const QString target = insidePath(QString::fromUtf8(link));
            if (target.isEmpty()) continue;
            archive_entry_set_hardlink_utf8(entry, (root + "/" + target).toUtf8().constData());
        }
        archive_entry_set_perm(entry, archive_entry_perm(entry) & 0777);
        if (archive_write_header(out.a, entry) < ARCHIVE_WARN) continue;   // (refused: e.g. a path pointing out)
        const void *block;
        size_t size;
        la_int64_t offset;
        int d;
        while ((d = archive_read_data_block(in.a, &block, &size, &offset)) == ARCHIVE_OK) {
            if (!s->keepGoing()) break;
            written += qint64(size);
            if (room >= 0 && written > room) { failure = tr("There isn’t room to unpack “%1”.").arg(info.fileName()); break; }
            if (archive_write_data_block(out.a, block, size, offset) < ARCHIVE_WARN) { failure = tr("Couldn't unpack “%1”.").arg(info.fileName()); break; }
            s->done = archive_filter_bytes(in.a, -1);
        }
        if (failure.isEmpty() && d < ARCHIVE_WARN && !s->cancel)
            failure = tr("“%1” is damaged: %2").arg(info.fileName(), QString::fromUtf8(archive_error_string(in.a)));
        archive_write_finish_entry(out.a);
    }
    archive_write_close(out.a);

    if (s->cancel || !failure.isEmpty()) {
        jobs::removeAny(work);
        result.stopped = s->cancel;
        result.message = s->cancel ? tr("Stopped. Nothing was unpacked.") : failure;
        return result;
    }
    // Symbolic links that lead out of what was unpacked go (by their text, and
    // where they really end up, through other links): opened later, they'd
    // show, and take anything dropped on them, somewhere else. With one item
    // inside, that item is what comes out, so links must stay within it.
    {
        const QDir::Filters all = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;
        const QFileInfoList first = QDir(root).entryInfoList(all);
        const QString keep = first.size() == 1 ? root + "/" + first.first().fileName() : root;
        auto inside = [&keep](const QString &p) { return p == keep || p.startsWith(keep + "/"); };
        QDirIterator it(root, all, QDirIterator::Subdirectories);   // (links to folders aren't gone into)
        while (it.hasNext()) {
            const QFileInfo fi(it.next());
            if (!fi.isSymLink()) continue;
            const QString real = fi.canonicalFilePath();   // "" when it leads nowhere
            if (!inside(QDir::cleanPath(fi.symLinkTarget())) || (!real.isEmpty() && !inside(real))) QFile::remove(fi.filePath());
        }
    }
    // What was inside came from where the archive did: a program unpacked from
    // a download is asked about like one that was downloaded by itself
    if (const origin::Marks marks = origin::Marks::of(archivePath, false); !marks.isEmpty()) {
        QDirIterator it(root, QDir::Files | QDir::NoSymLinks | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext())
            if (!marks.put(it.next())) break;   // (this disk can't keep them)
    }
    // One folder (or file) inside: that comes out as it is; else the folder
    // is named after the archive
    const QFileInfoList top = QDir(work).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    QString made;
    if (top.size() == 1) {
        made = dir + "/" + jobs::uniqueIn(dir, top.first().fileName());
        if (QFile::rename(top.first().absoluteFilePath(), made)) QDir().rmdir(work);
        else made.clear();
    }
    if (made.isEmpty()) {
        made = dir + "/" + jobs::uniqueIn(dir, base.isEmpty() ? tr("Unpacked") : base);
        if (!QFile::rename(work, made)) { jobs::removeAny(work); result.message = tr("Couldn't unpack “%1”.").arg(info.fileName()); return result; }
    }
    s->itemsDone = 1;
    result.made << made;
    result.message = tr("Unpacked into “%1”.").arg(QFileInfo(made).fileName());
#else
    Q_UNUSED(archivePath) Q_UNUSED(s)
    result.message = tr("Files was built without unpacking.");
#endif
    return result;
}

JobResult compress(const QStringList &paths, const QString &zipPath, JobState *s)
{
    JobResult result;
#ifdef ZIRAH_HAVE_ARCHIVE
    qint64 total = 0;
    for (const QString &p : paths) total += jobs::sizeOf(p);
    s->total = total;
    s->itemsTotal = int(paths.size());
    s->counting = false;
    const QString partial = zipPath + ".part";
    ZipWriter zip;
    archive_write_set_format_zip(zip.a);
    archive_write_zip_set_compression_deflate(zip.a);
    archive_write_set_options(zip.a, "hdrcharset=UTF-8");
    QString failure;
    if (archive_write_open_filename(zip.a, QFile::encodeName(partial).constData()) != ARCHIVE_OK)
        failure = tr("Couldn't make “%1”.").arg(QFileInfo(zipPath).fileName());

    auto add = [&](const QString &path, const QString &name) -> bool {
        struct stat st;
        if (::lstat(QFile::encodeName(path).constData(), &st) != 0) return true;   // (gone meanwhile)
        archive_entry *e = archive_entry_new();
        archive_entry_copy_stat(e, &st);
        archive_entry_set_pathname_utf8(e, name.toUtf8().constData());
        const QFileInfo fi(path);
        if (fi.isSymLink()) archive_entry_set_symlink_utf8(e, fi.symLinkTarget().toUtf8().constData());
        else if (!fi.isDir() && !fi.isFile()) { archive_entry_free(e); return true; }   // no devices or pipes
        bool ok = archive_write_header(zip.a, e) >= ARCHIVE_WARN;
        if (ok && fi.isFile() && !fi.isSymLink()) {
            s->setCurrent(fi.fileName());
            QFile f(path);
            if (f.open(QIODevice::ReadOnly)) {
                QByteArray buffer(1 << 20, Qt::Uninitialized);
                qint64 n;
                while (ok && (n = f.read(buffer.data(), buffer.size())) > 0) {
                    if (!s->keepGoing()) { ok = false; break; }
                    ok = archive_write_data(zip.a, buffer.constData(), size_t(n)) == n;
                    s->done += n;
                }
            }
        }
        archive_entry_free(e);
        return ok;
    };
    for (const QString &p : paths) {
        if (!failure.isEmpty() || s->cancel) break;
        const QString parent = QFileInfo(p).absolutePath();
        const auto rel = [&parent](const QString &x) { return QDir(parent).relativeFilePath(x); };
        if (!add(p, rel(p))) { if (!s->cancel) failure = tr("Couldn't add “%1”.").arg(QFileInfo(p).fileName()); break; }
        if (QFileInfo(p).isDir() && !QFileInfo(p).isSymLink()) {
            QDirIterator it(p, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
            while (it.hasNext() && failure.isEmpty() && !s->cancel) {
                const QString x = it.next();
                if (!add(x, rel(x)) && !s->cancel) failure = tr("Couldn't add “%1”.").arg(QFileInfo(x).fileName());
            }
        }
        ++s->itemsDone;
    }
    archive_write_close(zip.a);
    if (s->cancel || !failure.isEmpty()) {
        QFile::remove(partial);
        result.stopped = s->cancel;
        result.message = s->cancel ? tr("Stopped. No zip was made.") : failure;
        return result;
    }
    if (!QFile::rename(partial, zipPath)) { QFile::remove(partial); result.message = tr("Couldn't make “%1”.").arg(QFileInfo(zipPath).fileName()); return result; }
    result.made << zipPath;
    result.message = tr("Made “%1”.").arg(QFileInfo(zipPath).fileName());
#else
    Q_UNUSED(paths) Q_UNUSED(zipPath) Q_UNUSED(s)
    result.message = tr("Files was built without zipping.");
#endif
    return result;
}

QVariantMap list(const QString &archivePath, int max)
{
    QVariantList entries;
    int count = 0;
    qint64 size = 0;
    bool encrypted = false, cut = false;
#ifdef ZIRAH_HAVE_ARCHIVE
    if (isSingle(archivePath)) {
        const QFileInfo info(archivePath);
        entries << QVariantMap{{"name", info.fileName().left(info.fileName().size() - suffixOf(archivePath).size())}, {"size", -1.0}, {"dir", false}};
        return {{"entries", entries}, {"count", 1}, {"size", -1.0}, {"encrypted", false}, {"more", false}, {"single", true}};
    }
    Reader in;
    if (openReader(in.a, archivePath)) {
        archive_entry *e = nullptr;
        // (a big tar.gz is read to its end to count it; at most 20 000 entries,
        // and 1 GB unpacked: a small tar.xz can hold a huge file, and this runs
        // while Files waits, so the count then says "and more")
        while (count < 20000 && archive_read_next_header(in.a, &e) == ARCHIVE_OK) {
            ++count;
            size += archive_entry_size(e);
            if (archive_entry_is_encrypted(e)) encrypted = true;
            if (entries.size() < max)
                entries << QVariantMap{{"name", entryName(e)}, {"size", double(archive_entry_size(e))},
                                       {"dir", archive_entry_filetype(e) == AE_IFDIR}};
            archive_read_data_skip(in.a);
            if (archive_filter_bytes(in.a, 0) > (la_int64_t(1) << 30)) { cut = true; break; }
        }
    }
#else
    Q_UNUSED(archivePath) Q_UNUSED(max)
#endif
    return {{"entries", entries}, {"count", count}, {"size", double(size)}, {"encrypted", encrypted}, {"more", cut || count > entries.size()}};
}
}
