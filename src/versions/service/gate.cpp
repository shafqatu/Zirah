#include "gate.h"

#include "../core/opens.h"
#include "../core/rules.h"

#include <QCryptographicHash>
#include <QFile>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <string_view>
#include <sys/eventfd.h>
#include <sys/fanotify.h>
#include <sys/sendfile.h>
#include <unistd.h>

namespace versions
{
namespace
{
constexpr quint64 kMask = FAN_OPEN_PERM | FAN_EVENT_ON_CHILD;
constexpr qint64 kPatience = 3000;   // ms: a program never waits longer for a copy
constexpr int kRemembered = 20000;   // files whose last copy is remembered
// The same file is copied again after a pause at least this long (ms), and as long
// as copying it this often would take (ms per MB): a file written over and over
// isn't copied over and over. (Saves within five minutes count as one anyway.)
constexpr qint64 kPause = 1000, kPausePerMB = 100;

qint64 steady()
{
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return qint64(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
}

QByteArray self(int fd) { return "/proc/self/fd/" + QByteArray::number(fd); }

int openSyscall(int thread)
{
    char path[48];
    std::snprintf(path, sizeof path, "/proc/%d/syscall", thread);
    return ::open(path, O_RDONLY | O_CLOEXEC);
}

// Zirah's readers that seal themselves before they read a byte of anyone's
// files (src/search/reader/sandbox.h, src/audio/scan/sandbox.h: seccomp, no
// opening for writing; Landlock, reading only; no file may grow): they can't
// write, rename or delete a file, so nothing they read is replaced by them.
// Search's reader reads every document in a home; held, those would only push
// out the files the person's own programs opened.
bool sealedReader(int thread)
{
    char link[48], exe[64];
    std::snprintf(link, sizeof link, "/proc/%d/exe", thread);
    const ssize_t n = ::readlink(link, exe, sizeof exe);
    const std::string_view e(exe, size_t(std::max<ssize_t>(n, 0)));
    return e == "/usr/libexec/zirah-search-read" || e == "/usr/libexec/zirah-audio-scan";
}

bool sameState(const struct stat &a, const struct stat &b)
{
    return a.st_mtim.tv_sec == b.st_mtim.tv_sec && a.st_mtim.tv_nsec == b.st_mtim.tv_nsec && a.st_size == b.st_size;
}

// All of `in` into `out`, in the kernel where it can be
bool copyBytes(int in, int out, qint64 size)
{
    loff_t from = 0;
    bool range = true;
    while (from < size) {
        const size_t want = size_t(std::min<qint64>(size - from, 16 << 20));
        ssize_t n = range ? ::copy_file_range(in, &from, out, nullptr, want, 0) : ::sendfile(out, in, &from, want);
        if (n < 0 && range && from == 0) {   // another file system
            range = false;
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return false;
        if (n == 0) break;   // it got shorter meanwhile
    }
    return from == size;
}

}

QByteArray hashOf(int fd, qint64 size)
{
    QCryptographicHash h(QCryptographicHash::Blake2b_256);
    QByteArray buf(qsizetype(std::min<qint64>(std::max<qint64>(size, 1), 1 << 20)), Qt::Uninitialized);
    for (off_t at = 0;;) {
        const ssize_t n = ::pread(fd, buf.data(), size_t(buf.size()), at);
        if (n <= 0) return n == 0 ? h.result() : QByteArray();
        h.addData(QByteArrayView(buf.constData(), n));
        at += n;
    }
}

FileKey keyOf(const struct stat &st) { return {quint64(st.st_dev), quint64(st.st_ino)}; }
qint64 timeOf(const struct stat &st) { return qint64(st.st_mtim.tv_sec) * 1000 + st.st_mtim.tv_nsec / 1000000; }

QByteArray handleOf(int fd)
{
    alignas(file_handle) char buf[sizeof(file_handle) + MAX_HANDLE_SZ];
    auto *fh = reinterpret_cast<file_handle *>(buf);
    fh->handle_bytes = MAX_HANDLE_SZ;
    int mount = 0;
    if (name_to_handle_at(fd, "", fh, &mount, AT_EMPTY_PATH) != 0) return {};
    QByteArray k(reinterpret_cast<const char *>(&fh->handle_type), qsizetype(sizeof fh->handle_type));
    k.append(reinterpret_cast<const char *>(fh->f_handle), qsizetype(fh->handle_bytes));
    return k;
}

QByteArray handleAt(const QByteArray &path)
{
    alignas(file_handle) char buf[sizeof(file_handle) + MAX_HANDLE_SZ];
    auto *fh = reinterpret_cast<file_handle *>(buf);
    fh->handle_bytes = MAX_HANDLE_SZ;
    int mount = 0;
    // (a link's own: as O_PATH | O_NOFOLLOW would open it, without opening it)
    if (name_to_handle_at(AT_FDCWD, path.constData(), fh, &mount, 0) != 0) return {};
    QByteArray k(reinterpret_cast<const char *>(&fh->handle_type), qsizetype(sizeof fh->handle_type));
    k.append(reinterpret_cast<const char *>(fh->f_handle), qsizetype(fh->handle_bytes));
    return k;
}

int openHandle(int mount, const QByteArray &handle)
{
    const int bytes = int(handle.size()) - int(sizeof(int));
    if (bytes <= 0 || bytes > MAX_HANDLE_SZ) return -1;
    alignas(file_handle) char buf[sizeof(file_handle) + MAX_HANDLE_SZ];
    auto *fh = reinterpret_cast<file_handle *>(buf);
    fh->handle_bytes = uint(bytes);
    std::memcpy(&fh->handle_type, handle.constData(), sizeof(int));
    std::memcpy(fh->f_handle, handle.constData() + sizeof(int), size_t(bytes));
    return ::open_by_handle_at(mount, fh, O_PATH | O_CLOEXEC);
}

QByteArray pathOf(int fd, bool *deleted)
{
    char path[PATH_MAX + 16];
    const ssize_t n = ::readlink(self(fd).constData(), path, sizeof path);
    if (deleted) *deleted = false;
    if (n <= 0) return {};
    QByteArray p(path, n);
    struct stat st{};
    if (p.endsWith(" (deleted)") && ::fstat(fd, &st) == 0 && st.st_nlink == 0) {
        p.chop(10);
        if (deleted) *deleted = true;
    }
    return p;
}

Gate::Gate(const QString &newFolder, Calls calls) : m_newFolder(newFolder), m_calls(std::move(calls)), m_biggest(kBiggest) {}

Gate::Mount::Mount(int fd) : fd(fd)
{
    struct statx sx{};
    if (::statx(fd, "", AT_EMPTY_PATH, STATX_MNT_ID, &sx) == 0 && (sx.stx_mask & STATX_MNT_ID)) id = sx.stx_mnt_id;
}

Gate::Mount::~Mount() { ::close(fd); }

Gate::~Gate()
{
    m_stop = true;
    if (m_wake >= 0) {
        const quint64 one = 1;
        (void)!::write(m_wake, &one, sizeof one);
    }
    m_work.notify_all();
    if (m_answers.joinable()) m_answers.join();
    for (std::thread &t : m_copiers) t.join();
    if (m_fd >= 0) ::close(m_fd);   // everyone still waiting is let through
    if (m_wake >= 0) ::close(m_wake);
    for (const Opener &o : m_openers)
        if (o.syscall >= 0) ::close(o.syscall);
}

bool Gate::start(QString *why)
{
    m_fd = fanotify_init(FAN_CLASS_CONTENT | FAN_CLOEXEC | FAN_NONBLOCK | FAN_REPORT_TID | FAN_UNLIMITED_QUEUE | FAN_UNLIMITED_MARKS, O_RDONLY | O_LARGEFILE | O_CLOEXEC);
    m_wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (m_fd < 0 || m_wake < 0) {
        if (why) *why = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    m_own[0] = int(gettid());   // (the thread that watches, whose reads are its own too)
    m_answers = std::thread([this] { answerLoop(); });
    for (int i = 0; i < kCopiers; ++i) m_copiers.emplace_back([this] { copyLoop(); });
    return true;
}

bool Gate::mark(const QByteArray &folder) { return fanotify_mark(m_fd, FAN_MARK_ADD | FAN_MARK_ONLYDIR | FAN_MARK_DONT_FOLLOW, kMask, AT_FDCWD, folder.constData()) == 0; }
void Gate::unmark(const QByteArray &folder) { fanotify_mark(m_fd, FAN_MARK_REMOVE | FAN_MARK_DONT_FOLLOW, kMask, AT_FDCWD, folder.constData()); }
void Gate::unmarkAll() { fanotify_mark(m_fd, FAN_MARK_FLUSH, 0, AT_FDCWD, nullptr); }

void Gate::addMount(quint64 dev, int fd)
{
    auto mount = std::make_shared<const Mount>(fd);
    std::lock_guard l(m_lock);
    if (!m_mounts.contains(dev)) m_mounts.insert(dev, std::move(mount));
}

void Gate::dropMount(quint64 dev)
{
    std::shared_ptr<const Mount> gone;   // (closed once the copier using it is done too)
    std::lock_guard l(m_lock);
    gone = m_mounts.take(dev);
}

void Gate::allow(int fd)
{
    fanotify_response r{};
    r.fd = fd;
    r.response = FAN_ALLOW;
    while (::write(m_fd, &r, sizeof r) < 0 && errno == EINTR) {}
}

void Gate::answerLoop()
{
    pthread_setname_np(pthread_self(), "versions-gate");
    alignas(fanotify_event_metadata) char buf[32768];
    qint64 fed = 0;
    while (!m_stop) {
        pollfd q[2] = {{m_fd, POLLIN, 0}, {m_wake, POLLIN, 0}};
        int wait = 3000;        // nothing to do: only to tell systemd it's alive (WatchdogSec=8)
        {
            std::lock_guard l(m_lock);
            if (!m_copying.isEmpty()) wait = 100;   // someone is waiting for a copy
        }
        const int got = ::poll(q, 2, wait);
        const qint64 now = steady();
        if (now - fed >= 2500) {
            fed = now;
            if (m_calls.alive) m_calls.alive();
        }
        if (got > 0 && (q[0].revents & POLLIN)) {
            ssize_t len = ::read(m_fd, buf, sizeof buf);
            for (auto *m = reinterpret_cast<fanotify_event_metadata *>(buf); len > 0 && FAN_EVENT_OK(m, len); m = FAN_EVENT_NEXT(m, len)) {
                if (m->vers != FANOTIFY_METADATA_VERSION || m->fd < 0) continue;
                decide(m->fd, m->pid);
            }
        }
        // Copies that take too long: the programs go on, the copy is thrown away if the file changes under it
        std::lock_guard l(m_lock);
        for (const std::shared_ptr<Job> &job : std::as_const(m_copying))
            if (!job->answered && job->until <= now) release(*job);
    }
}

// The thread's /proc/<thread>/syscall, kept for the next question (most come
// from a few threads one after another)
Gate::Opener &Gate::opener(int thread)
{
    for (Opener &o : m_openers)
        if (o.thread == thread && o.syscall >= 0) return o;
    Opener &o = m_openers[m_nextOpener++ % m_openers.size()];
    if (o.syscall >= 0) ::close(o.syscall);
    o = {thread, openSyscall(thread), -1};
    return o;
}

bool Gate::own(int thread) const
{
    for (const std::atomic<int> &t : m_own)
        if (t.load(std::memory_order_relaxed) == thread) return true;
    return false;
}

// One question. Either answered here, or handed to a copier, who answers it.
void Gate::decide(int fd, int thread)
{
    const auto through = [&] {
        allow(fd);
        ::close(fd);
    };
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size == 0 || st.st_size > m_biggest || st.st_uid < 1000 || st.st_uid >= 60000) return through();
    const FileKey key = keyOf(st);
    bool held = false;
    {
        std::lock_guard l(m_lock);
        held = m_held.contains(key);
    }
    // What the thread is about to do: its own call says (its /proc/<thread>/syscall, kept from the last question)
    Opener *o = &opener(thread);
    Intent intent = Intent::Unknown;
    if (o->syscall < 0 || !intentAt(o->syscall, thread, &intent)) {
        // Ended, and its number is another thread's now (or it couldn't be opened)
        if (o->syscall >= 0) ::close(o->syscall);
        *o = {thread, openSyscall(thread), -1};
        if (o->syscall < 0 || !intentAt(o->syscall, thread, &intent)) intent = Intent::Unknown;
    }
    if (intent == Intent::Read) {
        // Held already: nothing to do. Reads that never lead to a save: this service's own, and Zirah's sealed readers'
        if (!held && o->sealed < 0) o->sealed = sealedReader(thread);
        if (held || o->sealed || own(thread)) return through();
        bool gone = false;
        QByteArray path = pathOf(fd, &gone);   // as the program's walls show it: only its last part counts here
        if (!fileKept(path.mid(path.lastIndexOf('/') + 1))) return through();
        bool same = false;
        const int place = placeOf(fd, key, &same);
        if (place >= 0) {
            setHeld(key, true);
            if (!same) path.clear();   // (another view of the disk: the receiver looks for itself)
            m_calls.opened(place, key, path, gone);
        }
        return through();
    }
    const QByteArray path = pathOf(fd);
    if (!fileKept(path.mid(path.lastIndexOf('/') + 1))) return through();

    std::unique_lock l(m_lock);
    if (m_writers.size() > kRemembered) m_writers.clear();   // (closings missed: a folder no longer watched)
    ++m_writers[key];   // (a reader taken for a writer is never counted off: its copy goes after a day)
    if (m_before.size() > kRemembered) m_before.clear();
    Before &before = m_before[key];   // (a new one: nothing kept, never tried)
    before.opened = ++m_opened;       // it may be written to from now on, whatever comes of this
    // A copy of it is being made right now: this one waits for the same copy
    if (const auto going = m_copying.constFind(key); going != m_copying.constEnd() && !(*going)->answered) {
        (*going)->waiting.push_back(fd);
        (*going)->slow = (*going)->slow && intent == Intent::Append;
        return;
    }
    const qint64 now = steady();
    const bool copied = before.size == st.st_size && before.sec == st.st_mtim.tv_sec && before.nsec == st.st_mtim.tv_nsec;
    // Kept already (its copy may still wait for a change: the next one is this writer's)
    if (copied && before.kept) {
        l.unlock();
        return through();
    }
    // Copied a moment ago as it was then, whether the copy came out or not: it
    // changed since, so that one's kept. Big files once an hour, as ever. A copy
    // of this very state that was thrown away is made again at once (nothing
    // else has what's in it), but for logs only added to: what's added to is
    // still in the file itself.
    const bool append = intent == Intent::Append;
    const qint64 pause = st.st_size > kBig || append ? kHour : std::max(kPause, st.st_size / (1 << 20) * kPausePerMB);
    if ((append || !copied) && before.tried && now - before.tried < pause) {
        l.unlock();
        return through();
    }
    before.tried = now;
    auto job = std::make_shared<Job>();
    job->waiting.push_back(fd);
    job->key = key;
    job->st = st;
    job->until = now + kPatience;
    job->slow = intent == Intent::Append;
    job->before = true;
    m_copying.insert(key, job);
    m_jobs.push_front(job);   // before copies nobody waits for
    l.unlock();
    m_work.notify_one();
}

// The programs waiting for this copy go on (m_lock is held)
void Gate::release(Job &job)
{
    if (job.answered) return;
    job.answered = true;
    for (size_t i = 0; i < job.waiting.size(); ++i) {
        allow(job.waiting[i]);
        if (i > 0) ::close(job.waiting[i]);   // the first one is still read from
    }
}

// The same file, reached through this service's own view of the disk: the
// program's own paths may be those of its walls
int Gate::placeOf(int fd, const FileKey &key, bool *sameView)
{
    std::shared_ptr<const Mount> mount;   // (kept open while it's used: dropMount may let go of it meanwhile)
    {
        std::lock_guard l(m_lock);
        mount = m_mounts.value(key.dev);
    }
    if (!mount) return -1;
    if (sameView) {
        struct statx sx{};
        *sameView = mount->id && ::statx(fd, "", AT_EMPTY_PATH, STATX_MNT_ID, &sx) == 0 && (sx.stx_mask & STATX_MNT_ID) && sx.stx_mnt_id == mount->id;
    }
    const QByteArray handle = handleOf(fd);
    return handle.isEmpty() ? -1 : openHandle(mount->fd, handle);
}

void Gate::copyHeld(int held, const QByteArray &path, quint64 tag)
{
    auto job = std::make_shared<Job>();
    job->held = held;
    job->path = path;
    job->tag = tag;
    job->answered = true;
    {
        std::lock_guard l(m_lock);
        m_jobs.push_back(job);
    }
    m_work.notify_one();
}

void Gate::copyLoop()
{
    pthread_setname_np(pthread_self(), "versions-copy");
    for (size_t i = 1; i < m_own.size(); ++i) {
        int none = 0;
        if (m_own[i].compare_exchange_strong(none, int(gettid()))) break;
    }
    for (;;) {
        std::shared_ptr<Job> job;
        {
            std::unique_lock l(m_lock);
            m_work.wait(l, [this] { return m_stop || !m_jobs.empty(); });
            if (m_stop) return;
            job = m_jobs.front();
            m_jobs.pop_front();
        }
        copy(*job);
    }
}

void Gate::copy(Job &job)
{
    Copied out;
    out.tag = job.tag;
    out.before = job.before;
    out.path = job.path;
    out.held = job.held;
    int in = -1;
    if (job.before) {
        in = job.waiting.front();
        out.held = placeOf(in, job.key);
        if (out.held >= 0) out.path = pathOf(out.held);
        out.st = job.st;
    } else {
        // A held place, opened now (a question to ourselves, answered as any other)
        in = ::open(self(job.held).constData(), O_RDONLY | O_CLOEXEC | O_NOCTTY | O_NONBLOCK);
        if (in < 0 || ::fstat(in, &out.st) != 0 || !S_ISREG(out.st.st_mode)) {
            if (in >= 0) ::close(in);
            in = -1;
        }
    }
    out.key = keyOf(out.st);

    QString name;
    int to = -1;
    if (in >= 0) {
        quint64 n = 0;
        {
            std::lock_guard l(m_lock);
            n = ++m_number;
        }
        name = m_newFolder + u'/' + QString::number(n);
        to = ::open(QFile::encodeName(name).constData(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    }
    bool good = to >= 0 && copyBytes(in, to, out.st.st_size);
    {
        std::lock_guard l(m_lock);
        struct stat after{};
        // Changed while it was being copied (the programs weren't held up for ever): no state of the file at all
        if (good && (::fstat(in, &after) != 0 || !sameState(out.st, after))) good = false;
        if (job.before) {
            if (good) {
                Before &b = m_before[job.key];
                b.sec = job.st.st_mtim.tv_sec;
                b.nsec = job.st.st_mtim.tv_nsec;
                b.size = job.st.st_size;
                b.kept = true;
                if (!b.tried) b.tried = steady();   // (forgotten meanwhile)
            }
            release(job);
            if (const auto mine = m_copying.constFind(job.key); mine != m_copying.constEnd() && mine->get() == &job) m_copying.erase(mine);
            out.slow = job.slow;
        }
    }
    if (in >= 0) ::close(in);
    if (good) {
        // Nobody waits any more: on the disk for sure, and what it says, to know the same state again
        ::fdatasync(to);
        out.hash = hashOf(to, out.st.st_size);
        out.copy = name;
    } else if (to >= 0) {
        ::unlink(QFile::encodeName(name).constData());
    }
    if (to >= 0) ::close(to);
    m_calls.copied(out);
}

void Gate::setHeld(const FileKey &key, bool held)
{
    std::lock_guard l(m_lock);
    if (held) m_held.insert(key);
    else m_held.remove(key);
}

int Gate::closed(const FileKey &key)
{
    std::lock_guard l(m_lock);
    const auto it = m_writers.find(key);
    if (it == m_writers.end()) return 0;
    if (--*it > 0) return *it;
    m_writers.erase(it);
    return 0;
}

int Gate::writers(const FileKey &key)
{
    std::lock_guard l(m_lock);
    return m_writers.value(key);
}

int Gate::writers(const FileKey &key, quint64 *opened)
{
    std::lock_guard l(m_lock);
    *opened = m_before.value(key).opened;
    return m_writers.value(key);
}

void Gate::uncopied(const FileKey &key)
{
    std::lock_guard l(m_lock);
    if (const auto it = m_before.find(key); it != m_before.end()) it->kept = false;
}

void Gate::restate(const FileKey &key, const struct stat &st)
{
    std::lock_guard l(m_lock);
    if (const auto it = m_before.find(key); it != m_before.end() && it->kept) {
        it->sec = st.st_mtim.tv_sec;
        it->nsec = st.st_mtim.tv_nsec;
        it->size = st.st_size;
    }
}

void Gate::forgetCopies()
{
    std::lock_guard l(m_lock);
    for (Before &b : m_before) b.kept = false;
}
}
