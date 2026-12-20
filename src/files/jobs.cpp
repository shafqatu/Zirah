#include "jobs.h"
#include "netmounts.h"
#include "folder.h"
#include "origin.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRandomGenerator>
#include <QSet>
#include <QStorageInfo>
#include <QThread>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
constexpr qint64 kChunk = 1 << 20;          // read and write 1 MiB at a time
constexpr qint64 kSyncEvery = 32 << 20;     // and make sure every 32 MiB is really written
constexpr qint64 kFatLimit = 4294967295LL;  // FAT can't hold a file of 4 GiB or more
constexpr qint64 kCountFor = 4000;          // ms: how long the files in two folders are compared before the question
constexpr qint64 kSameTime = 2000;          // ms: FAT keeps times to 2 seconds, SFTP to 1

QString tr(const char *text)
{
    return QCoreApplication::translate("FileOps", text);
}

/** @certain: nothing else has these bytes once this is done (the old file or the
    source goes), so it's only true when the disk, or the other computer, has
    taken every one of them. A server says it's full only when asked. */
bool copyFile(const QString &from, const QString &to, JobState *s, qint64 &sinceSync, bool certain)
{
    QFile in(from), out(to);
    if (!in.open(QIODevice::ReadOnly)) return false;
    if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return false;
    QByteArray buffer;
    buffer.resize(kChunk);
    for (;;) {
        if (!s->keepGoing()) { out.close(); QFile::remove(to); return false; }
        const qint64 n = in.read(buffer.data(), kChunk);
        if (n < 0) { out.close(); QFile::remove(to); return false; }
        if (n == 0) break;
        if (out.write(buffer.constData(), n) != n) { out.close(); QFile::remove(to); return false; }
        s->done += n;
        sinceSync += n;
        // So the bar shows what's on the drive, not what waits in memory
        if (sinceSync >= kSyncEvery) { out.flush(); ::fdatasync(out.handle()); sinceSync = 0; }
    }
    if (!out.flush() || out.error() != QFileDevice::NoError || (certain && ::fsync(out.handle()) != 0)) {
        out.close();
        QFile::remove(to);
        return false;
    }
    origin::Marks::of(from, true).put(to);  // where it came from goes along (before it can become read-only)
    out.setPermissions(in.permissions());   // (FAT and exFAT don't keep them)
    out.setFileTime(in.fileTime(QFileDevice::FileModificationTime), QFileDevice::FileModificationTime);
    return true;
}

bool copyTreeImpl(const QString &from, const QString &to, JobState *s, qint64 &sinceSync, bool certain)
{
    const QFileInfo info(from);
    if (info.isSymLink()) return QFile::link(info.symLinkTarget(), to);
    if (!info.isDir()) {
        s->setCurrent(info.fileName());
        return copyFile(from, to, s, sinceSync, certain);
    }
    if (!QDir().mkpath(to)) return false;
    const QDir dir(from);
    for (const QFileInfo &e : dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System))
        if (!copyTreeImpl(e.absoluteFilePath(), to + "/" + e.fileName(), s, sinceSync, certain)) return false;
    QFile::setPermissions(to, QFile::permissions(from));
    return true;
}

// ---- what's there already ----

bool statOf(const QString &path, struct stat *st, bool follow)
{
    const QByteArray file = QFile::encodeName(path);
    return (follow ? ::stat(file.constData(), st) : ::lstat(file.constData(), st)) == 0;
}

/** Something has this name (a link that leads nowhere too) */
bool isThere(const QString &path)
{
    struct stat st{};
    return statOf(path, &st, false);
}

/** One and the same file or folder, by whatever way it's reached */
bool sameThing(const QString &a, const QString &b)
{
    struct stat x{}, y{};
    return statOf(a, &x, true) && statOf(b, &y, true) && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}

/** A folder itself, not a link to one (links are copied as links) */
bool realFolder(const QFileInfo &info)
{
    return info.isDir() && !info.isSymLink();
}

