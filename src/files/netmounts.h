#pragma once
// Other computers' folders that are open here (Files > Network), as the mount
// table has them: where each one is on this computer, whose it is, and which of
// that computer's folders. Ours are under $XDG_RUNTIME_DIR/ferrix-net (SFTP, by
// sshfs) and /run/ferrix-net/UID (Windows and Samba, by mount.cifs).
#include <QDir>
#include <QFile>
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

/** A field of the mount table, which writes a space as \040 (and tab, newline and backslash alike) */
inline QString plain(const QByteArray &field)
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

/** Every mount in @table below one of @folders: QStorageInfo::mountedVolumes()
 *  asks each one how full it is, servers too, and waits for one that's gone */
inline QStringList below(const QByteArray &table, const QStringList &folders)
{
    QStringList out;
    for (const QByteArray &line : table.split('\n')) {
        const QString point = plain(line.split(' ').value(4));
        for (const QString &f : folders)
            if (point.startsWith(f + "/") && !out.contains(point)) out << point;
    }
    return out;
}

/** The ones in @table (/proc/self/mountinfo) under our two folders */
inline QList<NetMount> read(const QByteArray &table, const QString &sftp, const QString &smb)
{
    QList<NetMount> out;
    for (const QByteArray &line : table.split('\n')) {
        const QList<QByteArray> fields = line.split(' ');
        if (fields.size() < 10) continue;
        NetMount m;
        m.point = plain(fields.at(4));
        const bool bySsh = m.point.startsWith(sftp + "/");
        if (!bySsh && !m.point.startsWith(smb + "/")) continue;
        m.kind = bySsh ? QStringLiteral("sftp") : QStringLiteral("smb");
        const int dash = fields.indexOf("-");
        if (dash > 0 && dash + 2 < fields.size()) m.source = plain(fields.at(dash + 2));
        takeApart(&m);
        if (m.host.isEmpty()) m.host = m.point.section('/', -1);
        out << m;
    }
    return out;
}

inline QByteArray table()
{
    QFile f(QStringLiteral("/proc/self/mountinfo"));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

inline QList<NetMount> all()
{
    return read(table(), sftpRoot(), smbRoot());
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
