// SPDX-License-Identifier: GPL-3.0-or-later
#include "downloadwatch.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSet>
#include <QLoggingCategory>
#include <QSocketNotifier>

#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <pwd.h>
#include <sys/fanotify.h>
#include <sys/stat.h>
#include <unistd.h>

// QT_LOGGING_RULES="zirah.securityd.downloads.debug=true" shows each file
// a walled app made in Downloads, and what Downloads was told
Q_LOGGING_CATEGORY(lcDl, "zirah.securityd.downloads", QtInfoMsg)

namespace {

const char kNotes[] = "/run/zirah-downloads";
// Made, written, renamed, deleted: the files in Downloads itself, by name
constexpr quint64 kMask = FAN_CREATE | FAN_DELETE | FAN_RENAME | FAN_CLOSE_WRITE | FAN_DELETE_SELF | FAN_EVENT_ON_CHILD;
constexpr qint64 kKeepAfterClose = 20 * 1000;     // a rename after the last write still counts
constexpr qint64 kGiveUp = 24LL * 3600 * 1000;    // written for a day: forgotten
constexpr int kMaxNotes = 200;                    // per person, waiting for Downloads

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

// A small file of the person's, read with care: only a plain file they own,
// without following links or waiting on a pipe
QByteArray readTheirs(const QString &path, uint uid, qint64 max)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return {};
    QByteArray out;
    struct stat st{};
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == uid && st.st_size <= max) {
        out.resize(qsizetype(st.st_size));
        const ssize_t n = st.st_size > 0 ? ::read(fd, out.data(), size_t(out.size())) : 0;
        out.resize(n > 0 ? qsizetype(n) : 0);
    }
    ::close(fd);
    return out;
}

QByteArray readProc(uint pid, const char *what, qint64 max = 8192)
{
    QFile f(QStringLiteral("/proc/%1/%2").arg(pid).arg(QLatin1String(what)));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.read(max);
}

// A file handle as events carry it: its type, then its bytes
QByteArray handleKey(const file_handle *fh)
{
    QByteArray k(reinterpret_cast<const char *>(&fh->handle_type), int(sizeof fh->handle_type));
    k.append(reinterpret_cast<const char *>(fh->f_handle), qsizetype(fh->handle_bytes));
    return k;
}

// The file a handle names, opened only as a place (O_PATH: its size, nothing
// read); the folder's descriptor says which file system
int openHandle(int folderFd, const QByteArray &key)
{
    const int bytes = int(key.size()) - int(sizeof(int));
    if (bytes <= 0 || bytes > MAX_HANDLE_SZ) return -1;
    QByteArray buf(qsizetype(sizeof(file_handle)) + bytes, '\0');
    auto *fh = reinterpret_cast<file_handle *>(buf.data());
    fh->handle_bytes = uint(bytes);
    std::memcpy(&fh->handle_type, key.constData(), sizeof(int));
    std::memcpy(fh->f_handle, key.constData() + sizeof(int), size_t(bytes));
    return ::open_by_handle_at(folderFd, fh, O_PATH | O_CLOEXEC);
}

bool personOf(uint uid, gid_t *gid)
{
    char buf[4096];
    passwd pw{}, *res = nullptr;
    if (getpwuid_r(uid, &pw, buf, sizeof buf, &res) != 0 || !res) return false;
    *gid = pw.pw_gid;
    return true;
}

