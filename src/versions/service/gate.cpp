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
constexpr int kCopiers = 3;
constexpr int kRemembered = 20000;   // files whose last copy is remembered

qint64 steady()
{
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return qint64(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
}

QByteArray self(int fd) { return "/proc/self/fd/" + QByteArray::number(fd); }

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
    for (int fd : std::as_const(m_mounts)) ::close(fd);
}

bool Gate::start(QString *why)
{
    m_fd = fanotify_init(FAN_CLASS_CONTENT | FAN_CLOEXEC | FAN_NONBLOCK | FAN_REPORT_TID | FAN_UNLIMITED_QUEUE | FAN_UNLIMITED_MARKS, O_RDONLY | O_LARGEFILE | O_CLOEXEC);
    m_wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (m_fd < 0 || m_wake < 0) {
        if (why) *why = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    m_answers = std::thread([this] { answerLoop(); });
    for (int i = 0; i < kCopiers; ++i) m_copiers.emplace_back([this] { copyLoop(); });
    return true;
}

bool Gate::mark(const QByteArray &folder) { return fanotify_mark(m_fd, FAN_MARK_ADD | FAN_MARK_ONLYDIR | FAN_MARK_DONT_FOLLOW, kMask, AT_FDCWD, folder.constData()) == 0; }
void Gate::unmark(const QByteArray &folder) { fanotify_mark(m_fd, FAN_MARK_REMOVE | FAN_MARK_DONT_FOLLOW, kMask, AT_FDCWD, folder.constData()); }
void Gate::unmarkAll() { fanotify_mark(m_fd, FAN_MARK_FLUSH, 0, AT_FDCWD, nullptr); }

void Gate::addMount(quint64 dev, int fd)
{
    std::lock_guard l(m_lock);
    if (m_mounts.contains(dev)) ::close(fd);
    else m_mounts.insert(dev, fd);
}

void Gate::dropMount(quint64 dev)
{
    std::lock_guard l(m_lock);
    const auto it = m_mounts.find(dev);
    if (it == m_mounts.end()) return;
    ::close(it.value());
    m_mounts.erase(it);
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

// One question. Either answered here, or handed to a copier, who answers it.
void Gate::decide(int fd, int thread)
{
    const auto through = [&] {
        allow(fd);
        ::close(fd);
    };
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size == 0 || st.st_size > m_biggest || st.st_uid < 1000 || st.st_uid >= 60000) return through();
    const QByteArray path = pathOf(fd);   // as the program's walls show it: only its last part counts here
    if (!fileKept(path.mid(path.lastIndexOf('/') + 1))) return through();

    const FileKey key = keyOf(st);
    const Intent intent = intentOf(thread);
    if (intent == Intent::Read) {
        {
            std::lock_guard l(m_lock);
            if (m_held.contains(key)) return through();
        }
        const int held = placeOf(fd, key);
        if (held >= 0) {
            setHeld(key, true);
            m_calls.opened(held, key);
        }
        return through();
    }

    std::unique_lock l(m_lock);
    if (m_writers.size() > kRemembered) m_writers.clear();   // (closings missed: a folder no longer watched)
    ++m_writers[key];   // (a reader taken for a writer is never counted off: its copy goes after a day)
    // A copy of it is being made right now: this one waits for the same copy
    if (const auto going = m_copying.constFind(key); going != m_copying.constEnd() && !(*going)->answered) {
        (*going)->waiting.push_back(fd);
        (*going)->slow = (*going)->slow && intent == Intent::Append;
        return;
    }
    const auto before = m_before.constFind(key);
    const qint64 now = steady();
    if (before != m_before.constEnd()
        && ((before->sec == st.st_mtim.tv_sec && before->nsec == st.st_mtim.tv_nsec && before->size == st.st_size)   // kept already
            || (st.st_size > kBig && now - before->at < kHour))) {   // a big file: once an hour
        l.unlock();
        return through();
    }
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
int Gate::placeOf(int fd, const FileKey &key)
{
    int mount = -1;
    {
        // (a copy of its own: dropMount may close the kept one meanwhile)
        std::lock_guard l(m_lock);
        const int kept = m_mounts.value(key.dev, -1);
        if (kept >= 0) mount = ::fcntl(kept, F_DUPFD_CLOEXEC, 3);
    }
    if (mount < 0) return -1;
    const QByteArray handle = handleOf(fd);
    const int place = handle.isEmpty() ? -1 : openHandle(mount, handle);
    ::close(mount);
    return place;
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
                if (m_before.size() > kRemembered) m_before.clear();
                m_before.insert(job.key, {job.st.st_mtim.tv_sec, job.st.st_mtim.tv_nsec, job.st.st_size, steady()});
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

void Gate::uncopied(const FileKey &key)
{
    std::lock_guard l(m_lock);
    m_before.remove(key);
}
}
