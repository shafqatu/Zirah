// SPDX-License-Identifier: GPL-3.0-or-later
#include "files.h"

#include <QCryptographicHash>

#include <algorithm>
#include <memory>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace travel
{
namespace
{
qint64 nanos(const struct timespec &t) { return qint64(t.tv_sec) * 1000000000LL + t.tv_nsec; }
struct Fd
{
    int fd = -1;
    explicit Fd(int f = -1) : fd(f) {}
    ~Fd() { if (fd >= 0) ::close(fd); }
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    operator int() const { return fd; }
};
}

void Manifest::add(Entry e)
{
    m_at.insert(e.path, int(entries.size()));
    entries.push_back(std::move(e));
}

void Manifest::index()
{
    m_at.clear();
    m_at.reserve(qsizetype(entries.size()));
    for (size_t i = 0; i < entries.size(); ++i) m_at.insert(entries[i].path, int(i));
}

qint64 Manifest::bytes() const
{
    qint64 n = 0;
    for (const Entry &e : entries)
        if (e.type == 'f') n += e.size;
    return n;
}

qint64 Manifest::files() const
{
    return std::count_if(entries.begin(), entries.end(), [](const Entry &e) { return e.type == 'f'; });
}

QByteArray percent(const QByteArray &name) { return name.toPercentEncoding("/", " \t\n"); }
QByteArray unpercent(const QByteArray &text) { return QByteArray::fromPercentEncoding(text); }

QByteArray Manifest::toText() const
{
    QByteArray out = "zirah-travel-manifest 1\n";
    for (const Entry &e : entries) {
        QByteArray x;
        for (auto it = e.xattrs.cbegin(); it != e.xattrs.cend(); ++it) x += (x.isEmpty() ? "" : ",") + percent(it.key()) + "=" + it.value().toHex();
        out += e.type;
        for (const qint64 n : {e.size, e.mtime, e.ctime, qint64(e.ino), qint64(e.mode), qint64(e.nlink)}) out += ' ' + QByteArray::number(n);
        out += ' ' + (e.hash.isEmpty() ? QByteArray("-") : e.hash) + ' ' + (x.isEmpty() ? QByteArray("-") : x) + ' ' + percent(e.path) + '\n';
    }
    out += "end " + QByteArray::number(qint64(entries.size())) + '\n';
    return out;
}

bool Manifest::fromText(const QByteArray &text, Manifest *out)
{
    *out = {};
    const QList<QByteArray> lines = text.split('\n');
    if (lines.size() < 2 || lines.first() != "zirah-travel-manifest 1") return false;
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QList<QByteArray> f = lines.at(i).split(' ');
        if (f.first() == "end") return f.value(1).toLongLong() == qint64(out->entries.size());
        if (f.size() != 10 || f.at(0).size() != 1) return false;
        Entry e;
        e.type = f.at(0).at(0);
        e.size = f.at(1).toLongLong();
        e.mtime = f.at(2).toLongLong();
        e.ctime = f.at(3).toLongLong();
        e.ino = f.at(4).toULongLong();
        e.mode = f.at(5).toUInt();
        e.nlink = f.at(6).toUInt();
        if (f.at(7) != "-") e.hash = f.at(7);
        if (f.at(8) != "-") {
            for (const QByteArray &x : f.at(8).split(',')) {
                const qsizetype eq = x.indexOf('=');
                e.xattrs.insert(unpercent(x.left(eq)), QByteArray::fromHex(x.mid(eq + 1)));
            }
        }
        e.path = unpercent(f.at(9));
        // Nothing outside the home folder, whatever the file says
        if (e.path.isEmpty() || e.path.startsWith('/') || ("/" + e.path + "/").contains("/../") || ("/" + e.path + "/").contains("/./") || e.path.contains("//"))
            return false;
        out->add(std::move(e));
    }
    return false;                                         // cut short
}

Entry entryOf(const struct stat &st)
{
    Entry e;
    e.type = S_ISREG(st.st_mode) ? 'f' : S_ISDIR(st.st_mode) ? 'd' : S_ISLNK(st.st_mode) ? 'l' : 'o';
    e.size = e.type == 'f' ? qint64(st.st_size) : 0;
    e.mtime = nanos(st.st_mtim);
    e.ctime = nanos(st.st_ctim);
    e.ino = st.st_ino;
    e.mode = st.st_mode & 07777;
    e.nlink = quint32(st.st_nlink);
    return e;
}

