// SPDX-License-Identifier: GPL-3.0-or-later
#include "copyfinder.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QMap>
#include <QSet>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef Q_OS_LINUX
#include <sys/syscall.h>
#endif

#ifndef O_NOATIME
#define O_NOATIME 0
#endif

namespace doctor::copies
{
namespace
{
bool halted(const std::atomic_bool *stop) { return stop && stop->load(std::memory_order_relaxed); }

// Opens for reading without changing the file's "last opened" time (only its owner may ask for that)
int openQuietly(const QString &path)
{
    const QByteArray p = QFile::encodeName(path);
    int fd = ::open(p.constData(), O_RDONLY | O_CLOEXEC | O_NOATIME);
    if (fd < 0 && errno == EPERM) fd = ::open(p.constData(), O_RDONLY | O_CLOEXEC);
#ifdef Q_OS_LINUX
    if (fd >= 0) posix_fadvise(fd, 0, 0, POSIX_FADV_SEQUENTIAL);
#endif
    return fd;
}

// Done with it: its pages needn't stay in memory and push out what the person uses
void letGo(int fd)
{
#ifdef Q_OS_LINUX
    posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
#endif
    ::close(fd);
}

qint64 readAt(int fd, char *buf, qint64 n, qint64 at)
{
    qint64 got = 0;
    while (got < n) {
        const ssize_t r = ::pread(fd, buf + got, size_t(n - got), off_t(at + got));
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        got += r;
    }
    return got;
}

struct Walk
{
    dev_t device = 0;
    QStringList skip;
    qint64 least = kLeast;
    const std::atomic_bool *stop = nullptr;
    const Progress *progress = nullptr;
    qint64 seen = 0;
    QList<File> out;
};

void walk(const QString &path, Walk &w, int depth)
{
    if (depth > 48 || halted(w.stop)) return;
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return;
    DIR *d = fdopendir(fd);
    if (!d) { ::close(fd); return; }
    QStringList dirs;
    while (dirent *e = readdir(d)) {
        if (halted(w.stop)) break;
        // Hidden ones are settings, caches and the Trash, not the person's files
        if (e->d_name[0] == '.') continue;
        struct stat sb;
        if (fstatat(dirfd(d), e->d_name, &sb, AT_SYMLINK_NOFOLLOW) != 0) continue;
        const QString child = path + u'/' + QString::fromUtf8(e->d_name);
        if (S_ISDIR(sb.st_mode)) {
            if (sb.st_dev == w.device && !w.skip.contains(child)) dirs << child;
        } else if (S_ISREG(sb.st_mode)) {
            if (++w.seen % 500 == 0 && w.progress && *w.progress) (*w.progress)(0, w.seen, 0);
            if (sb.st_size >= w.least && sb.st_dev == w.device)
                w.out << File{child, qint64(sb.st_size), qint64(sb.st_mtime), quint64(sb.st_dev), quint64(sb.st_ino)};
        }
    }
    closedir(d);
    for (const QString &sub : std::as_const(dirs)) walk(sub, w, depth + 1);
}

bool inside(const QString &path, const QString &folder) { return path.startsWith(folder + u'/'); }
}

Gentle::Gentle()
{
#ifdef Q_OS_LINUX
    // ioprio_set(IOPRIO_WHO_PROCESS, 0 = this thread, IOPRIO_CLASS_IDLE)
    m_ioprio = int(syscall(SYS_ioprio_get, 1, 0));
    syscall(SYS_ioprio_set, 1, 0, 3 << 13);
    const pid_t tid = pid_t(syscall(SYS_gettid));
    errno = 0;
    m_nice = getpriority(PRIO_PROCESS, id_t(tid));
    if (errno == 0) m_niced = setpriority(PRIO_PROCESS, id_t(tid), qMax(m_nice, 10)) == 0;
#else
    // Elsewhere (the tests on a Mac) nothing changes
    (void)m_ioprio;
    (void)m_nice;
    (void)m_niced;
#endif
}

Gentle::~Gentle()
{
#ifdef Q_OS_LINUX
    // The thread goes back to its pool: as it was (a nicer value can't always be undone; the pool's threads only do such work)
    if (m_ioprio >= 0) syscall(SYS_ioprio_set, 1, 0, m_ioprio);
    if (m_niced) setpriority(PRIO_PROCESS, id_t(pid_t(syscall(SYS_gettid))), m_nice);
#endif
}

QList<File> candidates(const QString &home, const QStringList &skip, qint64 least, const Progress &progress, const std::atomic_bool *stop)
{
    Walk w;
    struct stat sb;
    if (::stat(QFile::encodeName(home).constData(), &sb) != 0) return {};
    w.device = sb.st_dev;
    for (const QString &s : skip) w.skip << QDir::cleanPath(s);
    w.least = least;
    w.stop = stop;
    w.progress = &progress;
    walk(QDir::cleanPath(home), w, 0);
    if (progress) progress(0, w.seen, 0);
    return w.out;
}

QByteArray edgesHash(const QString &path, qint64 size)
{
    const int fd = openQuietly(path);
    if (fd < 0) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    h.addData(QByteArray::number(size));
    QByteArray buf(int(kEdge), Qt::Uninitialized);
    qint64 got = readAt(fd, buf.data(), qMin(kEdge, size), 0);
    h.addData(QByteArrayView(buf.constData(), got));
    if (size > kEdge) {
        const qint64 at = qMax(kEdge, size - kEdge);
        got = readAt(fd, buf.data(), size - at, at);
        h.addData(QByteArrayView(buf.constData(), got));
    }
    letGo(fd);
    return h.result();
}

QByteArray fullHash(const QString &path, const std::atomic_bool *stop)
{
    const int fd = openQuietly(path);
    if (fd < 0) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    QByteArray buf(1 << 20, Qt::Uninitialized);
    qint64 at = 0;
    for (;;) {
        if (halted(stop)) { letGo(fd); return {}; }
        const qint64 got = readAt(fd, buf.data(), buf.size(), at);
        if (got <= 0) break;
        h.addData(QByteArrayView(buf.constData(), got));
        at += got;
    }
    letGo(fd);
    return h.result();
}

bool sameBytes(const QString &a, const QString &b, const std::atomic_bool *stop)
{
    const int fa = openQuietly(a);
    if (fa < 0) return false;
    const int fb = openQuietly(b);
    if (fb < 0) { letGo(fa); return false; }
    QByteArray x(1 << 20, Qt::Uninitialized), y(1 << 20, Qt::Uninitialized);
    bool same = true;
    for (qint64 at = 0;;) {
        if (halted(stop)) { same = false; break; }
        const qint64 nx = readAt(fa, x.data(), x.size(), at), ny = readAt(fb, y.data(), y.size(), at);
        if (nx != ny || std::memcmp(x.constData(), y.constData(), size_t(nx)) != 0) { same = false; break; }
        if (nx <= 0) break;
        at += nx;
    }
    letGo(fa);
    letGo(fb);
    return same;
}

int keepOf(const Group &g, const QString &home)
{
    const QString pictures = home + QStringLiteral("/Pictures");
    const QString downloads = home + QStringLiteral("/Downloads"), desktop = home + QStringLiteral("/Desktop");
    auto rank = [&](const File &f) {
        const int where = inside(f.path, pictures) ? 0 : (inside(f.path, downloads) || inside(f.path, desktop)) ? 2 : 1;
        return std::make_tuple(where, f.mtime, f.path.size(), f.path);
    };
    int best = 0;
    for (int i = 1; i < g.files.size(); ++i)
        if (rank(g.files.at(i)) < rank(g.files.at(best))) best = i;
    return best;
}

QList<Group> findCopies(const QList<File> &files, const QString &home, const Progress &progress, const std::atomic_bool *stop, Counts *counts)
{
    Counts c;
    c.looked = files.size();
    // 1. the same size; hard links (one file, two names) count once
    QMap<qint64, QList<File>> bySize;
    {
        QSet<QPair<quint64, quint64>> inodes;
        for (const File &f : files) {
            const auto id = qMakePair(f.dev, f.ino);
            if (inodes.contains(id)) continue;
            inodes.insert(id);
            bySize[f.size] << f;
        }
    }
    qint64 total = 0;
    for (auto it = bySize.cbegin(); it != bySize.cend(); ++it)
        if (it.value().size() > 1) total += it.value().size();
    c.sameSize = total;
    qint64 done = 0;
    auto tick = [&] {
        ++done;
        if (progress) progress(1, done, total);
    };

    QList<Group> out;
    for (auto it = bySize.cbegin(); it != bySize.cend(); ++it) {
        if (it.value().size() < 2) continue;
        if (halted(stop)) break;
        // 2. the same first and last 64 KB
        QHash<QByteArray, QList<File>> byEdges;
        for (const File &f : it.value()) {
            if (halted(stop)) break;
            const QByteArray e = edgesHash(f.path, f.size);
            if (!e.isEmpty()) byEdges[e] << f;
        }
        for (const QList<File> &same : std::as_const(byEdges)) {
            if (same.size() < 2) { tick(); continue; }
            c.sameEdges += same.size();
            // 3. the same SHA-256 of the whole
            QHash<QByteArray, QList<File>> byHash;
            for (const File &f : same) {
                if (halted(stop)) break;
                const QByteArray h = fullHash(f.path, stop);
                if (!h.isEmpty()) byHash[h] << f;
                tick();
            }
            for (const QList<File> &likely : std::as_const(byHash)) {
                if (likely.size() < 2) continue;
                c.sameHash += likely.size();
                // 4. every byte, against the first: only then a copy
                Group g;
                g.size = it.key();
                g.files << likely.first();
                for (qsizetype i = 1; i < likely.size(); ++i)
                    if (sameBytes(likely.first().path, likely.at(i).path, stop)) g.files << likely.at(i);
                if (g.files.size() < 2) continue;
                std::sort(g.files.begin(), g.files.end(), [](const File &a, const File &b) { return a.path < b.path; });
                g.keep = keepOf(g, home);
                c.exact += g.files.size();
                out << g;
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const Group &a, const Group &b) {
        return a.spare() != b.spare() ? a.spare() > b.spare() : a.files.first().path < b.files.first().path;
    });
    if (counts) *counts = c;
    return out;
}
}
