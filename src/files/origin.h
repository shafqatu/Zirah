#pragma once
// Where files came from, as Files shows it and carries it along. The marks
// are extended attributes (src/once/CONTRACT.md); src/common/once.h has the
// ones every program agrees on, and here are the few older ones beside them
// that Downloads, Nearby Share and the phone link write. Header only: the
// file picker portal builds Files' models too.
#include "once.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QPair>

#include <cerrno>
#include <iterator>
#include <sys/stat.h>
#include <sys/xattr.h>

namespace origin
{
// Any of these and it came from the internet: it gets the globe
inline constexpr const char *kCameFrom[] = {zirah::once::kMarkUrl, zirah::once::kMarkPage, zirah::once::kMarkSavedBy, zirah::once::kMarkMailFrom};
// What goes along with a copy of a file, and with what's unpacked from it
inline constexpr const char *kCarried[] = {zirah::once::kMarkUrl, zirah::once::kMarkPage, zirah::once::kMarkSavedBy,
                                           zirah::once::kMarkMailFrom, zirah::once::kMarkNewSender, zirah::once::kMarkWhen,
                                           "user.zirah.via", "user.zirah.from", "user.zirah.key"};
// Says something about the very bytes: a copy keeps it, an unpacked file doesn't
inline constexpr const char *kChecksum = "user.zirah.checksum";

/** What a file's attributes are called, all in one question to the disk (it
    costs as much as reading one, so a folder isn't slower to show for it). */
inline QList<QByteArray> names(const QByteArray &file)
{
    QByteArray buf(1024, Qt::Uninitialized);
    ssize_t n = ::listxattr(file.constData(), buf.data(), size_t(buf.size()));
    if (n < 0 && errno == ERANGE) {
        buf.resize(65536);   // (the kernel's limit)
        n = ::listxattr(file.constData(), buf.data(), size_t(buf.size()));
    }
    if (n <= 0) return {};
    buf.truncate(n);
    QList<QByteArray> out = buf.split('\0');
    out.removeAll(QByteArray());
    return out;
}

/** Came from the internet, by its attributes' names? */
inline bool fromInternet(const QList<QByteArray> &names)
{
    for (const char *m : kCameFrom)
        if (names.contains(m)) return true;
    return false;
}

/** Runs @change on a file that may be read-only: its owner may change the
    marks all the same, so it's made writable for that moment. */
template <typename F>
inline bool onFile(const QByteArray &file, F change)
{
    if (change()) return true;
    if (errno != EACCES && errno != EPERM) return false;
    struct stat st{};
    if (::lstat(file.constData(), &st) != 0 || !S_ISREG(st.st_mode) || (st.st_mode & S_IWUSR)) return false;
    if (::chmod(file.constData(), (st.st_mode & 07777) | S_IWUSR) != 0) return false;
    const bool ok = change();
    ::chmod(file.constData(), st.st_mode & 07777);
    return ok;
}

/** A file's marks, read once and put on others. */
struct Marks
{
    QList<QPair<QByteArray, QByteArray>> list;
    bool isEmpty() const { return list.isEmpty(); }

    /** @sameBytes: for a whole copy (the checksum holds for it too) */
    static Marks of(const QString &path, bool sameBytes)
    {
        Marks m;
        const QByteArray file = QFile::encodeName(path);
        const QList<QByteArray> have = names(file);
        const auto take = [&](const char *name) {
            if (!have.contains(name)) return;
            QByteArray value(16384, Qt::Uninitialized);
            const ssize_t n = ::getxattr(file.constData(), name, value.data(), size_t(value.size()));
            if (n > 0) m.list << qMakePair(QByteArray(name), value.left(n));
        };
        for (const char *name : kCarried) take(name);
        if (sameBytes) take(kChecksum);
        return m;
    }

    /** False when this disk keeps no marks at all (a FAT stick): nothing to say about it, the file is there. */
    bool put(const QString &path) const
    {
        const QByteArray file = QFile::encodeName(path);
        for (const QPair<QByteArray, QByteArray> &m : list)
            if (!onFile(file, [&] { return ::setxattr(file.constData(), m.first.constData(), m.second.constData(), size_t(m.second.size()), 0) == 0; }) && errno == EOPNOTSUPP) return false;
        return true;
    }
};

/** QFile::rename, which copies a file to another disk by itself: its marks go too. */
inline bool move(const QString &from, const QString &to)
{
    struct stat a{}, b{};
    const QByteArray source = QFile::encodeName(from), dir = QFile::encodeName(QFileInfo(to).path());
    const bool copies = ::lstat(source.constData(), &a) == 0 && S_ISREG(a.st_mode) && ::stat(dir.constData(), &b) == 0 && a.st_dev != b.st_dev;
    const Marks marks = copies ? Marks::of(from, true) : Marks();
    if (!QFile::rename(from, to)) return false;
    marks.put(to);
    return true;
}

/** Takes off everything that says where a file came from. False when the disk didn't let it. */
inline bool forget(const QString &path)
{
    const QByteArray file = QFile::encodeName(path);
    const QList<QByteArray> have = names(file);
    QList<const char *> all(std::begin(kCarried), std::end(kCarried));
    all << kChecksum << zirah::once::kMarkOpened;
    for (const char *name : all) {
        if (!have.contains(name)) continue;
        if (!onFile(file, [&] { return ::removexattr(file.constData(), name) == 0 || errno == ENODATA; })) return false;
    }
    return true;
}

/** What the marks add up to, for the status line, the details pane and the sheet. */
struct Facts
{
    zirah::once::Origin mark;
    QString device;      // received: from which phone or computer
    QString checksum;    // "sha256 match", "sha512 kept"…
    QString by;          // the app that saved it, or ""
    bool nearby = false;
    bool remote = false; // dropped on the Zirah Remote app on that computer (src/remotedesktop/fileshelper.cpp)

    static Facts of(const QString &path)
    {
        Facts f;
        f.mark = zirah::once::originOf(path);
        const QString via = zirah::once::readMark(path, "user.zirah.via");
        f.nearby = via == QLatin1String("nearby");
        f.remote = via == QLatin1String("remote");
        f.device = zirah::once::readMark(path, "user.zirah.from");
        f.checksum = zirah::once::readMark(path, kChecksum);
        // The one who asked for it, when Downloads fetched it for another app
        if (f.nearby) f.by = QStringLiteral("Nearby Share");
        else if (f.remote) f.by = QStringLiteral("Zirah Remote");
        else if (via == QLatin1String("firefox")) f.by = QStringLiteral("Firefox");
        else if (!via.isEmpty() && via != QLatin1String("you") && via != QLatin1String("test")) f.by = via;
        else f.by = f.mark.savedBy;
        return f;
    }
};
}