bool unchanged(const Entry &e, const struct stat &st)
{
    const Entry now = entryOf(st);
    return now.type == e.type && now.size == e.size && now.mtime == e.mtime && now.ctime == e.ctime && now.ino == e.ino;
}

QMap<QByteArray, QByteArray> userXattrs(int fd)
{
    QMap<QByteArray, QByteArray> out;
    char names[8192];
    const ssize_t n = ::flistxattr(fd, names, sizeof names);
    for (ssize_t i = 0; i < n;) {
        const QByteArray name(names + i);
        i += name.size() + 1;
        if (!name.startsWith("user.")) continue;
        QByteArray value(65536, Qt::Uninitialized);
        const ssize_t got = ::fgetxattr(fd, name.constData(), value.data(), size_t(value.size()));
        if (got >= 0) out.insert(name, value.left(got));
    }
    return out;
}

namespace
{
void walkIn(int parent, const QByteArray &path, dev_t dev, Manifest *out, QList<WalkProblem> *problems, const std::function<bool()> &stop)
{
    if (stop && stop()) return;
    const QByteArray name = nameOf(path);
    struct stat st;
    if (::fstatat(parent, name.constData(), &st, AT_SYMLINK_NOFOLLOW) != 0) {
        if (errno != ENOENT) problems->append({path, errno});
        return;
    }
    if (st.st_dev != dev) { problems->append({path, EXDEV}); return; }
    Entry e = entryOf(st);
    e.path = path;
    if (e.type == 'l') {
        QByteArray target(4096, Qt::Uninitialized);
        const ssize_t n = ::readlinkat(parent, name.constData(), target.data(), size_t(target.size()));
        if (n < 0) { problems->append({path, errno}); return; }
        e.hash = percent(target.left(n));
        if (e.hash.isEmpty()) e.hash = "%00";
        out->add(std::move(e));
        return;
    }
    if (e.type == 'f') {
        const Fd fd(::openat(parent, name.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK | O_NOCTTY));
        if (fd < 0) { problems->append({path, errno}); return; }
        e.xattrs = userXattrs(fd);
        out->add(std::move(e));
        return;
    }
    if (e.type != 'd') { out->add(std::move(e)); return; }
    const int dirFd = ::openat(parent, name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dirFd < 0) { problems->append({path, errno}); return; }
    e.xattrs = userXattrs(dirFd);
    // What's in it can't be taken out of a folder nobody may write to
    if (::faccessat(dirFd, ".", W_OK | X_OK, 0) != 0 && st.st_uid != ::geteuid()) problems->append({path, EACCES});
    out->add(std::move(e));
    DIR *d = ::fdopendir(dirFd);
    if (!d) { problems->append({path, errno}); ::close(dirFd); return; }
    QList<QByteArray> names;
    errno = 0;
    while (const dirent *de = ::readdir(d)) {
        if (::strcmp(de->d_name, ".") && ::strcmp(de->d_name, "..")) names << QByteArray(de->d_name);
        errno = 0;
    }
    if (errno) problems->append({path, errno});
    std::sort(names.begin(), names.end());
    for (const QByteArray &n : std::as_const(names)) walkIn(::dirfd(d), path + '/' + n, dev, out, problems, stop);
    ::closedir(d);
}
}