// The person's notes folder, /run/zirah-downloads/<uid> (theirs, 0700), in
// a folder of root's they can't rename things in; -1 if it can't be had
int notesFolder(uint uid)
{
    gid_t gid = 0;
    if (!personOf(uid, &gid)) return -1;
    if (::mkdir(kNotes, 0755) != 0 && errno != EEXIST) return -1;
    const int base = ::open(kNotes, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (base < 0) return -1;
    struct stat st{};
    // 0755 whatever the service's umask (0077): people's own .path units look inside
    if (fstat(base, &st) != 0 || st.st_uid != 0 || ((st.st_mode & 07777) != 0755 && fchmod(base, 0755) != 0)) {
        ::close(base);
        return -1;
    }
    const QByteArray name = QByteArray::number(uid);
    if (::mkdirat(base, name.constData(), 0700) != 0 && errno != EEXIST) {
        ::close(base);
        return -1;
    }
    const int dir = ::openat(base, name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    ::close(base);
    if (dir < 0) return -1;
    if (fstat(dir, &st) != 0 || (st.st_uid != uid && fchown(dir, uid, gid) != 0) || ((st.st_mode & 07777) != 0700 && fchmod(dir, 0700) != 0)) {
        ::close(dir);
        return -1;
    }
    return dir;
}

}   // namespace

DownloadWatch::DownloadWatch(QObject *parent) : QObject(parent)
{
    m_poll.setInterval(2000);
    connect(&m_poll, &QTimer::timeout, this, &DownloadWatch::poll);
    connect(&m_people, &QFileSystemWatcher::directoryChanged, this, [this] { refreshPeople(); });
}

DownloadWatch::~DownloadWatch()
{
    for (const File &f : std::as_const(m_files)) ::close(f.fd);
    for (const Folder &f : std::as_const(m_folders)) ::close(f.fd);
    if (m_fd >= 0) {
        ::close(m_fd);
        qCInfo(lcDl, "other apps' downloads: %llu events in Downloads folders, %llu writers looked at, %llu notes to Downloads",
               static_cast<unsigned long long>(m_events), static_cast<unsigned long long>(m_looked), static_cast<unsigned long long>(m_told));
    }
}

bool DownloadWatch::start()
{
    m_fd = fanotify_init(FAN_CLASS_NOTIF | FAN_CLOEXEC | FAN_NONBLOCK | FAN_REPORT_DFID_NAME_TARGET, O_RDONLY | O_CLOEXEC | O_LARGEFILE);
    if (m_fd < 0) {
        qCWarning(lcDl, "other apps' downloads aren't watched: fanotify: %s", std::strerror(errno));
        return false;
    }
    m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &DownloadWatch::readEvents);
    // Who is signed in: each person's own /run/user/<uid>
    m_people.addPath(QStringLiteral("/run/user"));
    refreshPeople();
    return true;
}

// ---- Whose Downloads ------------------------------------------------------

QString DownloadWatch::downloadsOf(uint uid)
{
    const QString home = QDir::cleanPath(Identities::homeOf(uid));
    if (home.size() < 2) return {};
    // Their own choice (xdg-user-dirs), when it's a folder in their home
    const QList<QByteArray> lines = readTheirs(home + QStringLiteral("/.config/user-dirs.dirs"), uid, 64 << 10).split('\n');
    for (const QByteArray &raw : lines) {
        const QByteArray line = raw.trimmed();
        if (!line.startsWith("XDG_DOWNLOAD_DIR=")) continue;
        QString v = QFile::decodeName(line.mid(17));
        if (v.size() >= 2 && v.startsWith(u'"') && v.endsWith(u'"')) v = v.mid(1, v.size() - 2);
        if (v.startsWith(QLatin1String("$HOME"))) v = home + v.mid(5);
        v = QDir::cleanPath(v);
        if (v.startsWith(home + u'/')) return v;
    }
    return home + QStringLiteral("/Downloads");
}

// "Big", as Downloads' settings say (the size Firefox hands files over at)
qint64 DownloadWatch::bigFor(uint uid)
{
    const QString home = Identities::homeOf(uid);
    const QJsonObject o = QJsonDocument::fromJson(readTheirs(home + QStringLiteral("/.config/zirah/downloads.json"), uid, 1 << 20)).object();
    return qint64(qBound(1, o.value(QLatin1String("firefoxMinMB")).toInt(20), 100000)) * 1000 * 1000;
}

