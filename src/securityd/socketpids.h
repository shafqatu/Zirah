// Which processes hold sockets, for the security service's listeners and the
// remote line's own sockets: one look through /proc for all the sockets new
// since the last look, never one look for each. Any program of a person's can
// open thousands of sockets; looked for one by one, each reading every
// process's open files, they would hold the service up.
//
//   make tests APP=socketpids
#pragma once

#include <QDir>
#include <QFile>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

#include <algorithm>

#include <sys/stat.h>

namespace zirah::socketpids {

// New sockets looked for in one look; the rest wait for the next
constexpr qsizetype kAtOnce = 256;

// The new sockets to look for now: the oldest first (the kernel numbers
// sockets as they're made), kAtOnce at most, so a program opening more and
// more of them never keeps an older one (the line's) waiting
inline QList<quint64> firstOnes(QList<quint64> inodes)
{
    std::sort(inodes.begin(), inodes.end());
    inodes.erase(std::unique(inodes.begin(), inodes.end()), inodes.end());
    if (inodes.size() > kAtOnce) inodes.resize(kAtOnce);
    return inodes;
}

// The socket an open file is, from its link's target ("socket:[1234]"); 0 if none
inline quint64 socketOf(const QString &target)
{
    const qsizetype at = target.lastIndexOf(QLatin1String("socket:["));
    if (at < 0 || (at > 0 && target.at(at - 1) != u'/') || !target.endsWith(u']')) return 0;
    bool ok = false;
    const quint64 inode = QStringView(target).mid(at + 8, target.size() - at - 9).toULongLong(&ok);
    return ok ? inode : 0;
}

// inode → the pid that holds it, for each socket of `want` (inode → its
// owner's uid) that a process of that owner holds: one look through /proc
// for all of them, done once each is found
inline QHash<quint64, uint> find(const QHash<quint64, uint> &want, const QString &procRoot = QStringLiteral("/proc"))
{
    QHash<quint64, uint> found;
    if (want.isEmpty()) return found;
    QSet<uint> owners;
    for (const uint uid : want) owners.insert(uid);
    const QDir proc(procRoot);
    for (const QString &name : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        const uint pid = name.toUInt(&ok);
        if (!ok) continue;
        struct stat st {};
        if (::stat(QFile::encodeName(proc.filePath(name)).constData(), &st) != 0 || !owners.contains(st.st_uid)) continue;
        const QDir fd(proc.filePath(name) + QStringLiteral("/fd"));
        for (const QString &n : fd.entryList(QDir::System | QDir::NoDotAndDotDot)) {
            const quint64 inode = socketOf(QFile::symLinkTarget(fd.filePath(n)));
            if (!inode || found.contains(inode)) continue;
            const auto w = want.constFind(inode);
            if (w == want.cend() || *w != st.st_uid) continue;
            found.insert(inode, pid);
            if (found.size() == want.size()) return found;
        }
    }
    return found;
}

}   // namespace zirah::socketpids