/** @path is inside the folder @dir, or is it, with every link followed */
bool within(const QString &path, const QString &dir)
{
    const QString p = QFileInfo(path).canonicalFilePath(), d = QFileInfo(dir).canonicalFilePath();
    return !p.isEmpty() && !d.isEmpty() && (p == d || p.startsWith(d + "/"));
}

/** The files in @from, and which are in @to already: one look at each folder, as a server answers slowly */
void countInside(const QString &from, const QString &to, Clash *c, JobState *s, const QElapsedTimer &clock)
{
    const QDir::Filters all = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;
    QHash<QString, QFileInfo> there;
    if (!to.isEmpty())
        for (const QFileInfo &e : QDir(to).entryInfoList(all, QDir::Unsorted)) there.insert(e.fileName(), e);
    for (const QFileInfo &e : QDir(from).entryInfoList(all, QDir::Unsorted)) {
        if (s->cancel) return;
        if (clock.elapsed() > kCountFor) { c->atLeast = true; return; }
        const auto old = there.constFind(e.fileName());
        const bool known = old != there.constEnd();
        if (realFolder(e)) {
            countInside(e.filePath(), known && old->isDir() ? old->filePath() : QString(), c, s, clock);
            continue;
        }
        ++c->files;
        if (!known || realFolder(*old)) continue;
        ++c->there;
        if (old->lastModified().toMSecsSinceEpoch() > e.lastModified().toMSecsSinceEpoch() + kSameTime) ++c->newerThere;
    }
}

/** The start of a text file, in lines; empty when it isn't text */
QStringList linesOf(const QString &path)
{
    if (!QFileInfo(path).isFile()) return {};   // (a pipe or a device would wait for ever)
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray head = f.read(128 * 1024);   // (it may come from a server: no more than a moment's worth)
    int odd = 0;
    for (const char c : head) if (uchar(c) < 0x20 && c != '\n' && c != '\r' && c != '\t' && c != '\f') ++odd;
    if (head.isEmpty() || head.contains('\0') || odd * 50 > head.size()) return {};
    QString text = QString::fromUtf8(head);
    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    if (text.endsWith(u'\n')) text.chop(1);   // (what follows the last line's end isn't a line)
    return text.split(u'\n');
}

/** What both files say, from the first line that isn't the same in them */
void compareText(Clash *c)
{
    if (c->fromDir || c->toDir || c->fromSize > 8 * 1024 * 1024 || c->toSize > 8 * 1024 * 1024) return;
    const QStringList now = linesOf(c->to), coming = linesOf(c->from);
    if (now.isEmpty() || coming.isEmpty()) return;
    qsizetype at = 0;
    while (at < now.size() && at < coming.size() && now.at(at) == coming.at(at)) ++at;
    const bool same = at == now.size() && at == coming.size();
    const qsizetype first = same ? 0 : qMax<qsizetype>(0, at - 2);   // (two lines before, to know the place)
    const auto few = [first](const QStringList &all) {
        QStringList out;
        for (const QString &line : all.mid(first, 12)) out << line.left(90).replace(u'\t', QLatin1String("  "));
        return out;
    };
    c->toLines = few(now);
    c->fromLines = few(coming);
    c->firstLine = int(first) + 1;
}

/** A name in @dir that nothing has: where a new file waits until it's whole */
QString waitingName(const QString &dir, const char *what)
{
    QString path;
    do path = dir + QStringLiteral("/.ferrix-%1.%2").arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0')).arg(QLatin1String(what));
    while (isThere(path));
    return path;
}

/** @from takes the place of the file @to, in one step: there's always one or the other */
bool swapIn(const QString &from, const QString &to)
{
    const QByteArray a = QFile::encodeName(from), b = QFile::encodeName(to);
    if (::rename(a.constData(), b.constData()) == 0) return true;
    if (errno == EXDEV || errno == ENOENT) return false;
    // Some servers won't give a file a name that's taken: the old one steps
    // aside, and goes only once the new one is in its place
    const QByteArray aside = QFile::encodeName(waitingName(QFileInfo(to).path(), "old"));
    if (::rename(b.constData(), aside.constData()) != 0) return false;
    if (::rename(a.constData(), b.constData()) != 0) {
        ::rename(aside.constData(), b.constData());
        return false;
    }
    ::unlink(aside.constData());
    return true;
}

