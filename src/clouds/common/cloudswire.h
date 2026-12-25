#pragma once
// How cloud drives' service (zirah-clouds) and the apps talk, and where its
// files are. One Unix socket in the person's runtime folder, never the
// session bus:
//
//   $XDG_RUNTIME_DIR/zirah-clouds/socket     Files, Control Panel › Accounts,
//                                             zirah-clouds-ask (tests)
//
// A frame is a 4-byte big-endian length and that many bytes of compact JSON
// (8 MB at most), as zirah-pim's (src/pim/core/wire.h). Requests:
// {"op": "...", "id": n, ...}; replies carry the same "id" and either the
// answer's fields or {"error": "words for the person"}. Connections that
// asked {"op": "watch"} get {"push": "state", "state": {…}} whenever
// something changes, and {"push": "signin", …} when a sign-in ends.
// ZIRAH_CLOUDS_SOCKET points elsewhere for tests. Header only.
//
// Files on disk (all in the person's home, on the encrypted disk):
//   ~/Clouds/<drive>                          each drive, a FUSE mount (rclone)
//   ~/.config/zirah/clouds/drives.json       the drives and their kept folders
//   ~/.config/zirah/clouds/rclone.conf       rclone's settings: sign-in tokens;
//                                             encrypted (NaCl secretbox), its key
//                                             in the keyring (org.zirah.Clouds)
//   ~/.cache/zirah/clouds/                   files opened but not kept (rclone's
//                                             VFS cache: vfs/<remote>/<path>)
//   ~/.local/share/zirah/clouds/<id>/kept/   kept folders: real local copies,
//                                             synced both ways (rclone bisync)
//   ~/.local/state/zirah/clouds/kept.json    the kept folders, for Search
//   ~/.local/state/zirah/clouds/<id>/        bisync's listings, traffic counts
#include <QByteArray>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QString>

#include <utility>

namespace clouds
{
constexpr qsizetype kMaxFrame = 8 * 1024 * 1024;

inline QString runtimeDir()
{
    QString run = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (run.isEmpty()) run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    return run + QStringLiteral("/zirah-clouds");
}

inline QString socketPath()
{
    const QString env = qEnvironmentVariable("ZIRAH_CLOUDS_SOCKET");
    return env.isEmpty() ? runtimeDir() + QStringLiteral("/socket") : env;
}

inline QString homeDir() { return QDir::homePath(); }
inline QString mountRoot() { return homeDir() + QStringLiteral("/Clouds"); }
inline QString configDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/clouds"); }
inline QString cacheDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/clouds"); }
inline QString dataDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/clouds"); }
inline QString stateDir()
{
    QString s = qEnvironmentVariable("XDG_STATE_HOME");
    if (s.isEmpty()) s = homeDir() + QStringLiteral("/.local/state");
    return s + QStringLiteral("/zirah/clouds");
}
inline QString keptListPath() { return stateDir() + QStringLiteral("/kept.json"); }

inline QByteArray frame(const QJsonObject &o)
{
    const QByteArray body = QJsonDocument(o).toJson(QJsonDocument::Compact);
    QByteArray out;
    out.reserve(body.size() + 4);
    const quint32 n = quint32(body.size());
    out.append(char(n >> 24)).append(char(n >> 16)).append(char(n >> 8)).append(char(n));
    out.append(body);
    return out;
}

/** Take whole frames off the front of `buffer`; false when it isn't frames (close then). */
template <typename Fn> bool takeFrames(QByteArray &buffer, Fn onFrame)
{
    while (buffer.size() >= 4) {
        const auto *p = reinterpret_cast<const uchar *>(buffer.constData());
        const quint32 n = (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | quint32(p[3]);
        if (n > quint32(kMaxFrame)) return false;
        if (buffer.size() < qsizetype(4 + n)) return true;
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(buffer.mid(4, n), &err);
        buffer.remove(0, 4 + n);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) return false;
        onFrame(doc.object());
    }
    return true;
}

/** "Budget 2027.conflict1.xlsx" → {"Budget 2027.xlsx", 1}; {"", 0} for other names. */
inline std::pair<QString, int> conflictOf(const QString &name)
{
    // bisync's names with --suffix-keep-extension: <base>.conflict<N><.ext>
    const int at = name.indexOf(QLatin1String(".conflict"));
    if (at <= 0) return {QString(), 0};
    int i = at + 9, n = 0;
    // A name with more digits than an int holds (".conflict99999999999") counted
    // past the int's end; bisync's own numbers stay small, so such a name is
    // just a name (25 Dec 2026)
    while (i < name.size() && name.at(i).isDigit()) {
        if (n > 99999999) return {QString(), 0};
        n = n * 10 + name.at(i++).digitValue();
    }
    if (n == 0 || (i < name.size() && name.at(i) != u'.')) return {QString(), 0};
    return {name.left(at) + name.mid(i), n};
}
}
