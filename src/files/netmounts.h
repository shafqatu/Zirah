#pragma once
// Other computers' folders that are open here (Files > Network), as the mount
// table has them: where each one is on this computer, whose it is, and which of
// that computer's folders. Ours are under $XDG_RUNTIME_DIR/ferrix-net (SFTP, by
// sshfs) and /run/ferrix-net/UID (Windows and Samba, by mount.cifs).
#include "drivemounts.h"

#include <QDir>
#include <QList>
#include <QRegularExpression>
#include <QString>
#include <optional>
#include <unistd.h>

struct NetMount {
    QString point;    // where it is here
    QString kind;     // sftp | smb
    QString source;   // "web@studio-server:/srv/www", "//nas/photos"
    QString host;     // "studio-server"
    QString remote;   // "/srv/www"; "" for the home folder there
};

namespace netmounts
{
inline QString sftpRoot()
{
    const QString dir = qEnvironmentVariable("XDG_RUNTIME_DIR");
    return (dir.isEmpty() ? QDir::tempPath() : dir) + "/ferrix-net";
}
inline QString smbRoot()
{
    return QStringLiteral("/run/ferrix-net/%1").arg(getuid());
}

/** "web@host:/srv/www" and "//host/share" taken apart */
inline void takeApart(NetMount *m)
{
    if (m->source.startsWith(QLatin1String("//"))) {
        m->host = m->source.section('/', 2, 2);
        m->remote = "/" + m->source.section('/', 3);
        return;
    }
    static const QRegularExpression ssh(QStringLiteral("^(?:(.*?)@)?([^@:/\\[\\]]+|\\[[^\\]]+\\]):(.*)$"));
    const QRegularExpressionMatch found = ssh.match(m->source);
    m->host = found.hasMatch() ? found.captured(2) : QString();
    m->remote = found.captured(3);
    if (m->host.startsWith('[')) m->host = m->host.mid(1, m->host.size() - 2);
}

/** The ones in @table (/proc/self/mountinfo) under our two folders */
inline QList<NetMount> read(const QByteArray &table, const QString &sftp, const QString &smb)
{
    QList<NetMount> out;
    for (const ferrix::MountLine &line : ferrix::mountLines(table)) {
        const bool bySsh = line.point.startsWith(sftp + "/");
        if (!bySsh && !line.point.startsWith(smb + "/")) continue;
        NetMount m;
        m.point = line.point;
        m.kind = bySsh ? QStringLiteral("sftp") : QStringLiteral("smb");
        m.source = line.source;
        takeApart(&m);
        if (m.host.isEmpty()) m.host = m.point.section('/', -1);
        out << m;
    }
    return out;
}

inline QList<NetMount> all()
{
    return read(ferrix::mountTable(), sftpRoot(), smbRoot());
}

/** The one @path is in (asks no server anything) */
inline std::optional<NetMount> at(const QString &path)
{
    if (!path.startsWith(sftpRoot() + "/") && !path.startsWith(smbRoot() + "/")) return {};
    for (const NetMount &m : all())
        if (path == m.point || path.startsWith(m.point + "/")) return m;
    return {};
}

/** What its folder is called: "www" for /srv/www, else the computer's own name */
inline QString folderName(const NetMount &m)
{
    const QString last = m.remote.section('/', -1, -1, QString::SectionSkipEmpty);
    return last.isEmpty() ? m.host : last;
}
}