/** One transfer: where it goes, how, and what came of it */
struct Transfer {
    JobState *s;
    JobResult *r;
    Place place;
    QString trashInfo;
    bool moving = false;       // the source goes once it's there
    qint64 sinceSync = 0;
    QStringList failed = {};

    /** Another computer only says at the end whether it took everything; and an old file that can't be brought back goes last */
    bool certain(bool replacing) const { return place.network || (replacing && !place.trash); }

    /** The old file @to goes to the Trash; where it is there, or "" when it couldn't (and it's still where it was) */
    QString toTrash(const QString &to) const
    {
        QString inTrash;
        return QFile::moveToTrash(to, &inTrash) ? inTrash : QString();
    }
    void fromTrash(const QString &inTrash, const QString &to) const
    {
        if (::rename(QFile::encodeName(inTrash).constData(), QFile::encodeName(to).constData()) == 0)
            QFile::remove(trashInfo + QFileInfo(inTrash).fileName() + ".trashinfo");
    }

    /** The whole new file @ready takes the place of @to, which goes to the Trash if there is one */
    bool putInPlace(const QString &ready, const QString &to)
    {
        if (!place.trash) {
            if (!swapIn(ready, to)) return false;
            ++r->lostCount;
        } else {
            const QString inTrash = toTrash(to);
            if (inTrash.isEmpty()) return false;   // (said it would be there: so it isn't replaced)
            if (::rename(QFile::encodeName(ready).constData(), QFile::encodeName(to).constData()) != 0) {
                fromTrash(inTrash, to);
                return false;
            }
            r->replaced << qMakePair(inTrash, to);
        }
        ++r->replacedCount;
        return true;
    }

    /** The file @from in the place of the file @to */
    bool replaceFile(const QString &from, const QString &to)
    {
        if (sameThing(from, to)) return true;
        if (moving && jobs::sameDisk(from, QFileInfo(to).path())) {
            if (!putInPlace(from, to)) return false;
            r->moved << qMakePair(to, from);
            return true;
        }
        struct stat old{};
        const bool known = statOf(to, &old, false);
        const QString ready = waitingName(QFileInfo(to).path(), "part");
        if (!copyTreeImpl(from, ready, s, sinceSync, certain(true))) { jobs::removeAny(ready); return false; }
        // One folder seen two ways (this computer's own, through a server too):
        // the new file is in both, so it would be put in its own place and then taken away
        if (moving && isThere(QFileInfo(from).path() + "/" + QFileInfo(ready).fileName())) { jobs::removeAny(ready); return true; }
        // As a copy over it would: the file keeps who may read and change it
        // (a page on a web server has to stay readable for the server)
        if (known && S_ISREG(old.st_mode) && !QFileInfo(from).isSymLink()) {
            const QByteArray file = QFile::encodeName(ready);
            struct stat now{};
            if (statOf(ready, &now, false) && now.st_gid != old.st_gid) {
                [[maybe_unused]] const int may = ::chown(file.constData(), uid_t(-1), old.st_gid);
            }
            ::chmod(file.constData(), old.st_mode & 0777);
        }
        if (!putInPlace(ready, to)) { jobs::removeAny(ready); return false; }
        if (moving && jobs::removeAny(from)) {
            r->moved << qMakePair(to, from);
        } else if (place.trash) {
            r->madeFrom.insert(to, from);
            r->made << to;     // (where the old one is gone for good, Undo leaves the new one)
        }
        return true;
    }

    /** @from to the free name @to */
    bool putNew(const QString &from, const QString &to)
    {
        if (moving && jobs::sameDisk(from, QFileInfo(to).path()) && origin::move(from, to)) {
            r->moved << qMakePair(to, from);
            return true;
        }
        if (!copyTreeImpl(from, to, s, sinceSync, certain(false))) { jobs::removeAny(to); return false; }
        if (moving && jobs::removeAny(from)) r->moved << qMakePair(to, from);
        else { r->madeFrom.insert(to, from); r->made << to; }
        return true;
    }

