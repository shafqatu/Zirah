#include "opens.h"

#include <QFile>
#include <QLoggingCategory>
#include <QSet>

#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <limits.h>
#include <sys/fanotify.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <unistd.h>

Q_LOGGING_CATEGORY(lcDiary, "zirah.diary", QtInfoMsg)

namespace diary
{
namespace
{
constexpr quint64 kMask = FAN_OPEN | FAN_CLOSE_WRITE | FAN_MOVED_TO;
constexpr int kEvery = 120;       // ms: many openings at once are looked at together

qint64 steady()
{
    timespec t{};
    ::clock_gettime(CLOCK_MONOTONIC, &t);
    return qint64(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
}
}

Opens::Opens(WhoIs *who, QObject *parent) : QObject(parent), m_who(who)
{
    m_again.setSingleShot(true);
    m_again.setInterval(kEvery);
    connect(&m_again, &QTimer::timeout, this, &Opens::read);
}

Opens::~Opens()
{
    for (const Disk &d : std::as_const(m_disks)) ::close(d.mount);
    if (m_fd >= 0) ::close(m_fd);
}

bool Opens::start(QString *why)
{
    // (no unlimited queue: 16384 waiting at most, the kernel's own number)
    m_fd = fanotify_init(FAN_CLASS_NOTIF | FAN_CLOEXEC | FAN_NONBLOCK | FAN_REPORT_DFID_NAME, O_RDONLY | O_CLOEXEC | O_LARGEFILE);
    if (m_fd < 0) {
        if (why) *why = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &Opens::read);
    return true;
}

void Opens::watchPerson(uint uid, const QString &home)
{
    if (m_people.contains(uid) || m_fd < 0) return;
    const int fd = ::open(QFile::encodeName(home).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st{};
    struct statfs fs{};
    if (fd < 0 || ::fstat(fd, &st) != 0 || st.st_uid != uid || ::fstatfs(fd, &fs) != 0) {
        if (fd >= 0) ::close(fd);
        return;
    }
    const QByteArray id(reinterpret_cast<const char *>(&fs.f_fsid), sizeof fs.f_fsid);
    Disk &d = m_disks[id];
    if (d.mount < 0) {
        // The whole file system, once: not a mark for each folder
        if (fanotify_mark(m_fd, FAN_MARK_ADD | FAN_MARK_FILESYSTEM, kMask, fd, nullptr) != 0) {
            qCWarning(lcDiary, "can't watch the disk of %u's home: %s", uid, std::strerror(errno));
            m_disks.remove(id);
            ::close(fd);
            return;
        }
        d.mount = fd;
        d.dev = quint64(st.st_dev);
        d.id = id;
    } else {
        ::close(fd);
    }
    ++d.people;
    m_people.insert(uid, {home, id});
}

void Opens::leavePerson(uint uid)
{
    const auto it = m_people.constFind(uid);
    if (it == m_people.constEnd()) return;
    const QByteArray id = it->second;
    m_people.erase(it);
    const auto d = m_disks.find(id);
    if (d == m_disks.end() || --d->people > 0) return;
    fanotify_mark(m_fd, FAN_MARK_REMOVE | FAN_MARK_FILESYSTEM, kMask, d->mount, nullptr);
    ::close(d->mount);
    m_disks.erase(d);
}

bool Opens::counts(const QString &path, const QString &home)
{
    if (home.size() < 2 || !path.startsWith(home + u'/')) return false;
    const QString rest = path.mid(home.size());
    if (rest.contains(QLatin1String("/."))) return false;
    return fileCounts(path.mid(path.lastIndexOf(u'/') + 1));
}

bool Opens::fileCounts(QStringView name)
{
    if (name.isEmpty() || name.startsWith(u'.') || name.endsWith(u'~') || name.startsWith(QLatin1String("~$")) || (name.startsWith(u'#') && name.endsWith(u'#'))) return false;
    // half of a download, or a program's working copy
    static const QSet<QString> working{QStringLiteral("part"), QStringLiteral("partial"), QStringLiteral("crdownload"), QStringLiteral("download"), QStringLiteral("aria2"),
                                       QStringLiteral("tmp"), QStringLiteral("temp"), QStringLiteral("swp"), QStringLiteral("swo"), QStringLiteral("lock"), QStringLiteral("lck")};
    const qsizetype dot = name.lastIndexOf(u'.');
    return dot < 0 || !working.contains(name.mid(dot + 1).toString().toLower());
}

// Where a folder is now, through this service's own view of the disk
QString Opens::folderOf(const QByteArray &fsid, const QByteArray &handle)
{
    const qint64 now = steady();
    const QByteArray key = fsid + handle;
    if (const auto it = m_folders.constFind(key); it != m_folders.constEnd() && it->first > now) return it->second;
    const auto disk = m_disks.constFind(fsid);
    const int bytes = int(handle.size()) - int(sizeof(int));
    if (disk == m_disks.constEnd() || bytes <= 0 || bytes > MAX_HANDLE_SZ) return {};
    alignas(file_handle) char buf[sizeof(file_handle) + MAX_HANDLE_SZ];
    auto *fh = reinterpret_cast<file_handle *>(buf);
    fh->handle_bytes = uint(bytes);
    std::memcpy(&fh->handle_type, handle.constData(), sizeof(int));
    std::memcpy(fh->f_handle, handle.constData() + sizeof(int), size_t(bytes));
    const int fd = ::open_by_handle_at(disk->mount, fh, O_PATH | O_CLOEXEC);
    if (fd < 0) return {};
    char path[PATH_MAX + 16];
    const ssize_t n = ::readlink(("/proc/self/fd/" + QByteArray::number(fd)).constData(), path, sizeof path);
    ::close(fd);
    if (n <= 0) return {};
    const QString p = QFile::decodeName(QByteArray(path, n));
    if (m_folders.size() > 500) m_folders.clear();
    m_folders.insert(key, {now + 3000, p});
    return p;
}

void Opens::read()
{
    m_notifier->setEnabled(false);
    m_again.start();   // and then again, until there's nothing
    alignas(fanotify_event_metadata) char buf[65536];
    const QDateTime when = QDateTime::currentDateTime();
    for (int rounds = 0; rounds < 64; ++rounds) {
        ssize_t len = ::read(m_fd, buf, sizeof buf);
        if (len <= 0) {
            if (rounds == 0) {
                m_again.stop();
                m_notifier->setEnabled(true);
            }
            return;
        }
        for (auto *m = reinterpret_cast<fanotify_event_metadata *>(buf); FAN_EVENT_OK(m, len); m = FAN_EVENT_NEXT(m, len)) {
            if (m->vers != FANOTIFY_METADATA_VERSION) continue;
            if (m->fd >= 0) ::close(m->fd);
            if (m->mask & FAN_Q_OVERFLOW) {
                if (++m_missed == 1 || m_missed % 100 == 0) qCInfo(lcDiary, "too many files opened at once: some aren't written down (%d times)", m_missed);
                continue;
            }
            ++m_heard;
            const Who who = m_who->of(m->pid);
            if (!who.here() && !who.portal) continue;
            const auto person = m_people.constFind(who.uid);
            if (person == m_people.constEnd()) continue;
            for (auto *at = reinterpret_cast<const char *>(m) + m->metadata_len, *end = reinterpret_cast<const char *>(m) + m->event_len; at + sizeof(fanotify_event_info_header) <= end;) {
                const auto *info = reinterpret_cast<const fanotify_event_info_header *>(at);
                if (info->len < sizeof *info || at + info->len > end) break;
                if (info->info_type == FAN_EVENT_INFO_TYPE_DFID_NAME) {
                    const auto *fid = reinterpret_cast<const fanotify_event_info_fid *>(at);
                    const auto *fh = reinterpret_cast<const file_handle *>(fid->handle);
                    const char *name = reinterpret_cast<const char *>(fh->f_handle) + fh->handle_bytes;
                    const QByteArray fsid(reinterpret_cast<const char *>(&fid->fsid), sizeof fid->fsid);
                    QByteArray handle(reinterpret_cast<const char *>(&fh->handle_type), sizeof fh->handle_type);
                    handle.append(reinterpret_cast<const char *>(fh->f_handle), qsizetype(fh->handle_bytes));
                    const QString file = QFile::decodeName(QByteArray(name, qsizetype(::strnlen(name, size_t(end - name)))));
                    if (fileCounts(file)) {
                        const QString path = folderOf(fsid, handle) + u'/' + file;
                        if (counts(path, person->first)) emit opened(who, path, (m->mask & (FAN_CLOSE_WRITE | FAN_MOVED_TO)) != 0, when);
                    }
                    break;
                }
                at += info->len;
            }
        }
    }
}
}