void DownloadWatch::refreshPeople()
{
    QSet<uint> here;
    for (const QString &name : QDir(QStringLiteral("/run/user")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        const uint uid = name.toUInt(&ok);
        // People, not the system's accounts; nor someone this computer is lent
        // to (59000–59099, src/lend/CONTRACT.md): nothing of theirs is written
        // down here, and nothing here may hold their space open
        if (ok && uid >= 1000 && uid < 60000 && !(uid >= 59000 && uid <= 59099)) here.insert(uid);
#ifdef DOWNLOADWATCH_TEST   // the test harness only (out/downloads2/watchtest): the build VM's own account
        if (ok && uid == uint(qEnvironmentVariableIntValue("DOWNLOADWATCH_TEST_UID"))) here.insert(uid);
#endif
    }
    for (uint uid : m_folders.keys())
        if (!here.contains(uid)) forget(uid);
    for (uint uid : std::as_const(here)) {
        if (m_folders.contains(uid) || watch(uid)) {
            m_tries.remove(uid);
            continue;
        }
        // A new account's Downloads is made just after it signs in: look again a few times
        const int n = m_tries.value(uid);
        if (n >= 6) continue;
        m_tries.insert(uid, n + 1);
        QTimer::singleShot(20000 * (n + 1), this, [this] { refreshPeople(); });
    }
}

bool DownloadWatch::watch(uint uid)
{
    const QString path = downloadsOf(uid);
    if (path.isEmpty()) return false;
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st{};
    alignas(file_handle) char buf[sizeof(file_handle) + MAX_HANDLE_SZ];
    auto *fh = reinterpret_cast<file_handle *>(buf);
    fh->handle_bytes = MAX_HANDLE_SZ;
    int mountId = 0;
    if (fstat(fd, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != uid
        || name_to_handle_at(fd, "", fh, &mountId, AT_EMPTY_PATH) != 0
        || fanotify_mark(m_fd, FAN_MARK_ADD, kMask, fd, nullptr) != 0) {
        qCWarning(lcDl, "can't watch %s: %s", qPrintable(path), std::strerror(errno));
        ::close(fd);
        return false;
    }
    m_folders.insert(uid, {path, handleKey(fh), fd, bigFor(uid)});
    const int notes = notesFolder(uid);   // there before anything is told, for the person's .path unit
    if (notes >= 0) ::close(notes);
    qCDebug(lcDl) << "watching" << path;
    return true;
}

void DownloadWatch::forget(uint uid)
{
    const Folder f = m_folders.take(uid);
    if (f.fd >= 0) {
        fanotify_mark(m_fd, FAN_MARK_REMOVE, kMask, f.fd, nullptr);
        ::close(f.fd);
    }
    for (auto it = m_files.begin(); it != m_files.end();) {
        if (it->uid == uid) {
            ::close(it->fd);
            it = m_files.erase(it);
        } else {
            ++it;
        }
    }
}

bool DownloadWatch::folderOf(const QByteArray &handle, uint *uid) const
{
    if (handle.isEmpty()) return false;
    for (auto it = m_folders.cbegin(); it != m_folders.cend(); ++it)
        if (it->handle == handle) {
            *uid = it.key();
            return true;
        }
    return false;
}

// ---- Events ---------------------------------------------------------------

void DownloadWatch::readEvents()
{
    alignas(fanotify_event_metadata) char buf[32768];
    for (;;) {
        ssize_t len = ::read(m_fd, buf, sizeof buf);
        if (len <= 0) return;   // EAGAIN: all read
        for (auto *m = reinterpret_cast<fanotify_event_metadata *>(buf); FAN_EVENT_OK(m, len); m = FAN_EVENT_NEXT(m, len)) {
            if (m->vers != FANOTIFY_METADATA_VERSION) return;
            if (m->fd >= 0) ::close(m->fd);   // names and handles only; never a file
            ++m_events;
            if (m->mask & FAN_Q_OVERFLOW) {
                qCWarning(lcDl, "too many changes in Downloads folders at once; some were missed");
                continue;
            }
            Event e;
            e.mask = m->mask;
            e.pid = m->pid > 0 ? uint(m->pid) : 0;
            const char *p = reinterpret_cast<const char *>(m) + m->metadata_len;
            const char *end = reinterpret_cast<const char *>(m) + m->event_len;
            while (p + sizeof(fanotify_event_info_header) <= end) {
                const auto *h = reinterpret_cast<const fanotify_event_info_header *>(p);
                if (h->len < sizeof *h || p + h->len > end) break;
                const quint8 type = h->info_type;
                if (type == FAN_EVENT_INFO_TYPE_FID || type == FAN_EVENT_INFO_TYPE_DFID || type == FAN_EVENT_INFO_TYPE_DFID_NAME
                    || type == FAN_EVENT_INFO_TYPE_OLD_DFID_NAME || type == FAN_EVENT_INFO_TYPE_NEW_DFID_NAME) {
                    const auto *fid = reinterpret_cast<const fanotify_event_info_fid *>(p);
                    const auto *fh = reinterpret_cast<const file_handle *>(fid->handle);
                    const char *bytes = reinterpret_cast<const char *>(fh->f_handle);
                    if (bytes > p + h->len || fh->handle_bytes > size_t(p + h->len - bytes)) break;
                    const QByteArray key = handleKey(fh);
                    QString name;
                    if (type != FAN_EVENT_INFO_TYPE_FID && type != FAN_EVENT_INFO_TYPE_DFID) {
                        const char *n = bytes + fh->handle_bytes;
                        name = QFile::decodeName(QByteArray(n, int(qstrnlen(n, uint(p + h->len - n)))));
                    }
                    if (type == FAN_EVENT_INFO_TYPE_FID) e.file = key;
                    else if (type == FAN_EVENT_INFO_TYPE_OLD_DFID_NAME) { e.oldDir = key; e.oldName = name; }
                    else if (type == FAN_EVENT_INFO_TYPE_NEW_DFID_NAME) { e.newDir = key; e.newName = name; }
                    else { e.dir = key; e.name = name; }
                }
                p += h->len;
            }
            handle(e);
        }
    }
}

void DownloadWatch::handle(const Event &e)
{
    uint uid = 0;
    // The folder itself went: look for it again later (it may be made anew)
    if (e.mask & FAN_DELETE_SELF) {
        if (folderOf(e.file, &uid)) {
            forget(uid);
            QTimer::singleShot(30000, this, [this] { refreshPeople(); });
        }
        return;
    }
    if (e.mask & FAN_ONDIR) return;   // a folder made in Downloads isn't a download
    if (e.name.contains(u'/') || e.newName.contains(u'/')) return;

    // One event may say several things (made and closed, close together)
    if (e.mask & FAN_CREATE) created(e);
    if (e.mask & FAN_RENAME) renamed(e);
    if (e.mask & FAN_CLOSE_WRITE) closed(e);
    if (e.mask & FAN_DELETE) {
        auto it = m_files.find(e.file);
        if (it == m_files.end()) return;
        if (it->told) tell(*it, QStringLiteral("gone"), -1);
        drop(it);
    }
}

void DownloadWatch::created(const Event &e)
{
    uint uid = 0;
    if (e.file.isEmpty() || !folderOf(e.dir, &uid)) return;
    const QJsonObject who = writer(e.pid, uid);
    if (who.isEmpty()) return;   // not a walled app: nothing more about it
    Folder &folder = m_folders[uid];
    const int fd = openHandle(folder.fd, e.file);
    struct stat st{};
    if (fd < 0 || fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        if (fd >= 0) ::close(fd);
        return;
    }
    if (auto old = m_files.find(e.file); old != m_files.end()) drop(old);
    folder.big = bigFor(uid);   // as the person has it now
    File f;
    f.uid = uid;
    f.path = folder.path + u'/' + e.name;
    f.fd = fd;
    f.dev = st.st_dev;
    f.ino = st.st_ino;
    f.who = who;
    f.made = nowMs();
    m_files.insert(e.file, f);
    qCDebug(lcDl) << "made by a walled app:" << f.path << who;
    if (!m_poll.isActive()) m_poll.start();
}

void DownloadWatch::renamed(const Event &e)
{
    uint newUid = 0;
    const bool intoDownloads = folderOf(e.newDir, &newUid);
    auto it = m_files.find(e.file);
    if (it != m_files.end()) {
        if (intoDownloads && newUid == it->uid) {
            it->path = m_folders.value(newUid).path + u'/' + e.newName;
            struct stat st{};
            if (it->told && fstat(it->fd, &st) == 0) tell(*it, QStringLiteral("moved"), st.st_size);
        } else {
            if (it->told) tell(*it, QStringLiteral("gone"), -1);
            drop(it);
        }
        return;
    }
    // Into Downloads from somewhere else (an app that downloads into a
    // folder of its own first); a rename within Downloads of anything
    // else's file is nothing
    uint oldUid = 0;
    if (intoDownloads && !folderOf(e.oldDir, &oldUid)) candidate(newUid, e.file, e.newName, e.pid);
}

void DownloadWatch::closed(const Event &e)
{
    auto it = m_files.find(e.file);
    if (it == m_files.end()) {
        // Written again (opened, not made, by a walled app): the writer may still be there
        uint uid = 0;
        if (folderOf(e.dir, &uid)) candidate(uid, e.file, e.name, e.pid);
        return;
    }
    struct stat st{};
    if (fstat(it->fd, &st) != 0) return;
    it->closed = nowMs();
    if (st.st_size > m_folders.value(it->uid).big || it->told) {
        tell(*it, QStringLiteral("done"), st.st_size);
        it->told = true;
    }
    if (!m_poll.isActive()) m_poll.start();
}

// A file a walled app finished in Downloads without being seen making it there
void DownloadWatch::candidate(uint uid, const QByteArray &file, const QString &name, uint pid)
{
    if (file.isEmpty() || m_files.contains(file)) return;
    const QJsonObject who = writer(pid, uid);
    if (who.isEmpty()) return;
    Folder &folder = m_folders[uid];
    folder.big = bigFor(uid);
    const int fd = openHandle(folder.fd, file);
    struct stat st{};
    if (fd < 0 || fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= folder.big) {
        if (fd >= 0) ::close(fd);
        return;
    }
    File f;
    f.uid = uid;
    f.path = folder.path + u'/' + name;
    f.fd = fd;
    f.dev = st.st_dev;
    f.ino = st.st_ino;
    f.who = who;
    f.made = f.closed = nowMs();
    tell(f, QStringLiteral("done"), st.st_size);
    f.told = true;
    m_files.insert(file, f);
    if (!m_poll.isActive()) m_poll.start();
}

void DownloadWatch::drop(QHash<QByteArray, File>::iterator it)
{
    ::close(it->fd);
    m_files.erase(it);
}

// Walled apps' files being written: told about once they're big
void DownloadWatch::poll()
{
    const qint64 now = nowMs();
    for (auto it = m_files.begin(); it != m_files.end();) {
        struct stat st{};
        if (fstat(it->fd, &st) != 0 || st.st_nlink == 0) {   // deleted without a word (a folder above it went)
            if (it->told) tell(*it, QStringLiteral("gone"), -1);
            ::close(it->fd);
            it = m_files.erase(it);
            continue;
        }
        if ((it->closed && now - it->closed > kKeepAfterClose) || now - it->made > kGiveUp) {
            ::close(it->fd);
            it = m_files.erase(it);
            continue;
        }
        if (!it->closed && !it->told && st.st_size > m_folders.value(it->uid).big) {
            tell(*it, QStringLiteral("start"), st.st_size);
            it->told = true;
        }
        ++it;
    }
    if (m_files.isEmpty()) m_poll.stop();
}

// ---- Who wrote it ---------------------------------------------------------

// The walled app a process belongs to: a Linux box's (kind "box": the box,
// its Linux, the program as the box sees it) or a store app's (kind "store":
// its id, name and icon). {} for anything else, at once for most: Zirah's
// own apps and the person's programs aren't in a box's or an app's cgroup.
QJsonObject DownloadWatch::writer(uint pid, uint uid)
{
    if (!pid) return {};
    // Most writers are none of them: one small read says so. A store app runs
    // in its own scope, or (without systemd's help) only has /.flatpak-info
    const QByteArray cgroup = readProc(pid, "cgroup");
    if (!cgroup.contains("/libpod-") && !cgroup.contains("/app-flatpak-")
        && ::access(QByteArray("/proc/" + QByteArray::number(pid) + "/root/.flatpak-info").constData(), F_OK) != 0)
        return {};
    ++m_looked;
#ifdef DOWNLOADWATCH_TEST
    const Identity id = m_ids.identify(pid, qMax(uid, 1000u), QString(), {});
#else
    const Identity id = m_ids.identify(pid, uid, QString(), {});
#endif
    QJsonObject o;
    if (id.kind == QLatin1String("flatpak")) {
        o = {{"kind", "store"}, {"app", id.key.mid(8)}, {"name", id.name}, {"icon", id.icon}};
    } else if (id.kind == QLatin1String("container") && id.box) {
        o = {{"kind", "box"}, {"box", id.name}, {"system", id.system}};
    } else {
        return {};   // a container, not a box: it has no Downloads of the person's
    }
    char exe[4096];
    const ssize_t n = ::readlink(QByteArray("/proc/" + QByteArray::number(pid) + "/exe").constData(), exe, sizeof exe - 1);
    if (n > 0) o.insert(QStringLiteral("exe"), QFile::decodeName(QByteArray(exe, int(n))));
    o.insert(QStringLiteral("comm"), QString::fromUtf8(readProc(pid, "comm", 64)).trimmed());
    const QByteArray cmd = readProc(pid, "cmdline", 4096);
    o.insert(QStringLiteral("argv0"), QFile::decodeName(cmd.left(int(qstrnlen(cmd.constData(), uint(cmd.size()))))));
    return o;
}

// ---- Telling Downloads ----------------------------------------------------

void DownloadWatch::tell(const File &f, const QString &event, qint64 size)
{
    const int dir = notesFolder(f.uid);
    if (dir < 0) return;
    // Notes nobody reads (Downloads can't start) don't pile up
    int waiting = 0;
    // A copy of the folder's fd that no program started from here inherits,
    // closed by closedir, or by hand if fdopendir can't take it
    if (const int copy = ::fcntl(dir, F_DUPFD_CLOEXEC, 0); copy >= 0) {
        if (DIR *d = fdopendir(copy)) {
            while (dirent *de = readdir(d))
                if (de->d_name[0] != '.') ++waiting;
            closedir(d);
        } else {
            ::close(copy);
        }
    }
    gid_t gid = 0;
    if (waiting >= kMaxNotes || !personOf(f.uid, &gid)) {
        ::close(dir);
        return;
    }
    QJsonObject o = f.who;
    o.insert(QStringLiteral("event"), event);
    o.insert(QStringLiteral("path"), f.path);
    o.insert(QStringLiteral("size"), double(size));
    o.insert(QStringLiteral("dev"), QString::number(f.dev));
    o.insert(QStringLiteral("ino"), QString::number(f.ino));
    o.insert(QStringLiteral("at"), double(nowMs()));
    const QByteArray json = QJsonDocument(o).toJson(QJsonDocument::Compact);
    // Written under a hidden name, then given its own, so Downloads never reads half a note
    static quint64 counter = 0;
    const QByteArray stem = QByteArray::number(nowMs()) + '-' + QByteArray::number(++counter);
    const QByteArray tmp = ".n-" + stem, final = stem + ".json";
    const int fd = ::openat(dir, tmp.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd >= 0) {
        const bool ok = ::write(fd, json.constData(), size_t(json.size())) == json.size() && fchown(fd, f.uid, gid) == 0;
        ::close(fd);
        if (ok && ::renameat(dir, tmp.constData(), dir, final.constData()) == 0) ++m_told;
        else ::unlinkat(dir, tmp.constData(), 0);
    }
    ::close(dir);
    qCDebug(lcDl) << "told Downloads:" << event << f.path << size;
}