    /** What's in the folder @from into the folder @to: files with the same
        name are replaced, and nothing else in @to is touched. One that can't
        be copied doesn't keep the others back. False when stopped. */
    bool merge(const QString &from, const QString &to)
    {
        for (const QFileInfo &e : QDir(from).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
            if (!s->keepGoing()) return false;
            const QString source = e.filePath(), dest = to + "/" + e.fileName();
            s->setCurrent(e.fileName());
            const QFileInfo old(dest);
            bool ok = true;
            if (!isThere(dest)) ok = putNew(source, dest);
            else if (sameThing(source, dest)) continue;
            else if (realFolder(e) && old.isDir()) { if (!merge(source, dest)) return false; }
            else if (realFolder(e) || realFolder(old)) ok = putNew(source, to + "/" + jobs::uniqueIn(to, e.fileName()));   // a file and a folder: both stay
            else ok = replaceFile(source, dest);
            if (!ok && s->cancel) return false;
            if (!ok) failed << e.fileName();
        }
        if (moving) QDir().rmdir(from);   // (stays while something in it does)
        return true;
    }
};
}

bool JobState::keepGoing()
{
    while (paused && !cancel) QThread::msleep(100);
    return !cancel;
}

namespace jobs
{
QString uniqueIn(const QString &dir, const QString &name, const QString &firstSuffix)
{
    QDir d(dir);
    const QFileInfo info(name);
    const QString base = info.completeBaseName().isEmpty() ? name : info.completeBaseName();
    const QString ext = info.completeBaseName().isEmpty() || info.suffix().isEmpty() ? QString() : "." + info.suffix();
    QString candidate = firstSuffix.isEmpty() ? name : base + firstSuffix + ext;
    for (int i = 2; d.exists(candidate) || QFileInfo(d.filePath(candidate)).isSymLink(); ++i)
        candidate = base + firstSuffix + " " + QString::number(i) + ext;
    return candidate;
}

bool removeAny(const QString &path)
{
    const QFileInfo info(path);
    if (info.isDir() && !info.isSymLink()) return QDir(path).removeRecursively();
    return QFile::remove(path);
}

qint64 sizeOf(const QString &path, qint64 *largest)
{
    const QFileInfo info(path);
    if (info.isSymLink()) return 0;
    if (!info.isDir()) {
        if (largest && info.size() > *largest) *largest = info.size();
        return info.size();
    }
    qint64 sum = 0;
    for (const QFileInfo &e : QDir(path).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System))
        sum += sizeOf(e.absoluteFilePath(), largest);
    return sum;
}

bool copyTree(const QString &from, const QString &to, JobState *state)
{
    qint64 sinceSync = 0;
    const bool ok = copyTreeImpl(from, to, state, sinceSync, false);
    if (!ok) removeAny(to);   // nothing half-copied is left behind
    return ok;
}

void flushDisk(const QString &path)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return;
    ::syncfs(fd);
    ::close(fd);
}

bool sameDisk(const QString &path, const QString &dir)
{
    struct stat a{}, b{};
    return statOf(path, &a, false) && statOf(dir, &b, true) && a.st_dev == b.st_dev;
}

Place placeOf(const QString &dir, const QString &trash)
{
    static const QSet<QByteArray> network{"fuse.sshfs", "cifs", "smb3", "nfs", "nfs4"};
    Place p;
    p.network = network.contains(QStorageInfo(dir).fileSystemType());
    p.trash = !p.network && sameDisk(trash, dir) && !within(dir, trash);
    return p;
}

