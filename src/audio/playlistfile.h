#pragma once
// Playlist files: .m3u8 (UTF-8), .m3u (UTF-8, else Latin-1) and .pls.
// Zirah Audio keeps its playlists as ~/Music/Playlists/<name>.m3u8, with the
// songs' paths relative to the playlist's folder when they're inside the
// music folder (so the folder can move) and absolute otherwise.
#include <QString>
#include <QStringList>
#include <functional>

namespace Audio::PlaylistFile
{
/** The songs' absolute paths, in order. Web addresses are left out. */
QStringList read(const QString &file);
/** Writes an .m3u8; `describe` gives each song's "#EXTINF" {seconds, "Artist - Title"} if known */
struct Info { int seconds = -1; QString text; };
bool write(const QString &file, const QStringList &paths, const std::function<Info(const QString &)> &describe = {});
/** The playlist's name: its file's name without the extension */
QString name(const QString &file);
}