void walk(const QByteArray &home, const QByteArray &rel, Manifest *out, QList<WalkProblem> *problems, const std::function<bool()> &stop)
{
    struct stat st;
    if (::stat(home.constData(), &st) != 0) { problems->append({rel, errno}); return; }
    const QByteArray up = folderOf(rel);
    const Fd parent(::open((home + (up.isEmpty() ? QByteArray() : '/' + up)).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (parent < 0) { problems->append({rel, errno}); return; }
    walkIn(parent, rel, st.st_dev, out, problems, stop);
}

QByteArray folderOf(const QByteArray &path)
{
    const qsizetype i = path.lastIndexOf('/');
    return i < 0 ? QByteArray() : i == 0 ? QByteArray("/") : path.left(i);
}

QByteArray nameOf(const QByteArray &path) { return path.mid(path.lastIndexOf('/') + 1); }
QString errorText(int error) { return QString::fromLocal8Bit(::strerror(error)); }

QByteArray readFile(const QByteArray &path, bool *ok, qint64 most)
{
    if (ok) *ok = false;
    const Fd fd(::open(path.constData(), O_RDONLY | O_CLOEXEC | O_NOCTTY));
    if (fd < 0) return {};
    QByteArray out;
    char buffer[65536];
    for (;;) {
        const ssize_t n = ::read(fd, buffer, sizeof buffer);
        if (n < 0) { if (errno == EINTR) continue; return {}; }
        if (n == 0) break;
        out.append(buffer, n);
        if (out.size() > most) return {};
    }
    if (ok) *ok = true;
    return out;
}

bool syncFolder(const QByteArray &path)
{
    const Fd fd(::open(path.isEmpty() ? "." : path.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    return fd >= 0 && ::fsync(fd) == 0;
}

bool syncFile(const QByteArray &path)
{
    const Fd fd(::open(path.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NOCTTY | O_NONBLOCK));
    return fd >= 0 && ::fsync(fd) == 0;
}

Disk::Disk(const QByteArray &folder) : m_fd(::open(folder.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)), m_error(m_fd < 0 ? errno : 0) {}
Disk::~Disk() { if (m_fd >= 0) ::close(m_fd); }

int Disk::flush()
{
#ifdef ZIRAH_TRAVEL_TESTHOOKS
    static int n = 0;
    if (++n == qEnvironmentVariableIntValue("ZIRAH_TRAVEL_DISK_FAILS")) return EIO;
#endif
    return m_fd < 0 ? m_error : ::syncfs(m_fd) == 0 ? 0 : errno;
}

bool writeFile(const QByteArray &path, const QByteArray &data, mode_t mode, QString *why)
{
    const QByteArray temp = path + ".new";
    ::unlink(temp.constData());
    int error = 0;
    {
        const Fd fd(::open(temp.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode));
        if (fd < 0) { error = errno; }
        else {
            qint64 at = 0;
            while (at < data.size()) {
                const ssize_t n = ::write(fd, data.constData() + at, size_t(data.size() - at));
                if (n < 0) { if (errno == EINTR) continue; error = errno; break; }
                at += n;
            }
            if (!error && ::fsync(fd) != 0) error = errno;
        }
    }
    if (!error && ::rename(temp.constData(), path.constData()) != 0) error = errno;
    if (!error && !syncFolder(folderOf(path))) error = errno;
    if (!error) return true;
    ::unlink(temp.constData());
    if (why) *why = errorText(error);
    return false;
}

bool makeFolders(const QByteArray &path, mode_t mode)
{
    struct stat st;
    if (::stat(path.constData(), &st) == 0) return S_ISDIR(st.st_mode);
    const QByteArray up = folderOf(path);
    if (!up.isEmpty() && up != path && !makeFolders(up, mode)) return false;
    return ::mkdir(path.constData(), mode) == 0 || errno == EEXIST;
}

QByteArray hashFile(const QByteArray &path, qint64 *size, const std::function<bool()> &stop)
{
    const Fd fd(::open(path.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NOCTTY | O_NONBLOCK));
    if (fd < 0) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const std::unique_ptr<char[]> buffer(new char[1 << 20]);
    qint64 total = 0;
    for (;;) {
        if (stop && stop()) return {};
        const ssize_t n = ::read(fd, buffer.get(), 1 << 20);
        if (n < 0) { if (errno == EINTR) continue; return {}; }
        if (n == 0) break;
        hash.addData(QByteArrayView(buffer.get(), n));
        total += n;
    }
    if (size) *size = total;
    return hash.result().toHex();
}

bool sameContent(const QByteArray &a, const QByteArray &b)
{
    const Fd fa(::open(a.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK)), fb(::open(b.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
    struct stat sa, sb;
    if (fa < 0 || fb < 0 || ::fstat(fa, &sa) != 0 || ::fstat(fb, &sb) != 0 || !S_ISREG(sa.st_mode) || !S_ISREG(sb.st_mode) || sa.st_size != sb.st_size) return false;
    const std::unique_ptr<char[]> x(new char[1 << 18]), y(new char[1 << 18]);
    for (off_t at = 0;;) {
        const ssize_t n = ::pread(fa, x.get(), 1 << 18, at);
        if (n < 0) return false;
        if (n == 0) return ::pread(fb, y.get(), 1, at) == 0;
        for (ssize_t got = 0; got < n;) {
            const ssize_t m = ::pread(fb, y.get() + got, size_t(n - got), at + got);
            if (m <= 0) return false;
            got += m;
        }
        if (::memcmp(x.get(), y.get(), size_t(n)) != 0) return false;
        at += n;
    }
}
}