QList<Clash> findClashes(const QStringList &sources, const QString &dir, JobState *s)
{
    QList<Clash> out;
    QSet<QString> names;
    QElapsedTimer clock;
    clock.start();
    const QString target = QDir::cleanPath(QFileInfo(dir).absoluteFilePath());
    for (const QString &src : sources) {
        if (s->cancel) break;
        const QFileInfo info(src);
        if (!isThere(src) || names.contains(info.fileName())) continue;   // (the second of two with one name: both stay)
        Clash c;
        c.from = QDir::cleanPath(info.absoluteFilePath());
        if (sameThing(info.absolutePath(), target) || target == c.from || target.startsWith(c.from + "/")) continue;
        c.name = info.fileName();
        c.to = target + "/" + c.name;
        names.insert(c.name);
        if (!isThere(c.to)) continue;
        const QFileInfo old(c.to);
        c.both = uniqueIn(target, c.name);
        c.fromDir = realFolder(info);
        c.toDir = old.isDir();
        c.toLink = old.isSymLink();
        c.fromSize = info.size();
        c.toSize = old.size();
        c.fromTime = info.lastModified().toMSecsSinceEpoch();
        c.toTime = old.lastModified().toMSecsSinceEpoch();
        // Two files, or two folders that aren't one inside the other
        c.canReplace = c.fromDir ? c.toDir && !within(c.from, c.to) && !within(c.to, c.from) : !realFolder(old) && !sameThing(c.from, c.to);
        if (c.fromDir && c.canReplace) countInside(c.from, c.to, &c, s, clock);
        out << c;
    }
    if (out.size() == 1 && !s->cancel) compareText(&out.first());
    return out;
}

