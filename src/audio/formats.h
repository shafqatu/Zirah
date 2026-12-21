#pragma once
// The kinds of sound file Zirah Audio lists and plays: what Debian 13's
// FFmpeg decodes and people keep music in. Shared by the app and its sealed
// scanner (header only).
#include <QFileInfo>
#include <QStringList>

namespace Audio
{
inline const QStringList &audioSuffixes()
{
    static const QStringList s = {"mp3", "mp2", "m4a", "m4b", "aac", "alac", "flac", "wav", "wave", "w64", "aif", "aiff", "aifc",
                                  "ogg", "oga", "opus", "spx", "wma", "asf", "ape", "wv", "dsf", "dff", "mka", "mpc", "tta",
                                  "ac3", "eac3", "dts", "caf"};
    return s;
}

inline bool isAudioFile(const QString &path) { return audioSuffixes().contains(QFileInfo(path).suffix().toLower()); }

inline const QStringList &playlistSuffixes()
{
    static const QStringList s = {"m3u8", "m3u", "pls"};
    return s;
}

inline bool isPlaylistFile(const QString &path) { return playlistSuffixes().contains(QFileInfo(path).suffix().toLower()); }
}
