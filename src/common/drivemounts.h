#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// The drives that are open here, found without asking anybody else's computer.
// QStorageInfo::mountedVolumes() opens the top folder of every mount and asks how
// full it is, a server's folder too (Files > Network), and a server that's gone
// never answers: whoever asked stands still, the whole desktop if it was the
// shell. The kernel's own list of mounts says where everything is without asking;
// only the ones wanted are asked then. (QStorageInfo(path) is fine: it asks the
// one mount that path is in.)
#include <QByteArray>
#include <QFile>
#include <QList>
#include <QStorageInfo>
#include <QString>
#include <QStringList>

namespace ferrix
{
struct MountLine {
    QString point;     // where it is here
    QString source;    // "/dev/sda1", "web@studio-server:/srv/www"
};

inline QByteArray mountTable()
{
    QFile f(QStringLiteral("/proc/self/mountinfo"));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

/** A field of the table, which writes a space as \040 (and tab, newline and backslash alike) */
inline QString mountField(const QByteArray &field)
{
    QByteArray out;
    for (int i = 0; i < field.size(); ++i) {
        bool ok = false;
        const int code = field.at(i) == '\\' ? field.mid(i + 1, 3).toInt(&ok, 8) : 0;
        if (ok && field.size() - i > 3) { out += char(code); i += 3; }
        else out += field.at(i);
    }
    return QString::fromUtf8(out);
}

/** Every mount in @table, in its order */
inline QList<MountLine> mountLines(const QByteArray &table)
{
    QList<MountLine> out;
    for (const QByteArray &line : table.split('\n')) {
        const QList<QByteArray> fields = line.split(' ');
        const qsizetype dash = fields.indexOf("-", 6);   // (some fields before it come and go)
        if (dash < 0 || dash + 2 >= fields.size()) continue;
        out << MountLine{mountField(fields.at(4)), mountField(fields.at(dash + 2))};
    }
    return out;
}

/** Where something in @table is mounted below one of @folders, each place once */
inline QStringList mountsBelow(const QByteArray &table, const QStringList &folders)
{
    QStringList out;
    for (const MountLine &m : mountLines(table))
        for (const QString &f : folders)
            if (m.point.startsWith(f + QLatin1Char('/')) && !out.contains(m.point)) out << m.point;
    return out;
}

/** Where udisks2 opens the drives @user plugs in; nowhere without a name */
inline QStringList driveFolders(const QString &user)
{
    if (user.isEmpty()) return {};
    return {QStringLiteral("/media/") + user, QStringLiteral("/run/media/") + user};
}

/** The drives open below one of @folders */
inline QList<QStorageInfo> drivesBelow(const QStringList &folders)
{
    QList<QStorageInfo> out;
    if (folders.isEmpty()) return out;
    for (const QString &point : mountsBelow(mountTable(), folders)) {
        const QStorageInfo v(point);
        // (Closed in the meantime? Then Qt answers for the disk its folder is on)
        if (v.isValid() && v.isReady() && v.bytesTotal() > 0 && v.rootPath() == point) out << v;
    }
    return out;
}
}