JobResult transfer(const QStringList &sources, const QString &dir, TransferMode mode, const QString &trash, JobState *s,
                   const QHash<QString, Answer> &answers)
{
    JobResult result;
    const QString target = QDir::cleanPath(QFileInfo(dir).absoluteFilePath());
    const QString trashInfo = QFileInfo(trash).path() + "/info/";
    Transfer t{s, &result, placeOf(target, trash), trashInfo};
    int copiedInstead = 0;
    QString part;   // the folder it was stopped in

    struct Item { QString from, to, name; bool replace; };
    QList<Item> toCopy;
    QSet<QString> made;   // by this very job: never replaced by the next one of that name
    int skipped = 0;
    for (const QString &src : sources)
        if (answers.value(QDir::cleanPath(QFileInfo(src).absoluteFilePath()), Answer::KeepBoth) == Answer::Skip) ++skipped;
    s->itemsTotal = int(sources.size()) - skipped;

    // First what can simply be renamed (a move on the same disk: at once);
    // the rest is copied, a piece at a time
    for (const QString &src : sources) {
        if (s->cancel) break;
        const QFileInfo info(src);
        if (!info.exists() && !info.isSymLink()) { t.failed << info.fileName(); continue; }
        const QString from = QDir::cleanPath(info.absoluteFilePath());
        const Answer answer = answers.value(from, Answer::KeepBoth);
        if (answer == Answer::Skip) continue;
        if (info.isDir() && (target == from || target.startsWith(from + "/"))) { t.failed << info.fileName(); continue; }   // not into itself
        const bool sameDir = sameThing(info.absolutePath(), target);
        if (mode != TransferMode::Copy && sameDir) { ++s->itemsDone; continue; }
        const QString there = target + "/" + info.fileName();
        const QFileInfo old(there);
        // (looked at again: it may have changed while the question was open)
        const bool replace = answer == Answer::Replace && !sameDir && !made.contains(there) && isThere(there)
                          && (realFolder(info) ? old.isDir() && !within(from, there) && !within(there, from) : !realFolder(old));
        const QString to = replace ? there : target + "/" + (sameDir ? uniqueIn(target, info.fileName(), tr(" (copy)")) : uniqueIn(target, info.fileName()));
        made.insert(to);
        // (only on the same disk: from one disk to another a rename is a copy
        // without a bar, and it would take away what a drop leaves where it was)
        if (!replace && mode != TransferMode::Copy && sameDisk(from, target) && origin::move(from, to)) {
            result.moved << qMakePair(to, from);
            if (from.startsWith(QDir::cleanPath(trash) + "/")) QFile::remove(trashInfo + info.fileName() + ".trashinfo");
            ++s->itemsDone;
            continue;
        }
        toCopy << Item{from, to, info.fileName(), replace};
    }

    // How much there is, and whether it fits
    const auto movesAtOnce = [&](const Item &i) { return i.replace && mode != TransferMode::Copy && sameDisk(i.from, target); };
    qint64 largest = 0, total = 0;
    for (const Item &i : std::as_const(toCopy)) if (!movesAtOnce(i)) total += sizeOf(i.from, &largest);
    s->total = total;
    s->counting = false;
    const QStorageInfo volume(target);
    if (!toCopy.isEmpty() && volume.isValid()) {
        // (a server's or a drive's own name; a disk without one by the folder)
        const auto server = netmounts::at(target);
        const QString where = server ? server->host : !volume.name().isEmpty() ? volume.name()
                            : QFileInfo(volume.rootPath() == QLatin1String("/") ? target : volume.rootPath()).fileName();
        if (volume.bytesAvailable() >= 0 && total > volume.bytesAvailable()) {
            result.message = tr("There isn’t room on “%1”: this needs %2, and it has %3 free.")
                                 .arg(where, FolderModel::sizeText(total), FolderModel::sizeText(volume.bytesAvailable()));
            return result;
        }
        if (volume.fileSystemType() == "vfat" && largest > kFatLimit) {
            result.message = tr("A file here is bigger than 4 GB, which “%1” can’t hold (it’s FAT). Format it as exFAT (“Everything”) to copy it.").arg(where);
            return result;
        }
    }

    for (const Item &i : std::as_const(toCopy)) {
        if (s->cancel) break;
        // A copy, or a drop from another disk, which copies: the original stays
        t.moving = mode == TransferMode::Move || (mode == TransferMode::DropMove && i.replace && sameDisk(i.from, target));
        const qsizetype failedBefore = t.failed.size();
        s->setCurrent(i.name);
        if (!i.replace) {
            if (!t.putNew(i.from, i.to)) {
                if (s->cancel) break;
                t.failed << i.name;
                continue;
            }
        } else if (realFolder(QFileInfo(i.from))) {
            if (!t.merge(i.from, i.to)) { part = i.name; break; }
            if (t.failed.size() > failedBefore) continue;
        } else if (!t.replaceFile(i.from, i.to)) {
            if (s->cancel) break;
            t.failed << i.name;
            continue;
        }
        if (t.moving && i.from.startsWith(QDir::cleanPath(trash) + "/")) QFile::remove(trashInfo + i.name + ".trashinfo");
        if (!t.moving && mode == TransferMode::DropMove) ++copiedInstead;
        ++s->itemsDone;
    }

    // Really on the drive before it says done (a stick can be pulled out then)
    if (!toCopy.isEmpty() && !s->cancel) {
        s->finishing = true;
        s->setCurrent(QString());
        flushDisk(target);
    }

    const int done = s->itemsDone, all = s->itemsTotal;
    const bool copying = mode == TransferMode::Copy;
    if (s->cancel) {
        result.stopped = true;
        result.message = !part.isEmpty() ? tr("Stopped partway through “%1”. What was done until then stays.").arg(part)
                       : done == 0 ? tr("Stopped. Nothing was %1.").arg(copying ? tr("copied") : tr("moved"))
                                   : tr("Stopped. %1 of %2 items were %3.").arg(done).arg(all).arg(copying ? tr("copied") : tr("moved"));
    } else if (!t.failed.isEmpty()) {
        QStringList names = t.failed.mid(0, 5);
        if (t.failed.size() > names.size()) names << tr("%1 more").arg(t.failed.size() - names.size());
        result.message = tr("Couldn't %1 %2.").arg(copying ? tr("copy") : tr("move"), names.join(", "));
    } else if (copiedInstead > 0 && result.replacedCount == 0 && skipped == 0) {
        result.message = copiedInstead == 1 ? tr("Copied, as it’s on another disk.") : tr("%1 items copied, as they’re on another disk.").arg(copiedInstead);
    }
    return result;
}

/** @made and all in it, as far as it's still what @from is; false when something stays */
static bool takeBack(const QString &made, const QString &from, JobState *s)
{
    if (!s->keepGoing()) return false;
    struct stat a{}, b{};
    if (!statOf(made, &a, false)) return true;    // (gone already)
    if (!statOf(from, &b, false) || (a.st_mode & S_IFMT) != (b.st_mode & S_IFMT)) return false;
    if (S_ISDIR(a.st_mode)) {
        bool all = true;
        const QStringList names = QDir(made).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::NoSort);
        for (const QString &n : names) all = takeBack(made + "/" + n, from + "/" + n, s) && all;
        return all && QDir().rmdir(made);
    }
    if (S_ISLNK(a.st_mode)) return QFileInfo(made).readSymLink() == QFileInfo(from).readSymLink() && QFile::remove(made);
    if (a.st_size != b.st_size || std::abs(qint64(a.st_mtime) - qint64(b.st_mtime)) > 2) return false;
    return QFile::remove(made);
}

