// SPDX-License-Identifier: GPL-3.0-or-later
#include "tempscan.h"
#include "spacescan.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace doctor::temps
{
namespace
{
bool halted(const std::atomic_bool *stop) { return stop && stop->load(std::memory_order_relaxed); }

qint64 touchedOf(const struct stat &sb)
{
    // As systemd-tmpfiles ages them: the newest of changed, opened and moved
    return qMax(qMax(qint64(sb.st_mtime), qint64(sb.st_atime)), qint64(sb.st_ctime));
}

void note(OpenSet &set, const QString &link)
{
    struct stat sb;
    if (::stat(QFile::encodeName(link).constData(), &sb) == 0) set.ids.insert(qMakePair(quint64(sb.st_dev), quint64(sb.st_ino)));
    const QString target = QFile::symLinkTarget(link);
    if (target.startsWith(u'/')) set.paths << QString(target).remove(QStringLiteral(" (deleted)"));
}

// What a folder holds, all of it the person's and nothing live in it; false when it must be left
struct Inside
{
    qint64 bytes = 0, touched = 0;
    bool open = false;
};
bool lookInside(const QString &path, uint uid, const OpenSet &open, Inside &in, int depth, qint64 &budget, const std::atomic_bool *stop)
{
    if (depth > 16 || --budget < 0 || halted(stop)) return false;
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return false;
    DIR *d = fdopendir(fd);
    if (!d) { ::close(fd); return false; }
    bool fine = true;
    QStringList dirs;
    while (dirent *e = readdir(d)) {
        if (std::strcmp(e->d_name, ".") == 0 || std::strcmp(e->d_name, "..") == 0) continue;
        if (--budget < 0) { fine = false; break; }
        struct stat sb;
        if (fstatat(dirfd(d), e->d_name, &sb, AT_SYMLINK_NOFOLLOW) != 0) continue;
        // Someone else's, or a socket or a pipe: something lives here
        if (sb.st_uid != uid || S_ISSOCK(sb.st_mode) || S_ISFIFO(sb.st_mode) || S_ISCHR(sb.st_mode) || S_ISBLK(sb.st_mode)) { fine = false; break; }
        in.touched = qMax(in.touched, touchedOf(sb));
        in.open = in.open || open.has(quint64(sb.st_dev), quint64(sb.st_ino));
        if (S_ISDIR(sb.st_mode)) dirs << path + u'/' + QString::fromUtf8(e->d_name);
        else in.bytes += qint64(sb.st_blocks) * 512;
    }
    closedir(d);
    for (const QString &sub : std::as_const(dirs)) {
        if (!fine) break;
        fine = lookInside(sub, uid, open, in, depth + 1, budget, stop);
    }
    return fine;
}

void lookAtTemp(const QString &root, const QString &pile, uint uid, qint64 now, const OpenSet &open, Scan &out, const std::atomic_bool *stop)
{
    const QDir dir(root);
    for (const QString &name : dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
        if (halted(stop)) return;
        if (liveName(name)) continue;
        const QString path = root + u'/' + name;
        struct stat sb;
        if (::lstat(QFile::encodeName(path).constData(), &sb) != 0 || sb.st_uid != uid) continue;
        Item it;
        it.path = path;
        it.pile = pile;
        if (S_ISREG(sb.st_mode)) {
            it.bytes = qint64(sb.st_blocks) * 512;
            it.touched = touchedOf(sb);
            it.open = open.has(quint64(sb.st_dev), quint64(sb.st_ino));
        } else if (S_ISDIR(sb.st_mode)) {
            Inside in;
            in.touched = touchedOf(sb);
            in.open = open.has(quint64(sb.st_dev), quint64(sb.st_ino)) || open.under(path);
            qint64 budget = 100000;
            if (!lookInside(path, uid, open, in, 0, budget, stop)) continue;
            it.bytes = in.bytes + qint64(sb.st_blocks) * 512;
            it.touched = in.touched;
            it.open = in.open;
        } else {
            continue;
        }
        it.old = !it.open && it.touched < now - kOld;
        out.items << it;
    }
}

void lookAtDownloads(const QString &path, const Roots &roots, qint64 now, const OpenSet &open, Scan &out, int depth, const std::atomic_bool *stop)
{
    if (depth > 3 || halted(stop)) return;
    const QDir dir(path);
    for (const QFileInfo &fi : dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
        if (halted(stop)) return;
        const QString name = fi.fileName();
        struct stat sb;
        if (::lstat(QFile::encodeName(fi.absoluteFilePath()).constData(), &sb) != 0) continue;
        if (S_ISDIR(sb.st_mode)) {
            if (!name.startsWith(u'.')) lookAtDownloads(fi.absoluteFilePath(), roots, now, open, out, depth + 1, stop);
            continue;
        }
        if (!S_ISREG(sb.st_mode)) continue;
        bool partial = !name.startsWith(u'.') && doctor::space::isPartial(name);
        if (name.startsWith(QLatin1String(".zirah-download-")) && name.endsWith(QLatin1String(".part"))) {
            // Zirah Downloads resumes these after a restart: only one it no longer lists is left behind
            const QString id = name.mid(16, name.size() - 16 - 5);
            partial = !id.isEmpty() && !roots.downloadIds.contains(id);
        }
        if (!partial) continue;
        Item it;
        it.path = fi.absoluteFilePath();
        it.pile = QStringLiteral("partial");
        it.bytes = qint64(sb.st_blocks) * 512;
        it.touched = touchedOf(sb);
        it.open = open.has(quint64(sb.st_dev), quint64(sb.st_ino));
        it.old = !it.open && it.touched < now - kOld;
        out.items << it;
    }
}
}

bool OpenSet::under(const QString &folder) const
{
    const QString f = folder + u'/';
    for (const QString &p : paths)
        if (p == folder || p.startsWith(f)) return true;
    return false;
}

OpenSet openFiles(const QString &procRoot, uint uid)
{
    OpenSet set;
    const QDir proc(procRoot);
    for (const QString &pid : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool number = false;
        pid.toInt(&number);
        if (!number) continue;
        const QString base = procRoot + u'/' + pid;
        struct stat sb;
        if (::stat(QFile::encodeName(base).constData(), &sb) != 0 || sb.st_uid != uid) continue;
        const QDir fds(base + QStringLiteral("/fd"));
        for (const QString &fd : fds.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System)) note(set, fds.absoluteFilePath(fd));
        note(set, base + QStringLiteral("/cwd"));
        QFile maps(base + QStringLiteral("/maps"));
        if (maps.open(QIODevice::ReadOnly)) {
            QSet<QString> mapped;
            for (const QByteArray &line : maps.readAll().split('\n')) {
                const int slash = int(line.indexOf(" /"));
                if (slash < 0) continue;
                mapped << QString::fromUtf8(line.mid(slash + 1)).trimmed().remove(QStringLiteral(" (deleted)"));
            }
            for (const QString &m : std::as_const(mapped)) {
                struct stat ms;
                if (::stat(QFile::encodeName(m).constData(), &ms) == 0) set.ids.insert(qMakePair(quint64(ms.st_dev), quint64(ms.st_ino)));
                set.paths << m;
            }
        }
    }
    return set;
}

