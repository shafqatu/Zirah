// SPDX-License-Identifier: GPL-3.0-or-later
#include "trip.h"

#include "erase.h"
#include "tarstream.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSet>
#ifdef ZIRAH_TRAVEL_TESTHOOKS
#include <QDirIterator>
#endif

#include <algorithm>
#include <memory>
#include <utility>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace travel
{
namespace
{
QString tr(const char *text) { return QCoreApplication::translate("Travel", text); }
QString shown(const QByteArray &path) { return QString::fromUtf8(path); }
bool exists(const QByteArray &path) { struct stat st; return ::lstat(path.constData(), &st) == 0; }

/** A folder nobody may write to can't be moved, nor anything in or out of it: for a moment its owner may. */
struct Unlocked
{
    QByteArray path;
    mode_t mode = 0;
    explicit Unlocked(const QByteArray &p)
    {
        struct stat st;
        if (::lstat(p.constData(), &st) != 0 || !S_ISDIR(st.st_mode) || (st.st_mode & 0300) == 0300) return;
        mode = st.st_mode & 07777;
        if (::chmod(p.constData(), mode | 0300) == 0) path = p;
    }
    ~Unlocked() { if (!path.isEmpty()) ::chmod(path.constData(), mode); }
    Q_DISABLE_COPY(Unlocked)
};

int renameNew(const QByteArray &from, const QByteArray &to)
{
    auto move = [&] { return ::renameat2(AT_FDCWD, from.constData(), AT_FDCWD, to.constData(), RENAME_NOREPLACE) == 0 ? 0 : errno; };
    const int e = move();
    if (e != EACCES) return e;
    const Unlocked out(folderOf(from)), in(folderOf(to));
    Unlocked itself(from);
    const int again = move();
    if (again == 0 && !itself.path.isEmpty()) itself.path = to;
    return again;
}

/** Everything written to this folder is on its disk (or the error that kept it off), and let go from memory: what's read next comes from the disk itself. */
int readFromTheDisk(Disk &disk, const QByteArray &folder)
{
    if (const int e = disk.flush()) return e;
    Manifest m;
    QList<WalkProblem> p;
    walk(folderOf(folder), nameOf(folder), &m, &p);
    for (const Entry &e : m.entries) {
        if (e.type != 'f') continue;
        const int f = ::open((folderOf(folder) + '/' + e.path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (f < 0) continue;
        ::posix_fadvise(f, 0, 0, POSIX_FADV_DONTNEED);
        ::close(f);
    }
    return 0;
}

Outcome cantWriteTo(const QString &drive, int error) { return Outcome::bad(QStringLiteral("unreachable"), tr("“%1” can’t be written to (%2).").arg(drive, errorText(error))); }

QStringList few(const QStringList &all) { return all.mid(0, 5); }
}

void checkpoint(const char *name)
{
#ifdef ZIRAH_TRAVEL_TESTHOOKS
    // A file of the parcel that came back damaged (FOLDER:NAME)
    if (const QByteArray spoil = qgetenv("ZIRAH_TRAVEL_SPOIL"); !spoil.isEmpty() && !qstrcmp(name, "restored")) {
        const qsizetype at = spoil.lastIndexOf(':');
        for (QDirIterator i(QString::fromLocal8Bit(spoil.left(at)), {QString::fromLocal8Bit(spoil.mid(at + 1))}, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories); i.hasNext();)
            if (QFile f(i.next()); f.open(QIODevice::ReadWrite)) f.write("damage");
    }
    static const QByteArray want = qgetenv("ZIRAH_TRAVEL_KILL_AT");
    static QHash<QByteArray, int> seen;
    if (want.isEmpty()) return;
    const int n = ++seen[name];
    const QList<QByteArray> parts = want.split(':');
    if (parts.at(0) == name && (parts.size() < 2 ? n == 1 : n == parts.at(1).toInt())) ::kill(::getpid(), SIGKILL);
#else
    (void)name;
#endif
}

// ---- what's written down ----------------------------------------------------------------------------

QJsonObject Item::toJson() const { return {{"path", QString::fromLatin1(percent(path))}, {"yours", yours}, {"keep", keep}}; }
Item Item::fromJson(const QJsonObject &o) { return {unpercent(o.value("path").toString().toLatin1()), o.value("yours").toBool(true), o.value("keep").toBool()}; }

QJsonObject Place::toJson() const
{
    return {{"kind", kind}, {"label", label}, {"driveUuid", driveUuid}, {"driveFolder", driveFolder}, {"target", target}};
}
Place Place::fromJson(const QJsonObject &o)
{
    return {o.value("kind").toString(), o.value("label").toString(), o.value("driveUuid").toString(), o.value("driveFolder").toString(), o.value("target").toString()};
}

QJsonObject Job::toJson() const
{
    QJsonArray its;
    for (const Item &i : items) its.append(i.toJson());
    return {{"phase", phase}, {"step", step}, {"id", id}, {"name", name}, {"place", place.toJson()}, {"items", its}, {"left", left.toString(Qt::ISODate)},
            {"back", back.toString(Qt::ISODate)}, {"keepUntil", keepUntil.toString(Qt::ISODate)}, {"folders", folders}, {"passwordsHome", passwordsHome},
            {"passwordsHere", passwordsHere}, {"bytes", bytes}, {"files", files}, {"accounts", QJsonArray::fromStringList(accounts)},
            {"accountKeys", QJsonArray::fromStringList(accountKeys)}, {"come", QJsonArray::fromStringList(come)}, {"extra", extra}, {"report", report}};
}

Job Job::fromJson(const QJsonObject &o)
{
    auto strings = [&](const char *k) { QStringList l; for (const QJsonValue &v : o.value(QLatin1String(k)).toArray()) l << v.toString(); return l; };
    Job j;
    j.phase = o.value("phase").toString();
    j.step = o.value("step").toString();
    j.id = o.value("id").toString();
    j.name = o.value("name").toString();
    j.place = Place::fromJson(o.value("place").toObject());
    for (const QJsonValue &v : o.value("items").toArray()) j.items << Item::fromJson(v.toObject());
    j.left = QDate::fromString(o.value("left").toString(), Qt::ISODate);
    j.back = QDate::fromString(o.value("back").toString(), Qt::ISODate);
    j.keepUntil = QDate::fromString(o.value("keepUntil").toString(), Qt::ISODate);
    j.folders = o.value("folders").toInt();
    j.passwordsHome = o.value("passwordsHome").toInt();
    j.passwordsHere = o.value("passwordsHere").toInt();
    j.bytes = o.value("bytes").toInteger();
    j.files = o.value("files").toInteger();
    j.accounts = strings("accounts");
    j.accountKeys = strings("accountKeys");
    j.come = strings("come");
    j.extra = o.value("extra").toObject();
    j.report = o.value("report").toObject();
    return j;
}

Trip::Trip(QByteArray home, QByteArray base, Helpers *helpers) : m_home(std::move(home)), m_base(std::move(base)), m_helpers(helpers)
{
    while (m_home.size() > 1 && m_home.endsWith('/')) m_home.chop(1);
}
Trip::~Trip() = default;

bool Trip::load()
{
    EraseStats s;
    if (exists(at("job.old"))) eraseTree(at("job.old"), &s);
    bool ok = false;
    const QByteArray text = readFile(at("job.json"), &ok, 16 * 1024 * 1024);
    job = ok ? Job::fromJson(QJsonDocument::fromJson(text).object()) : Job();
    return !job.phase.isEmpty();
}

bool Trip::save(QString *why)
{
    if (!makeFolders(m_base)) { if (why) *why = errorText(errno); return false; }
    ::chmod(m_base.constData(), 0700);
    // The old one named folders: it's written over, not only dropped
    EraseStats s;
    if (exists(at("job.old"))) eraseTree(at("job.old"), &s);
    const bool had = ::link(at("job.json").constData(), at("job.old").constData()) == 0;
    if (!writeFile(at("job.json"), QJsonDocument(job.toJson()).toJson(), 0600, why)) return false;
    if (had) eraseTree(at("job.old"), &s);
    if (onJob) onJob();
    return true;
}

bool Trip::step(const char *name, QString *why)
{
    // What a step says is done has to be on the disk before the step is: a power cut leaves what the disk has,
    // not what memory had. All that was written and moved, by the keyring and the other services too.
    for (const QByteArray &disk : QList<QByteArray>{m_home} + (m_helpers ? m_helpers->places() : QList<QByteArray>())) {
        if (const int e = Disk(disk).flush()) { if (why) *why = errorText(e); return false; }
    }
    const QString was = std::exchange(job.step, QLatin1String(name));
    if (!save(why)) { job.step = was; return false; }
    checkpoint(name);
    return true;
}

Outcome Trip::cantWrite(const QString &why) const { return Outcome::bad(QStringLiteral("other"), tr("This computer’s disk can’t be written to: %1").arg(why)); }

void Trip::tell(const QString &step, qint64 done, qint64 total, qint64 filesDone, qint64 files)
{
    if (onProgress) onProgress({step, done, total, filesDone, files});
}

void Trip::forget()
{
    EraseStats s;
    for (const char *n : {"parcel", "seal", "manifest", "manifest.new", "job.json", "job.json.new", "job.old"})
        if (exists(at(n))) eraseTree(at(n), &s);
    job = {};
    if (onJob) onJob();
}

// ---- packing ----------------------------------------------------------------------------------------

Outcome Trip::check(const QList<Item> &items, Manifest *manifest) const
{
    Manifest own;
    Manifest *m = manifest ? manifest : &own;
    *m = {};
    QList<WalkProblem> problems;
    QList<QByteArray> seen;
    for (const Item &i : items) {
        const QByteArray p = '/' + i.path + '/';
        if (i.path.isEmpty() || i.path.startsWith('/') || p.contains("/../") || p.contains("/./") || p.contains("//"))
            return Outcome::bad(QStringLiteral("other"), tr("“%1” can’t be packed.").arg(shown(i.path)));
        if (p.startsWith(m_base.mid(m_home.size()) + '/') || (m_base.mid(m_home.size()) + '/').startsWith(p))
            return Outcome::bad(QStringLiteral("other"), tr("“%1” can’t be packed: Zirah keeps the trip itself in there.").arg(shown(i.path)));
        for (const QByteArray &other : std::as_const(seen))
            if (p.startsWith(other) || other.startsWith(p)) return Outcome::bad(QStringLiteral("other"), tr("“%1” is in the house twice.").arg(shown(i.path)));
        seen << p;
        // No part of the way there may be a link: the folder itself goes, not what a link points at
        for (QByteArray up = i.path; !up.isEmpty(); up = folderOf(up)) {
            struct stat st;
            if (::lstat((m_home + '/' + up).constData(), &st) != 0) {
                if (i.yours) return Outcome::bad(QStringLiteral("missing"), tr("“%1” isn’t there any more.").arg(shown(i.path)));
                break;
            }
            if (S_ISLNK(st.st_mode)) return Outcome::bad(QStringLiteral("other"), tr("“%1” is only a link to somewhere else. Pack the folder it points to.").arg(shown(up)));
        }
        walk(m_home, i.path, m, &problems, [this] { return stopped.load(); });
    }
    if (stopped) return Outcome::bad(QStringLiteral("stopped"), tr("It was stopped."));
    if (!problems.isEmpty()) {
        QStringList names;
        for (const WalkProblem &p : std::as_const(problems)) names << shown(p.path);
        return Outcome::bad(QStringLiteral("unreadable"), problems.first().error == EXDEV ? tr("Another disk is inside “%1”. Pack folders without it.").arg(names.first())
                                                        : tr("“%1” can’t be read, so it can’t be packed either (%2).").arg(names.first(), errorText(problems.first().error)), few(names));
    }
    return Outcome::good();
}

Outcome Trip::pack(const Store &store, const QByteArray &password)
{
    if (job.phase == QLatin1String("leaving") || job.phase == QLatin1String("sweeping")) return goOn();
    if (!job.phase.isEmpty() && job.phase != QLatin1String("packing")) return Outcome::bad(QStringLiteral("other"), tr("There’s a trip already."));
    QString why;
    if (job.id.isEmpty()) job.id = QString::number(QRandomGenerator::system()->generate64(), 36).rightJustified(13, u'0').left(12);
    job.phase = QStringLiteral("packing");
    if (!step("copying", &why)) return cantWrite(why);

    if (store.local()) {
        const QByteArray up = folderOf(store.folder);
        if (!makeFolders(up, 0755)) return Outcome::bad(QStringLiteral("other"), tr("“%1” can’t be written to (%2).").arg(job.place.label, errorText(errno)));
    }
    Restic restic(store, password);
    restic.stop = [this] { return stopped.load(); };

    // The parcel is made again each time: what's in it may have changed since
    EraseStats s;
    if (exists(at("parcel"))) eraseTree(at("parcel"), &s);
    if (!makeFolders(at("parcel"))) return cantWrite(errorText(errno));
    Outcome o = m_helpers->passwordsOut(at("parcel/passwords"), restic.password(), &job);
    if (!o.ok) return o;
    o = m_helpers->collect(at("parcel"), &job);
    if (!o.ok) return o;
    if (!save(&why)) return cantWrite(why);
    checkpoint("parcel");

    Manifest first;
    o = check(job.items, &first);
    if (!o.ok) return o;
    if (store.local()) {
        struct statvfs v;
        const qint64 need = first.bytes() + first.bytes() / 50 + 64 * 1024 * 1024;
        if (::statvfs(folderOf(store.folder).constData(), &v) == 0 && !exists(store.folder + "/config") && qint64(v.f_bavail) * qint64(v.f_frsize) < need)
            return Outcome::bad(QStringLiteral("full"), tr("“%1” hasn’t enough free space for all of this.").arg(job.place.label));
    }

    QString kind;
    Run r = restic.lines({QStringLiteral("cat"), QStringLiteral("config")});
    if (r.code == 10 || (!r.ok() && Restic::explain(r, &kind).size() && kind == QLatin1String("missing"))) {
        r = restic.lines({QStringLiteral("init"), QStringLiteral("--json")});
        checkpoint("init");
    } else if (r.ok()) {
        restic.lines({QStringLiteral("unlock"), QStringLiteral("--remove-all")});      // a lock of ours from before a power cut
    }
    // Its card: how a computer knows a trip's copy on a drive without the password (storesOn)
    if (const QByteArray card = folderOf(store.folder) + "/" + nameOf(store.folder) + ".json"; r.ok() && store.local() && !exists(card))
        writeFile(card, QJsonDocument(QJsonObject{{"format", "zirah-travel-store"}, {"version", 1}, {"id", QString::fromUtf8(nameOf(store.folder))}, {"sealed", QDate::currentDate().toString(Qt::ISODate)}}).toJson(), 0644);
    if (!r.ok()) {
        const QString words = Restic::explain(r, &kind);
        return Outcome::bad(kind, kind == QLatin1String("password") ? tr("This trip was begun with another password.") : tr("“%1”: %2").arg(job.place.label, words));
    }

    for (int again = 0;; ++again) {
        o = copyAndCompare(restic);
        if (!o.ok) return o;
        o = sealList(restic);
        if (!o.ok) return o;
        if (!second.folder.isEmpty()) {
            o = copyStore(store);
            if (!o.ok) return o;
        }

        // Every byte has been read back. From here on the store isn't needed, nor the password.
        if (!writeFile(at("manifest"), m_manifest.toText(), 0600, &why)) return cantWrite(why);
        job.phase = QStringLiteral("leaving");
        if (!step("compared", &why)) { job.phase = QStringLiteral("packing"); return cantWrite(why); }
        o = goOn();
        // A file changed between the comparing and the taking off: everything is back in its place; once more
        if (!o.ok && o.kind == QLatin1String("changing") && job.phase == QLatin1String("packing") && again < 3) continue;
        return o;
    }
}

Outcome Trip::copyAndCompare(Restic &restic)
{
    QStringList paths;
    for (const Item &i : std::as_const(job.items)) if (exists(m_home + '/' + i.path)) paths << QString::fromLocal8Bit(m_home + '/' + i.path);
    paths << QString::fromLocal8Bit(at("parcel"));
    QList<Item> all = job.items;
    const QByteArray parcel = at("parcel").mid(m_home.size() + 1);

    Manifest known;
    for (int round = 1;; ++round) {
        if (stopped) return Outcome::bad(QStringLiteral("stopped"), tr("It was stopped."));
        job.extra.remove("snapshot");
        QString snapshot;
        QString unread;
        Disk drive(restic.store().folder);
        // --one-file-system: never into another disk; a folder that can't be read ends it (exit code 3)
        Run r = restic.lines(QStringList{QStringLiteral("backup"), QStringLiteral("--json"), QStringLiteral("--one-file-system"), QStringLiteral("--host"), QStringLiteral("zirah"),
                                         QStringLiteral("--tag"), QStringLiteral("files"), QStringLiteral("--")} + paths,
                             [&](const QJsonObject &o) {
                                 const QString t = o.value("message_type").toString();
                                 if (t == QLatin1String("status")) tell(QStringLiteral("copying"), o.value("bytes_done").toInteger(), o.value("total_bytes").toInteger(), o.value("files_done").toInteger(), o.value("total_files").toInteger());
                                 else if (t == QLatin1String("summary")) snapshot = o.value("snapshot_id").toString();
                                 else if (t == QLatin1String("error") && unread.isEmpty()) unread = o.value("item").toString();
                             });
        checkpoint("copied");
        if (r.code == 3) return Outcome::bad(QStringLiteral("unreadable"), tr("“%1” can’t be read, so it can’t be packed either (%2).").arg(unread, r.errors.trimmed().section(u'\n', 0, 0)), {unread});
        if (!r.ok() || snapshot.isEmpty()) {
            QString kind;
            const QString words = Restic::explain(r, &kind);
            return Outcome::bad(kind, tr("“%1”: %2").arg(job.place.label, words));
        }
        job.extra.insert("snapshot", snapshot);

        // What's here now, with what an earlier round already compared
        auto scan = [&]() -> Outcome {
            Manifest now;
            Outcome o = check(job.items, &now);
            if (!o.ok) return o;
            QList<WalkProblem> problems;
            walk(m_home, parcel, &now, &problems);
            if (!problems.isEmpty()) return Outcome::bad(QStringLiteral("other"), errorText(problems.first().error));
            for (Entry &e : now.entries) {
                const Entry *k = known.at(e.path);
                if (k && k->compared && k->type == e.type && k->size == e.size && k->mtime == e.mtime && k->ctime == e.ctime && k->ino == e.ino) {
                    e.compared = true;
                    if (e.type == 'f') e.hash = k->hash;
                }
                if (e.type == 'o') e.compared = true;          // a pipe or a socket: there's nothing in it
            }
            known = std::move(now);
            return Outcome::good();
        };
        auto pending = [&](qint64 *bytes) {
            QStringList names;
            for (const Entry &e : known.entries) if (!e.compared) { names << shown(e.path); if (bytes) *bytes += e.size; }
            return names;
        };
        Outcome o = scan();
        if (!o.ok) return o;
        if (const int e = restic.store().local() ? readFromTheDisk(drive, restic.store().folder) : 0) return cantWriteTo(job.place.label, e);
        qint64 bytes = 0;
        pending(&bytes);
        o = round == 1 || bytes > 512LL * 1024 * 1024 ? compareAll(restic, snapshot, &known) : compareSome(restic, snapshot, &known);
        if (!o.ok) return o;
        checkpoint("compared-round");
        // Files that changed while they were copied or compared go round again
        o = scan();
        if (!o.ok) return o;
        const QStringList left = pending(nullptr);
        if (left.isEmpty()) break;
        if (round >= 6) return Outcome::bad(QStringLiteral("changing"), tr("“%1” keeps changing. Close the programs that use it, then try again.").arg(left.first()), few(left));
    }
    m_manifest = std::move(known);
    qint64 bytes = 0, files = 0;
    for (const Entry &e : m_manifest.entries) {
        if (e.type != 'f') continue;
        for (const Item &i : std::as_const(job.items))
            if (i.yours && (e.path == i.path || e.path.startsWith(i.path + '/'))) { bytes += e.size; ++files; break; }
    }
    job.bytes = bytes;
    job.files = files;
    return Outcome::good();
}

Outcome Trip::compareAll(Restic &restic, const QString &snapshot, Manifest *m)
{
    const qint64 total = m->bytes(), files = m->files();
    const QByteArray prefix = m_home.mid(1) + '/';
    const int home = ::open(m_home.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (home < 0) return cantWrite(errorText(errno));
    qint64 done = 0, filesDone = 0;
    Entry *entry = nullptr;
    int fd = -1;
    bool same = false;
    qint64 at = 0;
    QMap<QByteArray, QByteArray> xattrs;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const std::unique_ptr<char[]> mine(new char[1 << 20]);
    QElapsedTimer told;
    told.start();
    auto userOnly = [](const QMap<QByteArray, QByteArray> &x) {
        QMap<QByteArray, QByteArray> out;
        for (auto it = x.cbegin(); it != x.cend(); ++it) if (it.key().startsWith("user.")) out.insert(it.key(), it.value());
        return out;
    };
    TarStream tar;
    tar.onHeader = [&](const TarStream::Header &h) {
        entry = nullptr;
        same = false;
        if (!h.path.startsWith(prefix)) return true;                   // the folders above
        Entry *e = m->at(h.path.mid(prefix.size()));
        if (!e || e->type != h.type) return true;
        if (e->type == 'd') { e->compared = userOnly(h.xattrs) == e->xattrs; return true; }
        if (e->type == 'l') { e->compared = unpercent(e->hash) == h.target; return true; }
        if (e->type != 'f') return true;
        entry = e;
        struct stat st;
        fd = ::openat(home, e->path.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
        same = fd >= 0 && ::fstat(fd, &st) == 0 && unchanged(*e, st) && h.size == e->size && userOnly(h.xattrs) == e->xattrs;
        at = 0;
        hash.reset();
        return true;
    };
    tar.onData = [&](const char *data, qint64 size) {
        done += size;
        for (qint64 i = 0; entry && same && i < size;) {
            const ssize_t n = ::pread(fd, mine.get(), size_t(std::min<qint64>(size - i, 1 << 20)), at + i);
            if (n <= 0 || ::memcmp(mine.get(), data + i, size_t(n)) != 0) { same = false; break; }
            i += n;
        }
        if (same) hash.addData(QByteArrayView(data, size));
        at += size;
        if (told.elapsed() > 200) { told.restart(); tell(QStringLiteral("comparing"), done, total, filesDone, files); }
        return !stopped.load();
    };
    tar.onEnd = [&] {
        if (entry) {
            struct stat st;
            if (same && at == entry->size && ::fstat(fd, &st) == 0 && unchanged(*entry, st)) {
                entry->hash = hash.result().toHex();
                entry->compared = true;
                ++filesDone;
                checkpoint("comparing");
            }
        }
        if (fd >= 0) ::close(fd);
        fd = -1;
        entry = nullptr;
        return true;
    };
    tell(QStringLiteral("comparing"), 0, total, 0, files);
    const Run r = restic.run({QStringLiteral("dump"), QStringLiteral("--archive"), QStringLiteral("tar"), snapshot, QStringLiteral("/")},
                             [&](const char *data, qint64 size) { return tar.feed(data, size); });
    if (fd >= 0) ::close(fd);
    ::close(home);
    if (stopped) return Outcome::bad(QStringLiteral("stopped"), tr("It was stopped."));
    if (!r.ok() || !tar.complete()) {
        QString kind;
        const QString words = Restic::explain(r, &kind);
        // It gave back something other than what was put there
        if (r.code == -2 || r.ok() || kind == QLatin1String("damaged") || kind == QLatin1String("other"))
            return Outcome::bad(QStringLiteral("damaged"), tr("“%1” didn’t give back what was put on it. Use another drive: nothing has left this computer.").arg(job.place.label));
        return Outcome::bad(kind, tr("“%1”: %2").arg(job.place.label, words));
    }
    tell(QStringLiteral("comparing"), total, total, filesDone, files);
    return Outcome::good();
}

Outcome Trip::compareSome(Restic &restic, const QString &snapshot, Manifest *m)
{
    // Folders and links: from the store's own list
    QHash<QByteArray, QPair<QString, QByteArray>> listed;
    const QByteArray prefix = m_home + '/';
    Run r = restic.lines({QStringLiteral("ls"), QStringLiteral("--json"), snapshot}, [&](const QJsonObject &o) {
        const QByteArray p = o.value("path").toString().toUtf8();
        if (p.startsWith(prefix)) listed.insert(p.mid(prefix.size()), {o.value("type").toString(), o.value("linktarget").toString().toUtf8()});
    });
    if (!r.ok()) return Outcome::bad(QStringLiteral("damaged"), tr("“%1” didn’t give back what was put on it. Use another drive: nothing has left this computer.").arg(job.place.label));
    qint64 total = 0, done = 0, files = 0, filesDone = 0;
    for (const Entry &e : m->entries) if (!e.compared && e.type == 'f') { total += e.size; ++files; }
    for (Entry &e : m->entries) {
        if (stopped) return Outcome::bad(QStringLiteral("stopped"), tr("It was stopped."));
        if (e.compared) continue;
        if (e.type == 'd') { e.compared = listed.value(e.path).first == QLatin1String("dir"); continue; }
        if (e.type == 'l') { e.compared = listed.value(e.path).first == QLatin1String("symlink") && listed.value(e.path).second == unpercent(e.hash); continue; }
        if (e.type != 'f') continue;
        struct stat st;
        const int fd = ::open((prefix + e.path).constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
        if (fd < 0 || ::fstat(fd, &st) != 0 || !unchanged(e, st)) { if (fd >= 0) ::close(fd); continue; }   // gone or changed: the next round sees
        QCryptographicHash hash(QCryptographicHash::Sha256);
        qint64 at = 0;
        bool same = true;
        const std::unique_ptr<char[]> mine(new char[1 << 20]);
        r = restic.run({QStringLiteral("dump"), snapshot, QString::fromLocal8Bit(prefix + e.path)}, [&](const char *data, qint64 size) {
            for (qint64 i = 0; same && i < size;) {
                const ssize_t n = ::pread(fd, mine.get(), size_t(std::min<qint64>(size - i, 1 << 20)), at + i);
                if (n <= 0 || ::memcmp(mine.get(), data + i, size_t(n)) != 0) same = false;
                else i += n;
            }
            if (same) hash.addData(QByteArrayView(data, size));
            at += size;
            done += size;
            tell(QStringLiteral("comparing"), done, total, filesDone, files);
            return same;
        });
        if (r.ok() && same && at == e.size && ::fstat(fd, &st) == 0 && unchanged(e, st)) {
            e.hash = hash.result().toHex();
            e.compared = true;
            ++filesDone;
        }
        ::close(fd);
    }
    return Outcome::good();
}

Outcome Trip::sealList(Restic &restic)
{
    QString why;
    EraseStats s;
    if (exists(at("seal"))) eraseTree(at("seal"), &s);
    if (!makeFolders(at("seal"))) return cantWrite(errorText(errno));
    QJsonObject about = job.toJson();
    about.insert("home", QString::fromLatin1(percent(m_home)));
    about.insert("parcel", QString::fromLatin1(percent(at("parcel").mid(m_home.size() + 1))));
    const QByteArray list = m_manifest.toText(), aboutText = QJsonDocument(about).toJson();
    if (!writeFile(at("seal/manifest"), list, 0600, &why) || !writeFile(at("seal/about.json"), aboutText, 0600, &why)) return cantWrite(why);
    QString snapshot;
    Disk drive(restic.store().folder);
    Run r = restic.lines({QStringLiteral("backup"), QStringLiteral("--json"), QStringLiteral("--host"), QStringLiteral("zirah"), QStringLiteral("--tag"), QStringLiteral("list"),
                          QStringLiteral("--"), QString::fromLocal8Bit(at("seal"))},
                         [&](const QJsonObject &o) { if (o.value("message_type").toString() == QLatin1String("summary")) snapshot = o.value("snapshot_id").toString(); });
    checkpoint("list");
    const int unwritten = restic.store().local() ? readFromTheDisk(drive, restic.store().folder) : 0;
    bool ok = r.ok() && !snapshot.isEmpty() && !unwritten;
    for (const auto &[name, text] : {std::pair<const char *, QByteArray>{"seal/manifest", list}, {"seal/about.json", aboutText}}) {
        if (!ok) break;
        QByteArray back;
        r = restic.run({QStringLiteral("dump"), snapshot, QString::fromLocal8Bit(at(name))}, [&](const char *d, qint64 n) { back.append(d, n); return true; });
        ok = r.ok() && back == text;
    }
    eraseTree(at("seal"), &s);
    if (stopped) return Outcome::bad(QStringLiteral("stopped"), tr("It was stopped."));
    if (ok) return Outcome::good();
    if (unwritten) return cantWriteTo(job.place.label, unwritten);
    QString kind;
    const QString words = Restic::explain(r, &kind);
    if (r.ok() || kind == QLatin1String("damaged")) return Outcome::bad(QStringLiteral("damaged"), tr("“%1” didn’t give back what was put on it. Use another drive: nothing has left this computer.").arg(job.place.label));
    return Outcome::bad(kind, tr("“%1”: %2").arg(job.place.label, words));
}

// The sealed copy on a second drive too: the same files, each read back from there and compared.
// They're named after what's in them, so what's there from before a power cut is kept if it's whole.
Outcome Trip::copyStore(const Store &from)
{
    const QString label = job.extra.value("second").toObject().value("label").toString();
    auto problem = [&](int e) { return Outcome::bad(e == ENOSPC || e == EDQUOT ? QStringLiteral("full") : QStringLiteral("unreachable"),
                                                    e == ENOSPC || e == EDQUOT ? tr("“%1” hasn’t enough free space for all of this.").arg(label) : tr("“%1” can’t be written to (%2).").arg(label, errorText(e))); };
    const QByteArray to = second.folder;
    if (!makeFolders(to, 0755)) return problem(errno);
    Disk drive(to);
    Manifest m;
    QList<WalkProblem> p;
    walk(folderOf(from.folder), nameOf(from.folder), &m, &p);
    const qint64 total = m.bytes() * 2;
    qint64 done = 0, filesDone = 0;
    const QByteArray top = folderOf(from.folder), upTo = folderOf(to);
    QHash<QByteArray, QByteArray> hashes;
    for (const Entry &e : m.entries) {
        if (stopped) return Outcome::bad(QStringLiteral("stopped"), tr("It was stopped."));
        const QByteArray a = top + '/' + e.path, b = to + e.path.mid(nameOf(from.folder).size());
        if (e.type == 'd') { if (!makeFolders(b, 0755)) return problem(errno); continue; }
        if (e.type != 'f' || e.path.startsWith(nameOf(from.folder) + "/locks/")) continue;
        const int in = ::open(a.constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (in < 0) return Outcome::bad(QStringLiteral("unreachable"), tr("“%1” can’t be read (%2).").arg(job.place.label, errorText(errno)));
        struct stat st;
        const bool there = ::lstat(b.constData(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size == e.size;
        QCryptographicHash sha(QCryptographicHash::Sha256);
        const QByteArray part = upTo + "/." + nameOf(to) + ".part";
        const int out = there ? -1 : ::open(part.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
        int error = !there && out < 0 ? errno : 0;
        QByteArray buffer(1024 * 1024, Qt::Uninitialized);
        while (!error) {
            const ssize_t n = ::read(in, buffer.data(), size_t(buffer.size()));
            if (n < 0) { error = errno; break; }
            if (n == 0) break;
            sha.addData(QByteArrayView(buffer.constData(), n));
            for (ssize_t i = 0; out >= 0 && i < n && !error;) {
                const ssize_t w = ::write(out, buffer.constData() + i, size_t(n - i));
                if (w < 0) error = errno; else i += w;
            }
            done += n;
            tell(QStringLiteral("second"), done, total, filesDone, m.files());
        }
        ::close(in);
        if (out >= 0) {
            if (!error && ::fdatasync(out) != 0) error = errno;
            ::close(out);
            if (!error && ::rename(part.constData(), b.constData()) != 0) error = errno;
            if (error) ::unlink(part.constData());
        }
        if (error) return problem(error);
        hashes.insert(b, sha.result().toHex());
        ++filesDone;
        checkpoint("second");
    }
    const QByteArray card = top + '/' + nameOf(from.folder) + ".json";
    if (!writeFile(upTo + '/' + nameOf(to) + ".json", readFile(card), 0644)) return problem(errno);
    if (const int e = readFromTheDisk(drive, to)) return problem(e);
    for (auto it = hashes.cbegin(); it != hashes.cend(); ++it) {
        if (stopped) return Outcome::bad(QStringLiteral("stopped"), tr("It was stopped."));
        qint64 size = 0;
        if (hashFile(it.key(), &size) == it.value()) { done += size; tell(QStringLiteral("second"), done, total, filesDone, m.files()); continue; }
        ::unlink(it.key().constData());                  // (copied again next time)
        return Outcome::bad(QStringLiteral("damaged"), tr("“%1” didn’t give back what was put on it. Use another drive: nothing has left this computer.").arg(label));
    }
    return Outcome::good();
}

// ---- off this computer ------------------------------------------------------------------------------

Outcome Trip::goOn()
{
    QString why;
    if (job.phase == QLatin1String("leaving") && (job.step == QLatin1String("compared") || job.step == QLatin1String("moving") || job.step == QLatin1String("checking"))) {
        bool ok = false;
        if (!Manifest::fromText(readFile(at("manifest"), &ok), &m_manifest) || !ok) {
            // Without the list nothing is taken away: everything back in its place, and from the start
            const Outcome o = moveBack();
            return o.ok ? Outcome::bad(QStringLiteral("changing"), tr("It has to be compared once more. Nothing has left this computer.")) : o;
        }
        const Outcome o = takeOff();
        if (!o.ok) return o;
    }
    if (job.phase == QLatin1String("leaving")) {
        const Outcome o = finishLeaving();
        if (!o.ok) return o;
    }
    if (job.phase == QLatin1String("sweeping")) {
        const bool swept = m_helpers->sweep([this](qint64 done, qint64 total) { tell(QStringLiteral("sweeping"), done, total); }, [this] { return false; });
        checkpoint("swept");
        if (swept) job.extra.remove("unswept");
        else job.extra.insert("unswept", true);
        job.phase = QStringLiteral("away");
        if (!step("away", &why)) { job.phase = QStringLiteral("sweeping"); return cantWrite(why); }
    }
    if (job.phase == QLatin1String("packing")) return Outcome::bad(QStringLiteral("password"), tr("Type the trip password to go on. Nothing has left this computer."));
    return Outcome::good();
}

Outcome Trip::takeOff()
{
    QString why;
    if (!makeFolders(at("leaving")) || !step("moving", &why)) return cantWrite(why.isEmpty() ? errorText(errno) : why);
    for (int i = 0; i < job.items.size(); ++i) {
        const QByteArray from = m_home + '/' + job.items.at(i).path, to = at("leaving") + '/' + QByteArray::number(i);
        if (exists(to)) continue;
        const int e = renameNew(from, to);
        if (e != 0 && e != ENOENT) {
            const Outcome back = moveBack();
            if (!back.ok) return back;
            return Outcome::bad(QStringLiteral("other"), tr("“%1” can’t be taken off (%2). Nothing has left this computer.").arg(shown(job.items.at(i).path), errorText(e)));
        }
        syncFolder(folderOf(from));
        checkpoint("moved");
    }
    syncFolder(at("leaving"));
    if (!step("checking", &why)) return cantWrite(why);

    // Nobody has written to them since they were compared, and nobody is about to
    QStringList changed, busy;
    for (int i = 0; i < job.items.size(); ++i) {
        const QByteArray slot = QByteArray::number(i), path = job.items.at(i).path;
        if (!exists(at("leaving") + '/' + slot)) continue;
        Manifest now;
        QList<WalkProblem> problems;
        walk(at("leaving"), slot, &now, &problems);
        for (const WalkProblem &p : std::as_const(problems)) changed << shown(path + p.path.mid(slot.size()));
        for (const Entry &e : now.entries) {
            const QByteArray was = path + e.path.mid(slot.size());
            const Entry *m = m_manifest.at(was);
            // Moving it changed its own ctime (the top one's): the rest must be exactly as compared
            const bool top = e.path == slot;
            const bool same = m && m->type == e.type && (e.type == 'd' || e.type == 'o' || (m->ino == e.ino && m->size == e.size && m->mtime == e.mtime && (top || m->ctime == e.ctime)))
                              && (e.type != 'l' || m->hash == e.hash);
            if (!same) { changed << shown(was); continue; }
            if (e.type != 'f') continue;
            const int fd = ::open((at("leaving") + '/' + e.path).constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
            if (fd < 0) { changed << shown(was); continue; }
            if (inUse(fd, false)) busy << shown(was);
            ::close(fd);
        }
    }
    if (!changed.isEmpty() || !busy.isEmpty()) {
        const Outcome back = moveBack();
        if (!back.ok) return back;
        if (!busy.isEmpty()) return Outcome::bad(QStringLiteral("busy"), tr("“%1” is open in a program. Close it, then try again: nothing has left this computer.").arg(busy.first()), few(busy));
        return Outcome::bad(QStringLiteral("changing"), tr("“%1” changed at the last moment, so it’s copied and compared once more. Nothing has left this computer.").arg(changed.first()), few(changed));
    }
    job.left = QDate::currentDate();
    job.extra.insert("leftAt", QDateTime::currentSecsSinceEpoch());
    if (!step("gone", &why)) {                          // not written down, not gone
        job.step = QStringLiteral("checking");
        const Outcome back = moveBack();
        return back.ok ? cantWrite(why) : back;
    }
    return Outcome::good();
}

Outcome Trip::moveBack()
{
    QString why;
    QJsonObject nobody;
    for (int i = 0; i < job.items.size(); ++i) {
        const QByteArray from = at("leaving") + '/' + QByteArray::number(i), to = m_home + '/' + job.items.at(i).path;
        if (!exists(from)) continue;
        makeFolders(folderOf(to), 0755);
        if (!placeOne(from, to, job.items.at(i), &nobody, &why))
            return Outcome::bad(QStringLiteral("other"), tr("“%1” is in %2 and couldn’t be put back: %3").arg(shown(job.items.at(i).path), shown(from), why));
        syncFolder(folderOf(to));
    }
    ::rmdir(at("leaving").constData());
    job.phase = QStringLiteral("packing");
    if (!step("copying", &why)) return cantWrite(why);
    return Outcome::good();
}

Outcome Trip::finishLeaving()
{
    QString why;
    auto reached = [this](const char *name) {
        static const QStringList order{QStringLiteral("gone"), QStringLiteral("passwords"), QStringLiteral("traces"), QStringLiteral("removing"), QStringLiteral("tidying")};
        return order.indexOf(job.step) >= order.indexOf(QLatin1String(name));
    };
    if (!reached("passwords")) {
        for (int i = 0; i < job.items.size(); ++i) {
            const QByteArray path = m_home + '/' + job.items.at(i).path;
            struct stat was;
            if (!job.items.at(i).keep || ::mkdir(path.constData(), 0755) != 0) continue;
            // As open to others as it was (the engine makes everything for its owner only)
            if (::lstat((at("leaving") + '/' + QByteArray::number(i)).constData(), &was) == 0 && S_ISDIR(was.st_mode)) ::chmod(path.constData(), was.st_mode & 07777);
        }
        tell(QStringLiteral("removing"), 0, job.bytes);
        const Outcome o = m_helpers->passwordsForget(job);
        if (!o.ok) return o;
        if (!step("passwords", &why)) return cantWrite(why);
    }
    if (!reached("traces")) {
        const Outcome o = m_helpers->clear(at("parcel"), job);
        if (!o.ok) return o;
        if (!o.kind.isEmpty()) job.extra.insert("notCleared", o.kind);
        if (!step("traces", &why)) return cantWrite(why);
    }
    if (!reached("removing") && !step("removing", &why)) return cantWrite(why);
    if (!reached("tidying")) {
        EraseStats s;
        qint64 done = 0;
        QElapsedTimer told;
        told.start();
        Manifest left;
        QList<WalkProblem> problems;
        walk(m_base, "leaving", &left, &problems);
        const qint64 total = left.bytes();
        if (exists(at("leaving"))
            && !eraseTree(at("leaving"), &s, [&](qint64 n) {
                   done += n;
                   checkpoint("erasing");
                   if (told.elapsed() > 200) { told.restart(); tell(QStringLiteral("removing"), done, total); }
               })) {
            QStringList names;
            for (const WalkProblem &p : std::as_const(s.problems)) names << shown(p.path);
            return Outcome::bad(QStringLiteral("other"), tr("“%1” couldn’t be taken off this computer (%2). Everything is sealed; Zirah will try again.")
                                                             .arg(names.value(0), s.problems.isEmpty() ? QString() : errorText(s.problems.first().error)), few(names));
        }
        if (s.sharedElsewhere) job.extra.insert("elsewhere", s.sharedElsewhere);
        if (s.moved) job.extra.insert("moved", s.moved);
        if (!step("tidying", &why)) return cantWrite(why);
    }
    EraseStats s;
    for (const char *n : {"parcel", "manifest", "manifest.new", "seal"})
        if (exists(at(n))) eraseTree(at(n), &s);
    // From now on it names nothing that stayed at home
    job.items.clear();
    job.accountKeys.clear();
    job.come.clear();
    job.extra.remove("snapshot");
    job.extra.remove("traces");
    job.phase = QStringLiteral("sweeping");
    if (!step("sweeping", &why)) { job.phase = QStringLiteral("leaving"); return cantWrite(why); }
    return Outcome::good();
}

// ---- home again -------------------------------------------------------------------------------------

Outcome Trip::readStore(const Store &store, const QByteArray &password)
{
    Restic restic(store, password);
    restic.stop = [this] { return stopped.load(); };
    QString snapshot, folder;
    qint64 newest = -1;
    QByteArray text;
    Run r = restic.run({QStringLiteral("snapshots"), QStringLiteral("--no-lock"), QStringLiteral("--json"), QStringLiteral("--tag"), QStringLiteral("list")},
                       [&](const char *d, qint64 n) { text.append(d, n); return true; });
    if (r.ok()) {
        const QJsonArray all = QJsonDocument::fromJson(text).array();
        for (const QJsonValue &v : all) {
            const qint64 t = QDateTime::fromString(v.toObject().value("time").toString(), Qt::ISODateWithMs).toMSecsSinceEpoch();
            if (t < newest) continue;
            newest = t;
            snapshot = v.toObject().value("id").toString();
            folder = v.toObject().value("paths").toArray().at(0).toString();
        }
    }
    if (!r.ok() || snapshot.isEmpty()) {
        QString kind;
        const QString words = Restic::explain(r, &kind);
        if (r.ok()) return Outcome::bad(QStringLiteral("missing"), tr("This trip was never sealed all the way: nothing left the computer it came from."));
        return Outcome::bad(kind, kind == QLatin1String("password") ? words : tr("“%1”: %2").arg(job.place.label, words));
    }
    QByteArray list, aboutText;
    for (const auto &[name, into] : {std::pair<const char *, QByteArray *>{"/manifest", &list}, {"/about.json", &aboutText}}) {
        r = restic.run({QStringLiteral("dump"), QStringLiteral("--no-lock"), snapshot, folder + QLatin1String(name)}, [&](const char *d, qint64 n) { into->append(d, n); return true; });
        if (!r.ok()) return Outcome::bad(QStringLiteral("damaged"), tr("The list of what’s inside can’t be read from “%1”.").arg(job.place.label));
    }
    const QJsonObject about = QJsonDocument::fromJson(aboutText).object();
    if (!Manifest::fromText(list, &m_manifest) || about.value("parcel").toString().isEmpty())
        return Outcome::bad(QStringLiteral("damaged"), tr("The list of what’s inside can’t be read from “%1”.").arg(job.place.label));
    const Job there = Job::fromJson(about);
    if (job.id.isEmpty()) {                              // another computer: what the store says, where it was found
        const Place here = job.place;
        job = there;
        if (!here.kind.isEmpty()) {
            // Opened from the second drive: the first one is the other one now
            const Place second = Place::fromJson(there.extra.value("second").toObject());
            if (!here.driveUuid.isEmpty() && second.driveUuid == here.driveUuid && there.place.driveUuid != here.driveUuid) job.extra.insert("second", there.place.toJson());
            job.place = here;
        }
        job.phase.clear();
        job.step.clear();
    } else if (job.id != there.id) {
        return Outcome::bad(QStringLiteral("other"), tr("That’s another trip’s copy."));
    }
    job.items = there.items;
    job.accountKeys = there.accountKeys;
    job.extra.insert("snapshot", there.extra.value("snapshot"));
    job.extra.insert("oldHome", about.value("home"));
    job.extra.insert("parcel", about.value("parcel"));
    return Outcome::good();
}

Outcome Trip::unpack(const Store &store, const QByteArray &password)
{
    if (job.phase != QLatin1String("away") && job.phase != QLatin1String("arriving") && !job.phase.isEmpty())
        return Outcome::bad(QStringLiteral("other"), tr("There’s nothing to unpack now."));
    QString why;
    const bool placing = job.phase == QLatin1String("arriving") && job.step != QLatin1String("restoring");
    const QJsonObject report = job.report;
    Outcome o = readStore(store, password);
    if (!o.ok) return o;
    job.report = placing ? report : QJsonObject();
    const QByteArray files = at("arriving/files");
    if (!placing) {
        EraseStats s;
        if (exists(at("arriving"))) eraseTree(at("arriving"), &s);
        // Nothing here was touched: as before, and once more later
        auto notYet = [&] {
            eraseTree(at("arriving"), &s);
            job.phase = QStringLiteral("away");
            job.step.clear();
            save();
        };
        struct statvfs v;
        if (::statvfs(m_home.constData(), &v) == 0 && qint64(v.f_bavail) * qint64(v.f_frsize) < m_manifest.bytes() + 256 * 1024 * 1024)
            return Outcome::bad(QStringLiteral("full"), tr("There isn’t enough free space here for what’s coming back. Make some room first."));
        const QString was = std::exchange(job.phase, QStringLiteral("arriving"));
        if (!step("restoring", &why)) { job.phase = was; return cantWrite(why); }
        if (!makeFolders(files)) return cantWrite(errorText(errno));
        Restic restic(store, password);
        restic.stop = [this] { return stopped.load(); };
        const QString from = job.extra.value("snapshot").toString() + u':' + QString::fromLocal8Bit(unpercent(job.extra.value("oldHome").toString().toLatin1()));
        const qint64 total = m_manifest.bytes();
        Disk disk(at("arriving"));
        const Run r = restic.lines({QStringLiteral("restore"), QStringLiteral("--no-lock"), QStringLiteral("--json"), from, QStringLiteral("--target"), QString::fromLocal8Bit(files)},
                                   [&](const QJsonObject &s) {
                                       if (s.value("message_type").toString() == QLatin1String("status")) tell(QStringLiteral("restoring"), s.value("bytes_restored").toInteger(), total, s.value("files_restored").toInteger(), m_manifest.files());
                                       checkpoint("restored-some");
                                   });
        checkpoint("restored");
        if (stopped) { notYet(); return Outcome::bad(QStringLiteral("stopped"), tr("It was stopped.")); }
        QString kind;
        const QString words = Restic::explain(r, &kind);
        // A damaged file or two doesn't keep the rest from coming home: which ones is checked next
        if (!r.ok() && kind != QLatin1String("damaged") && kind != QLatin1String("other")) {
            notYet();
            return Outcome::bad(kind, tr("“%1”: %2").arg(job.place.label, words));
        }
        // restic doesn't wait for the disk: what's compared next has to be what the disk gives back, not what's still in memory
        if (const int e = readFromTheDisk(disk, at("arriving"))) { notYet(); return cantWrite(errorText(e)); }

        // A file the drive can't give back: the second drive may have it whole
        auto fromSecond = [&](const Entry &e, const QByteArray &to) {
            if (second.folder.isEmpty() || stopped) return false;
            Restic other(second, password);
            other.stop = restic.stop;
            makeFolders(folderOf(to), 0755);
            const int fd = ::open(to.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, e.mode & 07777);
            if (fd < 0) return false;
            const QByteArray path = unpercent(job.extra.value("oldHome").toString().toLatin1()) + '/' + e.path;
            const Run g = other.run({QStringLiteral("dump"), QStringLiteral("--no-lock"), job.extra.value("snapshot").toString(), QString::fromLocal8Bit(path)}, [&](const char *d, qint64 n) {
                for (qint64 i = 0; i < n;) {
                    const ssize_t w = ::write(fd, d + i, size_t(n - i));
                    if (w < 0) return false;
                    i += w;
                }
                return true;
            });
            const struct timespec when[2] = {{0, UTIME_OMIT}, {time_t(e.mtime / 1000000000), long(e.mtime % 1000000000)}};
            ::fchmod(fd, e.mode & 07777);
            ::futimens(fd, when);
            const bool there = ::fsync(fd) == 0;
            ::posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
            ::close(fd);
            if (g.ok() && there && hashFile(to) == e.hash) { job.report.insert("second", job.report.value("second").toInt() + 1); return true; }
            ::unlink(to.constData());
            return false;
        };

        // Each one against what was compared when it was packed
        QStringList damaged;
        qint64 done = 0, filesDone = 0;
        const QByteArray parcel = unpercent(job.extra.value("parcel").toString().toLatin1());
        bool passwordsDamaged = false;
        for (const Entry &e : m_manifest.entries) {
            if (e.type != 'f') {
                if (e.type == 'd' && !exists(files + '/' + e.path) && !makeFolders(files + '/' + e.path, 0755)) damaged << shown(e.path);
                continue;
            }
            const QByteArray hash = hashFile(files + '/' + e.path);
            done += e.size;
            ++filesDone;
            tell(QStringLiteral("checking"), done, total, filesDone, m_manifest.files());
            if (hash == e.hash) continue;
            const Unlocked folder(folderOf(files + '/' + e.path));
            ::unlink((files + '/' + e.path).constData());
            if (fromSecond(e, files + '/' + e.path)) continue;
            if (e.path.startsWith(parcel + '/')) {
                // The passwords, the accounts' settings (with the small lists), or older versions: those are counted when they're put back
                passwordsDamaged = passwordsDamaged || nameOf(e.path) == "passwords";
                if (nameOf(e.path) == "traces.json") job.report.insert("settingsDamaged", true);
            }
            else damaged << shown(e.path);
        }
        // Nothing at all came back: that isn't a damaged file, it's a drive that can't be read
        if (filesDone > 0 && damaged.size() == filesDone - (passwordsDamaged ? 1 : 0) && !r.ok()) {
            notYet();
            return Outcome::bad(QStringLiteral("damaged"), tr("“%1” can’t be read. Nothing here was changed. Try another cable or port first.").arg(job.place.label));
        }
        if (!damaged.isEmpty()) job.report.insert("damaged", QJsonArray::fromStringList(damaged));
        if (passwordsDamaged) job.report.insert("passwordsDamaged", true);
        if (!step("placing", &why)) { notYet(); return cantWrite(why); }
    }

    if (job.step == QLatin1String("placing")) {
        o = place(m_manifest, &job.report);
        if (!o.ok) return o;
        if (!step("passwords", &why)) return cantWrite(why);
    }
    const QByteArray parcel = files + '/' + unpercent(job.extra.value("parcel").toString().toLatin1());
    if (job.step == QLatin1String("passwords")) {
        tell(QStringLiteral("passwords"), 0, 0);
        if (exists(parcel + "/passwords")) {
            QByteArray pw = password;
            o = m_helpers->passwordsBack(parcel + "/passwords", pw, &job.report);
            ::explicit_bzero(pw.data(), size_t(pw.size()));
            if (!o.ok) return o;
            // (the programs' own keys came back with them: nobody counts those)
            if (job.report.value("passwords").toInt() > job.passwordsHome) job.report.insert("passwords", job.passwordsHome);
        }
        if (!step("accounts", &why)) return cantWrite(why);
    }
    if (job.step == QLatin1String("accounts")) {
        o = m_helpers->putBack(parcel, job, &job.report);
        if (!o.ok) return o;
        if (!step("tidying", &why)) return cantWrite(why);
    }
    EraseStats s;
    eraseTree(at("arriving"), &s);
    job.phase = QStringLiteral("home");
    job.keepUntil = QDate::currentDate().addDays(kKeepDays);
    for (const char *k : {"snapshot", "oldHome", "parcel", "unswept", "notCleared", "diaryStays", "traces", "leftAt"}) job.extra.remove(QLatin1String(k));
    job.items.clear();
    job.accountKeys.clear();
    if (!step("home", &why)) { job.phase = QStringLiteral("arriving"); return cantWrite(why); }
    return Outcome::good();
}

QByteArray Trip::besideName(const QByteArray &name, int n)
{
    qsizetype dot = name.lastIndexOf('.');
    if (dot > 4 && name.mid(dot - 4, 4) == ".tar") dot -= 4;
    if (dot <= 0) dot = name.size();
    const QByteArray add = (n < 2 ? tr("(from home)") : tr("(from home %1)").arg(n)).toUtf8();
    // Names have an end: 255 bytes
    QByteArray base = name.left(dot);
    const qsizetype room = std::max<qsizetype>(1, 255 - add.size() - 1 - (name.size() - dot));
    while (base.size() > room || (!base.isEmpty() && base.size() < dot && (uchar(name.at(base.size())) & 0xC0) == 0x80)) base.chop(1);
    return base + ' ' + add + name.mid(dot);
}

bool Trip::placeOne(const QByteArray &from, const QByteArray &to, const Item &item, QJsonObject *report, QString *why)
{
    auto more = [&](const char *key, int by = 1) { report->insert(QLatin1String(key), report->value(QLatin1String(key)).toInt() + by); };
    struct stat a, b;
    if (::lstat(from.constData(), &a) != 0) return errno == ENOENT;
    int e = renameNew(from, to);
    checkpoint("placed");
    if (e == 0) return true;
    if (e != EEXIST || ::lstat(to.constData(), &b) != 0) { *why = errorText(e == EEXIST ? errno : e); return false; }
    if (S_ISDIR(a.st_mode) && S_ISDIR(b.st_mode)) {
        DIR *d = ::opendir(from.constData());
        if (!d) { *why = errorText(errno); return false; }
        QList<QByteArray> names;
        while (const dirent *de = ::readdir(d))
            if (::strcmp(de->d_name, ".") && ::strcmp(de->d_name, "..")) names << QByteArray(de->d_name);
        ::closedir(d);
        for (const QByteArray &n : std::as_const(names))
            if (!placeOne(from + '/' + n, to + '/' + n, item, report, why)) return false;
        ::rmdir(from.constData());
        return true;
    }
    // (the one that stays is on the disk before the other goes)
    if (S_ISREG(a.st_mode) && S_ISREG(b.st_mode) && sameContent(from, to) && syncFile(to)) {
        more("same");
        ::unlink(from.constData());
        return true;
    }
    if (S_ISLNK(a.st_mode) && S_ISLNK(b.st_mode)) {
        QByteArray x(4096, '\0'), y(4096, '\0');
        const ssize_t n = ::readlink(from.constData(), x.data(), 4096), m = ::readlink(to.constData(), y.data(), 4096);
        if (n > 0 && n == m && x == y) { ::unlink(from.constData()); return true; }
    }
    if (!item.yours && m_helpers && m_helpers->merge(to, from) && syncFile(to)) { ::unlink(from.constData()); return true; }
    // Never over it: both stay
    for (int n = 1; n < 1000; ++n) {
        e = renameNew(from, folderOf(to) + '/' + besideName(nameOf(to), n));
        if (e == 0) {
            more("both");
            QJsonArray names = report->value("bothNames").toArray();
            if (names.size() < 20) names.append(shown(to.mid(m_home.size() + 1)));
            report->insert("bothNames", names);
            return true;
        }
        if (e != EEXIST) break;
    }
    *why = errorText(e);
    return false;
}

Outcome Trip::place(const Manifest &m, QJsonObject *report)
{
    const QByteArray files = at("arriving/files");
    qint64 done = 0;
    for (const Item &i : std::as_const(job.items)) {
        tell(QStringLiteral("placing"), ++done, job.items.size());
        const QByteArray from = files + '/' + i.path, to = m_home + '/' + i.path;
        if (!exists(from)) continue;
        if (!makeFolders(folderOf(to), i.yours ? 0755 : 0700)) return cantWrite(errorText(errno));
        QString why;
        if (!placeOne(from, to, i, report, &why)) return Outcome::bad(QStringLiteral("other"), tr("“%1” couldn’t be put in its place (%2). It’s safe on the drive, and here in %3.").arg(shown(i.path), why, shown(from)));
        syncFolder(folderOf(to));
    }
    qint64 n = 0;
    for (const Entry &e : m.entries)
        if (e.type == 'f')
            for (const Item &i : std::as_const(job.items))
                if (i.yours && (e.path == i.path || e.path.startsWith(i.path + '/'))) { ++n; break; }
    report->insert("files", n - report->value("damaged").toArray().size());
    return Outcome::good();
}

Outcome Trip::list(const Store &store, const QByteArray &password, Manifest *out)
{
    const Job was = job;
    const Outcome o = readStore(store, password);
    job = was;
    if (!o.ok) return o;
    *out = {};
    const QByteArray own = m_base.mid(m_home.size() + 1) + '/';
    for (const Entry &e : m_manifest.entries)
        if (e.type == 'f' && !e.path.startsWith(own) && !e.path.startsWith('.')) out->add(e);
    return o;
}

Outcome Trip::fetch(const Store &store, const QByteArray &password, const QByteArray &path, const QByteArray &folder, QByteArray *made)
{
    const Job was = job;
    Outcome o = readStore(store, password);
    const QString snapshot = job.extra.value("snapshot").toString();
    const QByteArray oldHome = unpercent(job.extra.value("oldHome").toString().toLatin1());
    job = was;
    if (!o.ok) return o;
    const Entry *e = m_manifest.at(path);
    if (!e || e->type != 'f') return Outcome::bad(QStringLiteral("missing"), tr("It isn’t in there."));
    if (!makeFolders(folder, 0755)) return cantWrite(errorText(errno));
    const QByteArray temp = folder + "/.zirah-fetch-" + QByteArray::number(::getpid());
    const int fd = ::open(temp.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return cantWrite(errorText(errno));
    Restic restic(store, password);
    restic.stop = [this] { return stopped.load(); };
    qint64 done = 0;
    const Run r = restic.run({QStringLiteral("dump"), QStringLiteral("--no-lock"), snapshot, QString::fromLocal8Bit(oldHome + '/' + path)}, [&](const char *d, qint64 n) {
        for (qint64 i = 0; i < n;) {
            const ssize_t w = ::write(fd, d + i, size_t(n - i));
            if (w < 0) return false;
            i += w;
        }
        done += n;
        tell(QStringLiteral("restoring"), done, e->size);
        return true;
    });
    const bool there = ::fsync(fd) == 0;
    ::posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
    ::close(fd);
    if (r.ok() && !there) { ::unlink(temp.constData()); return cantWrite(errorText(EIO)); }
    if (!r.ok() || hashFile(temp) != e->hash) {
        ::unlink(temp.constData());
        return Outcome::bad(QStringLiteral("damaged"), tr("“%1” couldn’t be fetched: %2").arg(shown(nameOf(path)), r.ok() ? tr("Some of what it holds can’t be read.") : Restic::explain(r)));
    }
    for (int n = 0; n < 1000; ++n) {
        const QByteArray to = folder + '/' + (n == 0 ? nameOf(path) : besideName(nameOf(path), n));
        if (renameNew(temp, to) == 0) { syncFolder(folder); *made = to; return Outcome::good(); }
    }
    ::unlink(temp.constData());
    return cantWrite(errorText(EEXIST));
}

// ---- the drive --------------------------------------------------------------------------------------

QList<Found> storesOn(const QByteArray &mount)
{
    QList<Found> out;
    const QByteArray top = mount + '/' + kDriveFolder;
    DIR *d = ::opendir(top.constData());
    if (!d) return out;
    while (const dirent *de = ::readdir(d)) {
        const QByteArray name(de->d_name);
        if (!name.endsWith(".json")) continue;
        const QJsonObject o = QJsonDocument::fromJson(readFile(top + '/' + name, nullptr, 4096)).object();
        const QString id = o.value("id").toString();
        if (o.value("format").toString() != QLatin1String("zirah-travel-store") || id.toLatin1() + ".json" != name || id.contains(u'/')) continue;
        if (!exists(top + '/' + id.toLatin1() + "/config")) continue;
        out.append({id, QDate::fromString(o.value("sealed").toString(), Qt::ISODate), top + '/' + id.toLatin1()});
    }
    ::closedir(d);
    return out;
}

bool removeStore(const QByteArray &folder, QString *why)
{
    if (!exists(folder + "/config") && !exists(folder + "/keys") && !exists(folder + "/data")) return true;
    EraseStats s;
    Disk drive(folderOf(folder));
    eraseTree(folder + "/keys", &s);
    QList<QByteArray> dirs{folder};
    // The rest is sealed with a key that's gone: it needs no writing over
    QStringList failed;
    std::function<void(const QByteArray &)> remove = [&](const QByteArray &p) {
        struct stat st;
        if (::lstat(p.constData(), &st) != 0) return;
        if (S_ISDIR(st.st_mode)) {
            QList<QByteArray> names;
            if (DIR *d = ::opendir(p.constData())) {
                while (const dirent *de = ::readdir(d)) if (::strcmp(de->d_name, ".") && ::strcmp(de->d_name, "..")) names << QByteArray(de->d_name);
                ::closedir(d);
            }
            for (const QByteArray &n : std::as_const(names)) remove(p + '/' + n);
            if (::rmdir(p.constData()) != 0) failed << errorText(errno);
        } else {
            ::chmod(p.constData(), 0600);
            if (::unlink(p.constData()) != 0) failed << errorText(errno);
        }
    };
    remove(folder);
    ::unlink((folder + ".json").constData());
    ::rmdir(folderOf(folder).constData());
    if (const int e = drive.flush()) failed << errorText(e);
    if (!failed.isEmpty() && why) *why = failed.first();
    return failed.isEmpty();
}
}