JobResult removeCopies(const QList<QPair<QString, QString>> &copies, JobState *s)
{
    JobResult result;
    QStringList stay;
    s->itemsTotal = int(copies.size());
    s->counting = false;
    for (const auto &c : copies) {
        if (s->cancel) break;
        s->setCurrent(QFileInfo(c.first).fileName());
        if (takeBack(c.first, c.second, s)) ++s->itemsDone;
        else if (!s->cancel) stay << QFileInfo(c.first).fileName();
    }
    const int gone = s->itemsDone;
    result.stopped = s->cancel;
    if (s->cancel) result.message = tr("Stopped. %1 of %2 items were deleted.").arg(gone).arg(int(s->itemsTotal));
    else {
        if (gone == 1 && copies.size() == 1) result.message = tr("Removed “%1”.").arg(QFileInfo(copies.first().first).fileName());
        else if (gone > 0) result.message = tr("Removed %1 items.").arg(gone);
        if (!stay.isEmpty()) result.message += (gone > 0 ? " " : "") + tr("Changed since, so kept: %1.").arg(stay.join(", "));
    }
    return result;
}

static bool removeTree(const QString &path, JobState *s)
{
    if (!s->keepGoing()) return false;
    const QFileInfo info(path);
    if (!info.isDir() || info.isSymLink()) return QFile::remove(path);
    bool all = true;
    const QStringList names = QDir(path).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::NoSort);
    for (const QString &n : names) all = removeTree(path + "/" + n, s) && all;
    return all && QDir().rmdir(path);
}

JobResult removeForGood(const QStringList &paths, JobState *s)
{
    JobResult result;
    QStringList failed;
    s->itemsTotal = int(paths.size());
    s->counting = false;
    for (const QString &p : paths) {
        if (s->cancel) break;
        s->setCurrent(QFileInfo(p).fileName());
        if (removeTree(p, s)) ++s->itemsDone;
        else if (!s->cancel) failed << QFileInfo(p).fileName();
    }
    result.stopped = s->cancel;
    if (s->cancel) result.message = tr("Stopped. %1 of %2 items were deleted.").arg(int(s->itemsDone)).arg(int(s->itemsTotal));
    else if (!failed.isEmpty()) result.message = tr("Couldn't delete %1.").arg(failed.join(", "));
    else result.message = paths.size() == 1 ? tr("Deleted.") : tr("Deleted %1 items.").arg(paths.size());
    return result;
}

JobResult moveBack(const QList<QPair<QString, QString>> &pairs, JobState *s)
{
    JobResult result;
    QStringList failed;
    s->itemsTotal = int(pairs.size());
    for (const auto &p : pairs) s->total += sizeOf(p.first);
    s->counting = false;
    for (const auto &p : pairs) {
        if (s->cancel) break;
        const QString dir = QFileInfo(p.second).path();
        QDir().mkpath(dir);
        const QString to = dir + "/" + uniqueIn(dir, QFileInfo(p.second).fileName());
        if (origin::move(p.first, to) || (copyTree(p.first, to, s) && removeAny(p.first))) ++s->itemsDone;
        else if (!s->cancel) failed << QFileInfo(p.first).fileName();
    }
    result.stopped = s->cancel;
    if (s->cancel) result.message = tr("Stopped. %1 of %2 items went back.").arg(int(s->itemsDone)).arg(int(s->itemsTotal));
    else if (!failed.isEmpty()) result.message = tr("Couldn't move back %1.").arg(failed.join(", "));
    else result.message = pairs.size() == 1 ? tr("Moved back.") : tr("%1 items moved back.").arg(pairs.size());
    return result;
}
}
