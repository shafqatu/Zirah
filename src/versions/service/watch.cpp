#include "watch.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLoggingCategory>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <pwd.h>
#include <sys/fanotify.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

// QT_LOGGING_RULES="zirah.versions.debug=true" tells each thing it does
Q_LOGGING_CATEGORY(lcVer, "zirah.versions", QtInfoMsg)

namespace versions
{
namespace
{
constexpr quint64 kNames = FAN_CREATE | FAN_DELETE | FAN_RENAME | FAN_CLOSE_WRITE | FAN_ONDIR | FAN_EVENT_ON_CHILD;
constexpr int kMostFolders = 40000;   // of everyone's together
constexpr int kMostHeld = 4096;       // of each kind: opened, and changed lately
constexpr qint64 kAwhile = 10 * 1000, kSameProgram = 60 * 1000;
// The walk through a home goes in slices with a rest between them: a third of
// one core, not all of it, after each sign-in (a home of 40,000 folders took
// one core for seconds on end)
constexpr int kSlice = 6, kRest = 12;   // ms
// Files opened to read are taken from the gate's thread this often, all that
// came meanwhile together (one by one, waking up for each cost more than the
// rest of holding it); always before what happened to names is looked at
constexpr int kOpenedEvery = 10;   // ms
constexpr size_t kOpenedAtOnce = 512;   // or as soon as this many came (well below the 2000 on their way)

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

QByteArray join(const QByteArray &folder, const QByteArray &name) { return folder.endsWith('/') ? folder + name : folder + '/' + name; }
QByteArray folderOf(const QByteArray &path) { return path.left(std::max<qsizetype>(path.lastIndexOf('/'), 1)); }
QByteArray nameOf(const QByteArray &path) { return path.mid(path.lastIndexOf('/') + 1); }

bool sameState(const struct stat &a, const struct stat &b)
{
    return a.st_mtim.tv_sec == b.st_mtim.tv_sec && a.st_mtim.tv_nsec == b.st_mtim.tv_nsec && a.st_size == b.st_size;
}

// The file says the very same thing now (touched, or saved without a change).
// Only small ones are read again: bigger ones count as changed.
bool saysTheSame(const QByteArray &path, qint64 size, const QByteArray &hash)
{
    if (size > 1 << 20 || hash.isEmpty()) return false;
    const int fd = ::open(path.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    struct stat st{};
    const bool same = fd >= 0 && ::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == size && hashOf(fd, size) == hash;
    if (fd >= 0) ::close(fd);
    return same;
}

// Zirah's own file manager or desktop (what "Empty Trash" is clicked in)
// Asked for by the person, with Files: also where nothing is kept by itself (an older
// one is put back in a folder left alone, or with the keeping off, and can be undone)
bool mayBeAsked(Why why) { return why == Why::None || why == Why::Off || why == Why::Left; }

bool zirahsOwn(int pid)
{
    char exe[256];
    const ssize_t n = ::readlink(QByteArray("/proc/" + QByteArray::number(pid) + "/exe").constData(), exe, sizeof exe);
    const QByteArray path(exe, std::max<ssize_t>(n, 0));
    return path == "/usr/bin/zirah-files" || path == "/usr/bin/zirah-shell" || path == "/usr/libexec/zirah/zirah-shell";
}
}

Inode inodeOf(const QByteArray &path)
{
    struct statx sx{};
    if (::statx(AT_FDCWD, path.constData(), AT_SYMLINK_NOFOLLOW, STATX_INO | STATX_BTIME, &sx) != 0) return {};
    return {quint64(makedev(sx.stx_dev_major, sx.stx_dev_minor)), sx.stx_ino, qint64(sx.stx_btime.tv_sec) * 1000000000 + sx.stx_btime.tv_nsec};
}

Watch::Watch(Store &store, QObject *parent)
    : QObject(parent), m_store(store), m_gate(store.newFolder(), {
          [this](int fd, FileKey key, QByteArray path, bool gone) {
              // A program reading a whole home: not more than a few thousand on their way here
              if (m_onTheWay.fetch_add(1) > 2000) {
                  m_onTheWay.fetch_sub(1);
                  m_gate.setHeld(key, false);
                  ::close(fd);
                  return;
              }
              size_t waiting = 0;
              {
                  std::lock_guard l(m_openedLock);
                  m_opened.push_back({fd, key, std::move(path), gone});
                  waiting = m_opened.size();
              }
              if (waiting == 1) QMetaObject::invokeMethod(&m_openedTimer, qOverload<>(&QTimer::start), Qt::QueuedConnection);
              else if (waiting == kOpenedAtOnce) QMetaObject::invokeMethod(this, &Watch::takeOpened, Qt::QueuedConnection);   // (no waiting for the timer)
          },
          [this](const Copied &c) { QMetaObject::invokeMethod(this, [this, c] { copied(c); }, Qt::QueuedConnection); },
          {}})
{
    m_crawlTimer.setInterval(0);
    connect(&m_crawlTimer, &QTimer::timeout, this, &Watch::crawl);
    m_openedTimer.setInterval(kOpenedEvery);
    m_openedTimer.setSingleShot(true);
    connect(&m_openedTimer, &QTimer::timeout, this, &Watch::takeOpened);
    m_sweepTimer.setInterval(20000);
    connect(&m_sweepTimer, &QTimer::timeout, this, &Watch::sweep);
    connect(&m_signedIn, &QFileSystemWatcher::directoryChanged, this, [this] { refreshPeople(); });
}

Watch::~Watch()
{
    // Spares still as they were stand for nothing once nobody watches: else
    // each would count as a version the next time (as copies waiting for a
    // change do, the change may have been under way)
    for (auto it = m_pending.begin(); it != m_pending.end(); ++it) {
        quint64 opened = 0;
        struct stat st{};
        if (it->spare && m_gate.writers(it.key(), &opened) == 0 && opened && opened == it->opened && ::lstat(it->path.constData(), &st) == 0
            && keyOf(st) == it.key() && sameState(st, it->st))
            m_store.drop(it->id);
    }
    for (const Held &h : std::as_const(m_held)) ::close(h.fd);
    for (const Away &a : std::as_const(m_away))
        if (a.held >= 0) ::close(a.held);
    for (const Person &p : std::as_const(m_people)) ::close(p.mount);
    if (m_names >= 0) ::close(m_names);
}

bool Watch::start(std::function<void()> alive, QString *why)
{
    m_names = fanotify_init(FAN_CLASS_NOTIF | FAN_CLOEXEC | FAN_NONBLOCK | FAN_REPORT_DFID_NAME_TARGET | FAN_UNLIMITED_QUEUE | FAN_UNLIMITED_MARKS,
                            O_RDONLY | O_CLOEXEC | O_LARGEFILE);
    if (m_names < 0) {
        if (why) *why = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    m_gate.setAlive(std::move(alive));
    if (!m_gate.start(why)) return false;
    m_notifier = new QSocketNotifier(m_names, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &Watch::readEvents);
    m_sweepTimer.start();
    return true;
}

void Watch::watchOnly(uint uid, const QByteArray &home)
{
    m_test = true;
    watchPerson(uid, home);
}

// ---- People ----------------------------------------------------------------

void Watch::watchEveryone() { refreshPeople(); }

void Watch::refreshPeople()
{
    if (m_test) return;
    if (m_signedIn.directories().isEmpty()) m_signedIn.addPath(QStringLiteral("/run/user"));
    QSet<uint> here;
    for (const QString &name : QDir(QStringLiteral("/run/user")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        const uint uid = name.toUInt(&ok);
        // People, not the system's accounts; nor someone this computer is lent
        // to (59000–59099, src/lend/CONTRACT.md): their files stay in their own
        // space only, and nothing here may hold that space open
        if (ok && uid >= 1000 && uid < 60000 && !(uid >= 59000 && uid <= 59099)) here.insert(uid);
    }
    for (uint uid : m_people.keys())
        if (!here.contains(uid)) leavePerson(uid);
    for (uint uid : std::as_const(here)) {
        if (m_people.contains(uid)) continue;
        char buf[4096];
        passwd pw{}, *res = nullptr;
        if (getpwuid_r(uid, &pw, buf, sizeof buf, &res) != 0 || !res || !res->pw_dir) continue;
        watchPerson(uid, QFile::encodeName(QDir::cleanPath(QFile::decodeName(res->pw_dir))));
    }
}

bool Watch::watchPerson(uint uid, const QByteArray &home)
{
    if (home.size() < 2 || !home.startsWith('/')) return false;
    Person p;
    p.home = home;
    p.mount = ::open(home.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st{};
    if (p.mount < 0 || ::fstat(p.mount, &st) != 0 || st.st_uid != uid) {
        qCWarning(lcVer, "can't watch the home of %u", uid);
        if (p.mount >= 0) ::close(p.mount);
        return false;
    }
    p.dev = quint64(st.st_dev);
    p.root = handleOf(p.mount);
    if (p.root.isEmpty()) {
        qCWarning(lcVer, "the disk of %u's home can't say which file is which: no older versions there", uid);
        ::close(p.mount);
        return false;
    }
    m_gate.addMount(p.dev, ::fcntl(p.mount, F_DUPFD_CLOEXEC, 3));
    m_people.insert(uid, p);
    if (!m_store.choice(uid).on || m_paused) return true;
    m_folders.insert(p.root, {{}, home, uid, false});
    m_crawl.push_back({p.root, {}});
    startCrawl();
    return true;
}

void Watch::leavePerson(uint uid)
{
    const auto it = m_people.constFind(uid);
    if (it == m_people.constEnd()) return;
    const Handle root = it->root;
    const QByteArray trash = it->home + "/.local/share/Trash/files";
    dropUnder(root);
    dropUnder(folderAt(trash));
    const quint64 dev = it->dev;
    ::close(it->mount);
    m_people.erase(it);
    // (the gate's own copy too, once no one's home is on that disk: else it
    // would keep a home of its own, a lent one say, from ever being let go)
    bool still = false;
    for (const Person &p : std::as_const(m_people)) still = still || p.dev == dev;
    if (!still) m_gate.dropMount(dev);
}

QByteArray Watch::homeOf(uint uid) const { return m_people.value(uid).home; }

Watch::Person *Watch::personAt(const QByteArray &path, uint *uid)
{
    for (auto it = m_people.begin(); it != m_people.end(); ++it)
        if (within(path, it->home)) {
            *uid = it.key();
            return &*it;
        }
    return nullptr;
}

void Watch::choiceChanged(uint uid)
{
    const auto it = m_people.constFind(uid);
    if (it == m_people.constEnd()) return;
    const QByteArray home = it->home;
    leavePerson(uid);
    watchPerson(uid, home);
}

Why Watch::why(uint uid, const QByteArray &path, const struct stat *st) const
{
    const auto it = m_people.constFind(uid);
    if (it == m_people.constEnd() || !within(path, it->home) || path.size() <= it->home.size() + 1) return Why::Outside;
    const Choice choice = m_store.choice(uid);
    const QList<QByteArray> parts = path.mid(it->home.size() + 1).split('/');
    if (within(path, it->home + "/.local/share/Trash")) return Why::Trash;
    if (const Why top = topFolder(parts.first()); top != Why::None && parts.size() > 1) return top;
    for (const QByteArray &folder : choice.left)
        if (within(path, folder)) return Why::Left;
    QByteArray at = it->home;
    for (qsizetype i = 0; i + 1 < parts.size(); ++i) {
        if (parts.at(i).startsWith('.')) return Why::Hidden;
        at = join(at, parts.at(i));
        if (!folderKept(parts.at(i)) || ::faccessat(AT_FDCWD, join(at, "CACHEDIR.TAG").constData(), F_OK, AT_SYMLINK_NOFOLLOW) == 0) return Why::Kind;
    }
    if (parts.last().startsWith('.')) return Why::Hidden;
    if (!fileKept(parts.last())) return Why::Kind;
    if (st && quint64(st->st_dev) != it->dev) return Why::Elsewhere;
    if (st && st->st_size > kBiggest) return Why::Big;
    return choice.on ? Why::None : Why::Off;
}

// ---- Folders ---------------------------------------------------------------

bool Watch::folderKnown(const Handle &folder, uint *uid, bool *trash) const
{
    Handle at = folder;
    *trash = false;
    for (int depth = 0; depth < 200; ++depth) {
        const auto it = m_folders.constFind(at);
        if (it == m_folders.constEnd()) return false;
        *trash = *trash || it->trash;
        if (it->parent.isEmpty()) {
            *uid = it->uid;
            return true;
        }
        at = it->parent;
    }
    return false;
}

QByteArray Watch::pathOfFolder(const Handle &folder, uint *uid, bool *trash) const
{
    QList<QByteArray> parts;
    Handle at = folder;
    if (trash) *trash = false;
    for (int depth = 0; depth < 200; ++depth) {
        const auto it = m_folders.constFind(at);
        if (it == m_folders.constEnd()) return {};
        if (it->trash && trash) *trash = true;
        if (it->parent.isEmpty()) {
            if (uid) *uid = it->uid;
            QByteArray path = it->name;
            for (qsizetype i = parts.size(); i-- > 0;) path = join(path, parts.at(i));
            return path;
        }
        parts += it->name;
        at = it->parent;
    }
    return {};
}

Watch::Handle Watch::folderAt(const QByteArray &path) const
{
    const Handle h = handleAt(path);
    return m_folders.contains(h) ? h : Handle();
}

bool Watch::folderWanted(uint uid, const QByteArray &path, const QByteArray &name) const
{
    if (!folderKept(name)) return false;
    const QByteArray home = m_people.value(uid).home;
    if (folderOf(path) == home && topFolder(name) != Why::None) return false;
    for (const QByteArray &left : m_store.choice(uid).left)
        if (within(path, left)) return false;
    return true;
}

bool Watch::markFolder(const QByteArray &path, bool trash)
{
    if (fanotify_mark(m_names, FAN_MARK_ADD | FAN_MARK_ONLYDIR | FAN_MARK_DONT_FOLLOW, kNames, AT_FDCWD, path.constData()) != 0) return false;
    return trash || m_gate.mark(path);
}

void Watch::unmarkFolder(const QByteArray &path)
{
    fanotify_mark(m_names, FAN_MARK_REMOVE | FAN_MARK_DONT_FOLLOW, kNames, AT_FDCWD, path.constData());
    m_gate.unmark(path);
}

void Watch::watchTrash(uint uid)
{
    const auto it = m_people.find(uid);
    if (it == m_people.end()) return;
    const QByteArray path = it->home + "/.local/share/Trash/files";
    struct stat st{};
    const bool there = ::lstat(path.constData(), &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == uid && quint64(st.st_dev) == it->dev;
    const Handle h = there ? handleAt(path) : Handle();
    if (h == it->trash) return;
    // Deleted altogether and made anew since: the old one isn't it any more
    if (!it->trash.isEmpty()) m_folders.remove(it->trash);
    it->trash.clear();
    if (!h.isEmpty() && markFolder(path, true)) {
        m_folders.insert(h, {{}, path, uid, true});
        it->trash = h;
    }
    // What was deleted from it while nobody watched
    if (m_store.hideLost(uid, path, nowMs())) emit changed(uid);
}

void Watch::startCrawl()
{
    if (m_crawlTimer.isActive()) return;
    m_crawlTimer.setInterval(0);   // the first slice at once: a folder just made is watched as soon as can be
    m_crawlTimer.start();
}

// A few folders at a time, between everything else
void Watch::crawl()
{
    using clock = std::chrono::steady_clock;
    const clock::time_point until = clock::now() + std::chrono::milliseconds(kSlice);
    while (!m_crawl.empty() && clock::now() < until) {
        const Visit v = m_crawl.front();
        m_crawl.pop_front();
        visit(v);
    }
    if (!m_crawl.empty() && m_crawlTimer.interval() != kRest) m_crawlTimer.setInterval(kRest);
    if (m_crawl.empty()) {
        m_crawlTimer.stop();
        evict();
        for (uint uid : m_people.keys()) watchTrash(uid);
        qCInfo(lcVer, "watching %d folders, %d files held", folders(), held());
    }
}

void Watch::visit(const Visit &v)
{
    uint uid = 0;
    const QByteArray above = pathOfFolder(v.parent, &uid);
    if (above.isEmpty() || m_folders.size() >= kMostFolders) return;
    const QByteArray path = v.name.isEmpty() ? above : join(above, v.name);
    const Person person = m_people.value(uid);
    // (not O_NOATIME: that's only for a folder's owner, and the service can't act as one; its view of the homes is read-only anyway)
    const int fd = ::open(path.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        if (errno != ENOENT && errno != ENOTDIR && errno != ELOOP) qCWarning(lcVer, "can't look into %s: %s", path.constData(), std::strerror(errno));
        return;
    }
    struct stat st{};
    const Handle h = handleOf(fd);
    // Another disk (a stick, a share, a cloud drive) or a folder of things that can be made again: left alone
    if (h.isEmpty() || ::fstat(fd, &st) != 0 || quint64(st.st_dev) != person.dev || ::faccessat(fd, "CACHEDIR.TAG", F_OK, AT_SYMLINK_NOFOLLOW) == 0) {
        ::close(fd);
        return;
    }
    if (!markFolder(path, false)) {
        qCWarning(lcVer, "can't watch %s: %s", path.constData(), std::strerror(errno));
        if (v.name.isEmpty()) m_folders.remove(h);
        ::close(fd);
        return;
    }
    if (!v.name.isEmpty()) m_folders.insert(h, {v.parent, v.name, uid, false});

    DIR *dir = ::fdopendir(fd);
    if (!dir) {
        ::close(fd);
        return;
    }
    while (const dirent *d = ::readdir(dir)) {
        const QByteArray name(d->d_name);
        if (name == "." || name == "..") continue;
        int type = d->d_type;
        if (type == DT_UNKNOWN && ::fstatat(fd, d->d_name, &st, AT_SYMLINK_NOFOLLOW) == 0) type = S_ISDIR(st.st_mode) ? DT_DIR : S_ISREG(st.st_mode) ? DT_REG : DT_UNKNOWN;
        if (type == DT_DIR) {
            if (folderWanted(uid, join(path, name), name)) m_crawl.push_back({h, name});
        } else if (type == DT_REG && fileKept(name)) {
            // The ones changed last are held from the start: they're the ones likely to be replaced
            if (::fstatat(fd, d->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0 || st.st_size == 0 || st.st_size > kBiggest || st.st_uid != uid) continue;
            const Place place{h, name};
            if (m_held.contains(place)) continue;
            // Older than every one of the newest that are held already: it would only be let go of again
            const Ranks &recent = m_ranks[true];
            if (recent.size() >= size_t(kMostHeld) && timeOf(st) <= recent.begin()->first) continue;
            const int held = ::openat(fd, d->d_name, O_PATH | O_NOFOLLOW | O_CLOEXEC);
            if (held >= 0) hold(place, held, keyOf(st), true, timeOf(st));
        }
    }
    ::closedir(dir);
}

// A folder that's gone (its marks went with it)
void Watch::dropFolder(const Handle &folder)
{
    m_folders.remove(folder);
    for (auto it = m_held.begin(); it != m_held.end();) {
        if (it.key().folder == folder) it = letGo(it);
        else ++it;
    }
}

// A folder no longer watched, and all that's in it
void Watch::dropUnder(const Handle &folder)
{
    if (folder.isEmpty()) return;
    QSet<Handle> out{folder};
    for (bool more = true; more;) {
        more = false;
        for (auto it = m_folders.constBegin(); it != m_folders.constEnd(); ++it)
            if (!out.contains(it.key()) && out.contains(it->parent)) {
                out.insert(it.key());
                more = true;
            }
    }
    for (const Handle &h : std::as_const(out)) {
        const QByteArray path = pathOfFolder(h);
        if (!path.isEmpty()) unmarkFolder(path);
    }
    for (auto it = m_held.begin(); it != m_held.end();) {
        if (out.contains(it.key().folder)) it = letGo(it);
        else ++it;
    }
    for (const Handle &h : std::as_const(out)) m_folders.remove(h);
}

void Watch::pause()
{
    if (m_paused) return;
    m_paused = true;
    m_gate.unmarkAll();
    m_crawlTimer.stop();
    // Unwatched meanwhile: whoever writes to a spare isn't seen (looked at again as just copied)
    for (Pending &p : m_pending) p.opened = 0;
}

void Watch::resume()
{
    if (!m_paused) return;
    m_paused = false;
    for (auto it = m_folders.constBegin(); it != m_folders.constEnd(); ++it) {
        if (it->trash) continue;
        const QByteArray path = pathOfFolder(it.key());
        if (!path.isEmpty()) m_gate.mark(path);
    }
    if (!m_crawl.empty()) startCrawl();
    if (!m_test) refreshPeople();
}

// ---- Files held ------------------------------------------------------------

void Watch::letGo(Held &h)
{
    if (h.fd >= 0) ::close(h.fd);
    h.fd = -1;
    m_gate.setHeld(h.key, false);
}

QHash<Watch::Place, Watch::Held>::iterator Watch::letGo(QHash<Place, Held>::iterator it)
{
    m_ranks[it->recent].erase(it->at);
    letGo(*it);
    return m_held.erase(it);
}

Watch::Held Watch::take(const Place &place)
{
    const auto it = m_held.find(place);
    if (it == m_held.end()) return {};
    const Held h = *it;
    m_ranks[h.recent].erase(h.at);
    m_held.erase(it);
    m_gate.setHeld(h.key, false);
    return h;
}

void Watch::hold(const Place &place, int fd, const FileKey &key, bool recent, qint64 rank)
{
    auto it = m_held.find(place);
    if (it == m_held.end()) {
        it = m_held.insert(place, {});
    } else {
        if (it->fd >= 0) ::close(it->fd);
        if (it->fd >= 0 && !(it->key == key)) m_gate.setHeld(it->key, false);
        m_ranks[it->recent].erase(it->at);
    }
    *it = {fd, key, rank, recent, m_ranks[recent].emplace(rank, place)};
    m_gate.setHeld(key, true);
    if (m_held.size() > 2 * kMostHeld + 1024) evict();
}

void Watch::holdNow(const Place &place, const QByteArray &path)
{
    const int fd = ::open(path.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC);
    struct stat st{};
    if (fd < 0) return;
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size == 0 || st.st_size > kBiggest) {
        ::close(fd);
        Held h = take(place);
        letGo(h);
        return;
    }
    hold(place, fd, keyOf(st), true, timeOf(st));
}

// The lowest of each kind go, down to kMostHeld (the held are kept in that order: no list to sort)
void Watch::evict()
{
    for (const bool recent : {true, false})
        while (m_ranks[recent].size() > size_t(kMostHeld)) {
            Held h = take(m_ranks[recent].begin()->second);
            letGo(h);
        }
}

void Watch::takeOpened()
{
    std::vector<Opened> now;
    {
        std::lock_guard l(m_openedLock);
        now.swap(m_opened);
    }
    LastFolder last;
    for (const Opened &o : now) {
        m_onTheWay.fetch_sub(1);
        opened(o, &last);
    }
}

// A program opened it to read. If it saves by putting a new file in this
// one's place, what's held here is what it was. (Where it was then, as the
// gate saw it: what happened to names since is looked at after this.)
void Watch::opened(const Opened &o, LastFolder *last)
{
    const int fd = o.fd;
    const FileKey &key = o.key;
    bool gone = o.gone;
    const QByteArray path = o.path.isEmpty() ? pathOf(fd, &gone) : o.path;
    uint uid = 0;
    struct stat st{};
    Handle folder;
    if (!path.isEmpty()) {
        const QByteArray above = folderOf(path);
        if (last && last->path == above && !last->path.isEmpty()) {
            folder = last->handle;
        } else {
            folder = folderAt(above);
            if (last) *last = {above, folder};
        }
    }
    bool trash = false;
    if (folder.isEmpty() || !folderKnown(folder, &uid, &trash) || trash || ::fstat(fd, &st) != 0 || st.st_uid != uid) {
        m_gate.setHeld(key, false);
        ::close(fd);
        return;
    }
    if (gone) {   // replaced already, before this was heard
        m_gate.setHeld(key, false);
        if (::lstat(path.constData(), &st) == 0 && S_ISREG(st.st_mode)) replaced(uid, path, fd);
        else ::close(fd);
        return;
    }
    const Place place{folder, nameOf(path)};
    const auto it = m_held.constFind(place);
    hold(place, fd, key, it != m_held.constEnd() && it->recent, it != m_held.constEnd() && it->recent ? it->rank : ++m_rank);
}

void Watch::replaced(uint uid, const QByteArray &path, int fd)
{
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size == 0 || st.st_size > kBiggest || st.st_uid != uid) {
        ::close(fd);
        return;
    }
    const Kept last = m_store.newest(uid, path);
    if (last.id && ((last.time == timeOf(st) && last.size == st.st_size) || (st.st_size > kBig && nowMs() - last.kept < kHour))) {
        ::close(fd);
        return;
    }
    m_gate.copyHeld(fd, path, 0);
}

void Watch::copied(const Copied &c)
{
    const auto answer = c.tag ? m_asked.take(c.tag) : nullptr;
    uint uid = 0;
    const Person *person = c.path.isEmpty() ? nullptr : personAt(c.path, &uid);
    QByteArray path = c.path;
    bool wanted = !c.copy.isEmpty() && person && c.st.st_uid == uid;
    if (wanted) {
        const Why not_ = why(uid, path);
        wanted = c.tag ? mayBeAsked(not_) : not_ == Why::None;
    }
    if (wanted && c.before && c.held >= 0) {
        // It may have another name by now, or be in the Trash
        bool gone = false;
        const QByteArray now = pathOf(c.held, &gone);
        const bool inTrash = within(now, person->home + "/.local/share/Trash");
        if (gone && inTrash) wanted = false;   // deleted for good already
        else if (!gone && within(now, person->home)) path = now;
    } else if (wanted && !c.before && !c.tag && saysTheSame(path, c.st.st_size, c.hash)) {
        wanted = false;   // saved again without a change
    }
    qint64 id = 0;
    if (wanted) {
        State s;
        s.uid = uid;
        s.path = path;
        s.copy = c.copy;
        s.time = timeOf(c.st);
        s.size = c.st.st_size;
        s.hash = c.hash;
        s.inode = inodeOf(path);
        s.slow = c.slow;
        s.fixed = c.tag != 0;
        s.pending = c.before;
        if (!m_store.known(uid, path)) m_store.adopt(uid, path, s.inode);
        bool fresh = false;
        id = m_store.add(s, nowMs(), &fresh);
        qCDebug(lcVer, "%s: %s, %lld bytes: version %lld%s", path.constData(), c.before ? "about to change" : c.tag ? "asked for" : "replaced",
                static_cast<long long>(s.size), static_cast<long long>(id), fresh ? "" : " (the same as before)");
        if (id && fresh && c.before) {
            // One copied before (by another name, or forgotten by the gate): it was changed
            // since, or it's the same and this one takes its place
            if (const auto old = m_pending.find(c.key); old != m_pending.end()) {
                if (sameState(old->st, c.st)) m_store.drop(old->id);
                else m_store.settle(old->id);
                emit changed(old->uid);
                m_pending.erase(old);
            }
            Pending &p = m_pending[c.key];
            p.id = id;
            p.uid = uid;
            p.path = path;
            p.st = c.st;
            p.hash = c.hash;
            p.at = nowMs();
            settle(path);   // the program may have written and closed it already
        }
        if (fresh) emit changed(uid);
    } else if (!c.copy.isEmpty()) {
        ::unlink(QFile::encodeName(c.copy).constData());
    }
    if (c.held >= 0) {
        // Still in its place: held from now on, for whoever replaces it next
        struct stat st{};
        const Handle folder = c.before && person && ::fstat(c.held, &st) == 0 && st.st_nlink > 0 ? folderAt(folderOf(path)) : Handle();
        if (folder.isEmpty()) ::close(c.held);
        else hold({folder, nameOf(path)}, c.held, c.key, true, nowMs());
    }
    if (answer) answer(c, id);
}

// A copy was made because a program was about to change the file. Did it?
// One left as it was is kept a while, as a spare: whoever opens it to write
// next needs no copy of their own. (Programs that open a file to write again
// and again, writing nothing, had it copied each time: the Acer's copiers
// never rested.)
void Watch::settle(const QByteArray &path)
{
    for (auto it = m_pending.begin(); it != m_pending.end();) {
        if (!path.isEmpty() && it->path != path) {
            ++it;
            continue;
        }
        struct stat st{};
        const bool there = ::lstat(it->path.constData(), &st) == 0;
        const bool same = there && keyOf(st) == it.key();   // the same file by this name
        const bool changedSince = !same || !sameState(st, it->st);
        quint64 opened = 0;
        const int writers = m_gate.writers(it.key(), &opened);
        // A spare nobody has opened to write since it was last found as it was: what's in it is what was
        const bool untouched = it->spare && writers == 0 && opened && opened == it->opened;
        // Not written to since: not even with its time set back after (that moves its ctime on)
        const bool asItWas = same && sameState(st, it->st) && st.st_ctim.tv_sec == it->st.st_ctim.tv_sec && st.st_ctim.tv_nsec == it->st.st_ctim.tv_nsec;
        // (only read again when it may tell)
        const auto sameWords = [&] { return there && st.st_size == it->st.st_size && writers == 0 && saysTheSame(it->path, st.st_size, it->hash); };
        enum { Wait, Settle, Drop, Spare } what = Wait;
        bool timeSetBack = false;
        if (!changedSince && writers > 0)
            what = nowMs() - it->at > kDay ? Drop : Wait;
        else if (!changedSince)
            // Else written to, its time set back after: what was is in the copy (and what is now is copied next time)
            what = untouched || asItWas || sameWords() ? Spare : (timeSetBack = true, Settle);
        else if (untouched && !there)
            what = Drop;   // deleted, nothing written: as if no copy had been made (one put in its place is copied then)
        else if (untouched && same && st.st_size == it->st.st_size)
            what = Spare;   // only touched: nobody opened it to write
        else if (sameWords())
            what = same ? Spare : Drop;   // touched, or saved again without a change
        else
            what = Settle;
        if (what == Spare) {
            if (spare(it, st, opened, !untouched)) {
                ++it;
                continue;
            }
            if (!it->id) {   // kept by now, as it was or on purpose
                it = m_pending.erase(it);
                continue;
            }
            what = Drop;
        }
        if (what == Settle) {
            m_store.settle(it->id);
            if (timeSetBack) m_gate.uncopied(it.key());
            emit changed(it->uid);
            it = m_pending.erase(it);
        } else if (what == Drop) {
            // Nobody has it open to write any more, and it's as it was: nothing to go back from
            drop(it);
            it = m_pending.erase(it);
        } else {
            ++it;
        }
    }
    trimSpares();
}

// Kept as a spare, as the file is now (`st`), if it may be: false if not, and
// its id 0 if it needn't be (its version is kept by now, as it was or on purpose).
// `used`: someone opened it to write since it was last found so.
bool Watch::spare(Pendings::iterator it, const struct stat &st, quint64 opened, bool used)
{
    if (nowMs() - it->at > kDay || why(it->uid, it->path, &st) != Why::None) return false;
    const int waiting = m_store.waiting(it->id);
    if (waiting <= 0) {
        if (waiting == 0) it->id = 0;
        return false;
    }
    // At the file's own time (lists leave out the file as it is, by its time), also
    // when it says the same at another time now: that's this copy too
    if (!m_store.retime(it->id, timeOf(st))) return false;
    if (!sameState(st, it->st)) m_gate.restate(it.key(), st);
    it->st = st;
    it->spare = true;
    it->opened = opened;
    if (used || !it->seen) it->seen = nowMs();
    if (used) ++it->uses;
    return true;
}

void Watch::drop(Pendings::iterator it)
{
    if (m_store.drop(it->id)) m_gate.uncopied(it.key());
}

// Spares take room meant for versions: a tenth of it at most, and 256 of them. One
// not seen for a while goes first. When all were seen lately, the newest that was
// never needed again goes: a program going over more files than fit, again and again,
// finds the first ones still there (were the one seen least lately to go, it would be
// the one needed next, each time). Else the one seen least lately.
void Watch::trimSpares()
{
    constexpr int kMostSpares = 256;
    constexpr qint64 kLately = 5 * 60 * 1000;
    const qint64 most = m_store.cap() / 10;   // (big ones fit: one that doesn't is copied again each time)
    int count = 0;
    qint64 bytes = 0;
    for (const Pending &p : std::as_const(m_pending))
        if (p.spare) {
            ++count;
            bytes += p.st.st_size;
        }
    while (count > kMostSpares || bytes > most) {
        auto stalest = m_pending.end(), newest = m_pending.end();
        for (auto it = m_pending.begin(); it != m_pending.end(); ++it) {
            quint64 opened = 0;
            if (!it->spare || m_gate.writers(it.key(), &opened) != 0 || opened != it->opened) continue;   // being written to
            if (stalest == m_pending.end() || it->seen < stalest->seen) stalest = it;
            if (it->uses <= 1 && (newest == m_pending.end() || it->seen > newest->seen || (it->seen == newest->seen && it->opened > newest->opened))) newest = it;
        }
        if (stalest == m_pending.end()) return;   // all of them being written to
        const auto out = newest == m_pending.end() || nowMs() - stalest->seen > kLately ? stalest : newest;
        --count;
        bytes -= out->st.st_size;
        drop(out);
        m_pending.erase(out);
    }
}

bool Watch::isTheFile(const QByteArray &path, const struct stat &st, const Kept &version) const
{
    if (version.time != timeOf(st) || version.size != st.st_size) return false;
    if (version.size > 1 << 20) return true;   // (too big to read again)
    const QByteArray hash = m_store.hashOf(version.id);
    return hash.isEmpty() || saysTheSame(path, version.size, hash);
}

void Watch::forgotten()
{
    m_gate.forgetCopies();
    settle({});
}

void Watch::keepNow(uint uid, const QByteArray &path, std::function<void(qint64)> done)
{
    struct stat st{};
    const int fd = ::open(path.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0 || ::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != uid || !mayBeAsked(why(uid, path, &st))) {
        if (fd >= 0) ::close(fd);
        done(0);
        return;
    }
    if (st.st_size == 0) {   // (an empty file has nothing to keep)
        ::close(fd);
        done(0);
        return;
    }
    const quint64 tag = ++m_tag;
    m_asked.insert(tag, [done = std::move(done)](const Copied &, qint64 id) { done(id); });
    m_gate.copyHeld(fd, path, tag);
}

void Watch::sweep()
{
    settle({});
    if (!m_paused)
        for (uint uid : m_people.keys()) watchTrash(uid);
    const qint64 now = nowMs();
    for (auto it = m_away.begin(); it != m_away.end();) {
        if (now - it->at > kSameProgram) {
            if (it->held >= 0) ::close(it->held);
            it = m_away.erase(it);
        } else {
            ++it;
        }
    }
    m_linked.removeIf([before = nowMs() - kAwhile](auto it) { return it.value() < before; });
    // Held files that are nowhere any more: their room goes back to the disk
    for (auto it = m_held.begin(); it != m_held.end();) {
        struct stat st{};
        if (::fstat(it->fd, &st) == 0 && st.st_nlink > 0) ++it;
        else it = letGo(it);
    }
}

// ---- What happened ---------------------------------------------------------

void Watch::readEvents()
{
    alignas(fanotify_event_metadata) char buf[65536];
    for (;;) {
        ssize_t len = ::read(m_names, buf, sizeof buf);
        if (len <= 0) return;   // EAGAIN: all read
        // Files opened to read before these names changed are placed first, each where the gate saw it.
        // A program's open is answered only once it's on its way here, so whatever the program did after
        // (a save over the file, a rename) is among these events or later ones, never earlier ones.
        takeOpened();
        for (auto *m = reinterpret_cast<fanotify_event_metadata *>(buf); FAN_EVENT_OK(m, len); m = FAN_EVENT_NEXT(m, len)) {
            if (m->vers != FANOTIFY_METADATA_VERSION) return;
            if (m->fd >= 0) ::close(m->fd);
            if (m->mask & FAN_Q_OVERFLOW) continue;   // (the queue has no limit)
            Event e;
            e.mask = m->mask;
            e.pid = m->pid;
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
                    Handle key(reinterpret_cast<const char *>(&fh->handle_type), qsizetype(sizeof fh->handle_type));
                    key.append(bytes, qsizetype(fh->handle_bytes));
                    QByteArray name;
                    if (type != FAN_EVENT_INFO_TYPE_FID && type != FAN_EVENT_INFO_TYPE_DFID) {
                        const char *n = bytes + fh->handle_bytes;
                        name = QByteArray(n, qsizetype(qstrnlen(n, size_t(p + h->len - n))));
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

void Watch::handle(const Event &e)
{
    if (e.name.contains('/') || e.oldName.contains('/') || e.newName.contains('/')) return;
    if (e.mask & FAN_ONDIR) return folderEvent(e);
    // One event may say several things (made and closed, close together)
    if (e.mask & FAN_CREATE) {
        uint uid = 0;
        bool trash = false;
        const QByteArray folder = pathOfFolder(e.dir, &uid, &trash);
        if (!folder.isEmpty() && !trash) {
            const QByteArray path = join(folder, e.name);
            struct stat st{};
            const bool file = ::lstat(path.constData(), &st) == 0 && S_ISREG(st.st_mode);
            if (file && st.st_nlink > 1) m_linked.insert(e.file, nowMs());
            appeared({e.dir, e.name}, path, uid, e.pid);
            // Written before it had a name (Qt's programs save a new file so): nothing else tells of that writing
            if (file && st.st_size > 0 && st.st_uid == uid && fileKept(e.name)) holdNow({e.dir, e.name}, path);
        }
    }
    if (e.mask & FAN_RENAME) renamed(e);
    if (e.mask & FAN_CLOSE_WRITE) closed(e);
    if (e.mask & FAN_DELETE) deleted(e);
}

void Watch::folderEvent(const Event &e)
{
    uint uid = 0;
    bool trash = false;
    if (e.mask & FAN_CREATE) {
        const QByteArray above = pathOfFolder(e.dir, &uid, &trash);
        if (!above.isEmpty() && !trash && folderWanted(uid, join(above, e.name), e.name)) {
            m_crawl.push_back({e.dir, e.name});
            startCrawl();
        }
    }
    if (e.mask & FAN_RENAME) {
        const QByteArray from = pathOfFolder(e.oldDir, &uid), above = pathOfFolder(e.newDir, &uid, &trash);
        QByteArray to = above.isEmpty() ? QByteArray() : join(above, e.newName);
        if (to.isEmpty() && !from.isEmpty()) {   // out of what's watched: where to?
            const int fd = openHandle(m_people.value(uid).mount, e.file);
            if (fd >= 0) {
                to = pathOf(fd);
                ::close(fd);
            }
            watchTrash(uid);
        }
        if (!from.isEmpty() && !to.isEmpty()) m_store.moved(uid, join(from, e.oldName), to, true);
        const bool wanted = !above.isEmpty() && !trash && folderWanted(uid, to, e.newName);
        if (const auto it = m_folders.find(e.file); it != m_folders.end()) {
            if (wanted || trash) {   // everything in it comes along
                it->parent = e.newDir;
                it->name = e.newName;
            } else {
                // (its marks come off by its new path)
                it->parent.clear();
                it->name = to;
                dropUnder(e.file);
            }
        } else if (wanted) {
            m_crawl.push_back({e.newDir, e.newName});
            startCrawl();
        }
    }
    if (e.mask & FAN_DELETE) {
        const QByteArray above = pathOfFolder(e.dir, &uid, &trash);
        if (!above.isEmpty() && trash) {
            const QByteArray path = join(above, e.name);
            if (zirahsOwn(e.pid)) m_store.forget(uid, path, true);
            else m_store.hide(uid, path, true, nowMs());
            emit changed(uid);
        }
        if (m_folders.contains(e.file)) dropFolder(e.file);
    }
}

void Watch::renamed(const Event &e)
{
    uint uid = 0;
    bool trash = false;
    const QByteArray oldFolder = pathOfFolder(e.oldDir, &uid), newFolder = pathOfFolder(e.newDir, &uid, &trash);
    if (oldFolder.isEmpty() && newFolder.isEmpty()) return;
    const QByteArray from = oldFolder.isEmpty() ? QByteArray() : join(oldFolder, e.oldName);
    QByteArray to = newFolder.isEmpty() ? QByteArray() : join(newFolder, e.newName);
    if (to.isEmpty()) {   // out of what's watched: where to? (and the Trash may be new)
        const int fd = openHandle(m_people.value(uid).mount, e.file);
        if (fd >= 0) {
            to = pathOf(fd);
            ::close(fd);
        }
        watchTrash(uid);
    }
    const Place oldPlace{e.oldDir, e.oldName}, newPlace{e.newDir, e.newName};
    Held moving = from.isEmpty() ? Held{} : take(oldPlace);
    struct stat st{};

    if (!newFolder.isEmpty() && !trash && fileKept(e.newName)) {
        // What stood there before, if it isn't the one that just moved in
        Held before = take(newPlace);
        if (before.fd >= 0) {
            const int fd = openHandle(m_people.value(uid).mount, e.file);
            const bool other = fd >= 0 && ::fstat(fd, &st) == 0 && !(keyOf(st) == before.key);
            if (fd >= 0) ::close(fd);
            if (other) replaced(uid, to, before.fd);
            else ::close(before.fd);
        }
        appeared(newPlace, to, uid, e.pid);
    }
    if (!from.isEmpty() && !to.isEmpty()) {
        // Is there a file by the old name already? Then a program set the old one aside
        // and wrote a new one: the versions stay with the name, and the one set aside is one of them
        const bool again = ::lstat(from.constData(), &st) == 0 && S_ISREG(st.st_mode);
        if (!trash && again && fileKept(e.oldName)) {
            if (moving.fd >= 0) {
                replaced(uid, from, moving.fd);
                moving.fd = -1;
            }
        } else {
            if (!trash && fileKept(e.oldName)) {
                // Perhaps in a moment (editors that rename the old one, then write): remembered for that long
                Away &a = m_away[oldPlace];
                if (a.held >= 0) ::close(a.held);
                a = {newPlace, to, moving.fd >= 0 ? ::fcntl(moving.fd, F_DUPFD_CLOEXEC, 3) : -1, moving.key, e.pid, nowMs()};
            }
            m_store.moved(uid, from, to, false);
        }
        // A copy waiting for its change goes by the file's name too
        for (Pending &p : m_pending)
            if (p.path == from) p.path = to;
    }
    if (moving.fd >= 0) {
        if (!newFolder.isEmpty() && !trash && fileKept(e.newName)) hold(newPlace, moving.fd, moving.key, moving.recent, moving.rank);
        else ::close(moving.fd);
    } else if (!newFolder.isEmpty() && !trash && fileKept(e.newName)) {
        holdNow(newPlace, to);
    }
}

// A file by this name is here again. If one was renamed or deleted under the
// same program's hands a moment ago, that was a save: its versions come back
// to the name, and the old file is the newest of them.
void Watch::appeared(const Place &place, const QByteArray &path, uint uid, int pid)
{
    const auto it = m_away.constFind(place);
    if (it == m_away.constEnd()) return;
    const Away a = *it;
    const qint64 age = nowMs() - a.at;
    if (age > (a.pid == pid ? kSameProgram : kAwhile) || (!a.path.isEmpty() && a.pid != pid)) return;
    m_away.erase(it);
    if (!a.path.isEmpty()) m_store.moved(uid, a.path, path, false);
    if (a.held >= 0) replaced(uid, path, a.held);
}

void Watch::closed(const Event &e)
{
    uint uid = 0;
    bool trash = false;
    const QByteArray folder = pathOfFolder(e.dir, &uid, &trash);
    if (folder.isEmpty() || trash || !fileKept(e.name)) return;
    const QByteArray path = join(folder, e.name);
    struct stat st{};
    if (::lstat(path.constData(), &st) != 0 || !S_ISREG(st.st_mode)) return;
    const FileKey key = keyOf(st);
    m_gate.closed(key);
    settle(path);
    if (st.st_uid == uid) holdNow({e.dir, e.name}, path);
}

// Deleted by this name, but it was given another one first: that's a move as
// well. Qt's programs move files to the Trash this way (link, then unlink).
QByteArray Watch::otherName(const Event &e, uint uid)
{
    const auto person = m_people.constFind(uid);
    if (person == m_people.constEnd()) return {};
    const int fd = openHandle(person->mount, e.file);
    if (fd < 0) return {};   // gone for good
    struct stat st{}, there{};
    bool gone = false;
    const QByteArray path = pathOf(fd, &gone);
    const bool is = !gone && ::fstat(fd, &st) == 0 && ::lstat(path.constData(), &there) == 0 && keyOf(there) == keyOf(st);
    ::close(fd);
    // (a file that always had two names keeps its versions by this one: it may be written anew)
    if (!is || !(m_linked.remove(e.file) || within(path, person->home + "/.local/share/Trash/files"))) return {};
    return path;
}

void Watch::deleted(const Event &e)
{
    uint uid = 0;
    bool trash = false;
    const QByteArray folder = pathOfFolder(e.dir, &uid, &trash);
    if (folder.isEmpty()) return;
    const QByteArray path = join(folder, e.name);
    if (trash) {   // deleted for good
        if (!m_store.known(uid, path)) return;
        if (zirahsOwn(e.pid)) m_store.forget(uid, path, false);
        else m_store.hide(uid, path, false, nowMs());
        emit changed(uid);
        return;
    }
    if (!fileKept(e.name)) return;
    if (const QByteArray to = otherName(e, uid); !to.isEmpty() && to != path) {
        Event moved = e;
        moved.oldDir = e.dir;
        moved.oldName = e.name;
        moved.newDir = handleAt(to.left(to.lastIndexOf('/')));
        moved.newName = to.mid(to.lastIndexOf('/') + 1);
        renamed(moved);
        watchTrash(uid);   // (it may be new)
        return;
    }
    const Place place{e.dir, e.name};
    struct stat st{};
    Held h = take(place);
    if (h.fd >= 0 && ::lstat(path.constData(), &st) == 0 && keyOf(st) == h.key) {   // there's a new one, held already
        hold(place, h.fd, h.key, h.recent, h.rank);
        return;
    }
    // Deleted, perhaps to be written anew in a moment
    Away &a = m_away[place];
    if (a.held >= 0) ::close(a.held);
    a = {{}, {}, h.fd, h.key, e.pid, nowMs()};
    if (::lstat(path.constData(), &st) == 0 && S_ISREG(st.st_mode)) appeared(place, path, uid, e.pid);
}
}