bool liveName(const QString &name)
{
    static const char *const kExact[] = {".X11-unix", ".ICE-unix", ".XIM-unix", ".font-unix", ".Test-unix", "lost+found"};
    for (const char *e : kExact)
        if (name == QLatin1String(e)) return true;
    static const char *const kStarts[] = {"systemd-private-", "ssh-", "tmux-", "krb5cc", "pulse-", "dbus-", "orbit-", "gpg-", ".X", "xauth", "zirah-"};
    for (const char *s : kStarts)
        if (name.startsWith(QLatin1String(s))) return true;
    return false;
}

int ageBucket(qint64 touched, qint64 now)
{
    const qint64 age = now - touched;
    if (age < kDay) return 0;
    if (age < 10 * kDay) return 1;
    if (age < 30 * kDay) return 2;
    if (age < 90 * kDay) return 3;
    return 4;
}

QSet<QString> downloadIds(const QByteArray &stateJson)
{
    QSet<QString> ids;
    for (const QJsonValue &v : QJsonDocument::fromJson(stateJson).object().value(QLatin1String("downloads")).toArray()) {
        const QString id = v.toObject().value(QLatin1String("id")).toString();
        if (!id.isEmpty()) ids << id;
    }
    return ids;
}

qint64 Scan::bytes(const QString &pile, int which) const
{
    qint64 n = 0;
    for (const Item &i : items) {
        if (!pile.isEmpty() && i.pile != pile) continue;
        if (which == 1 && !i.old) continue;
        if (which == 2 && (i.old || i.open)) continue;
        if (which == 3 && !i.open) continue;
        n += i.bytes;
    }
    return n;
}

int Scan::count(const QString &pile, int which) const
{
    int n = 0;
    for (const Item &i : items) {
        if (!pile.isEmpty() && i.pile != pile) continue;
        if (which == 1 && !i.old) continue;
        if (which == 2 && (i.old || i.open)) continue;
        if (which == 3 && !i.open) continue;
        ++n;
    }
    return n;
}

Scan scan(const Roots &roots, uint uid, qint64 now, const OpenSet &open, const std::atomic_bool *stop)
{
    Scan out;
    if (!roots.tmp.isEmpty()) lookAtTemp(roots.tmp, QStringLiteral("tmp"), uid, now, open, out, stop);
    if (!roots.varTmp.isEmpty()) lookAtTemp(roots.varTmp, QStringLiteral("vartmp"), uid, now, open, out, stop);
    if (!roots.downloads.isEmpty()) lookAtDownloads(roots.downloads, roots, now, open, out, 0, stop);
    for (const Item &i : std::as_const(out.items)) out.ages[ageBucket(i.touched, now)] += i.bytes;
    std::stable_sort(out.items.begin(), out.items.end(), [](const Item &a, const Item &b) { return a.bytes > b.bytes; });
    return out;
}
}
