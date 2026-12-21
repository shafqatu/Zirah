#pragma once
// A song as Zirah Audio knows it: a row of the library's songs table, or
// what the sealed scanner said about a file opened from elsewhere (which the
// library never stores).
#include <QJsonObject>
#include <QString>
#include <QVariantMap>

#include <cmath>

namespace Audio
{
struct Song
{
    qint64 id = 0;                     // the library's row, 0 when not in the library
    QString path, title, artist, album, albumArtist, genre, composer, comment, codec, lyrics;
    QString art;                       // the cover's key in the picture cache ("" when none)
    int year = 0, track = 0, tracks = 0, disc = 0, discs = 0;
    int bitrate = 0, rate = 0, bits = 0, channels = 0;
    double length = 0;
    double rgTrackGain = NAN, rgTrackPeak = NAN, rgAlbumGain = NAN, rgAlbumPeak = NAN;
    qint64 albumId = 0, artistId = 0;
    qint64 added = 0, lastPlayed = 0;  // seconds since 1970
    int plays = 0;
    bool loved = false, recording = false;
    bool known = false;                // read by the scanner (else only the file name is known)

    /** The song's artist, else the album's, else "Unknown artist" */
    QString shownArtist() const;
    /** Who the album is filed under: the album artist, else the artist */
    QString albumOwner() const;
    /** For QML: path, title, artist, album, albumArtist, year, track, disc, length, lengthText, artUrl,
     *  artUrlLarge, genre, composer, codec, quality, plays, lastPlayed, loved, added, inLibrary, songId, albumId, artistId */
    QVariantMap toMap() const;

    /** From a scanner line (scan/reader.h) */
    static Song fromScan(const QJsonObject &line);
    /** Only what the file's name says */
    static Song fromPath(const QString &path);
};

/** 75 → "1:15", 3725 → "1:02:05" */
QString clockText(double seconds);
/** "FLAC · 24-bit · 96 kHz", "MP3 · 320 kbit/s" */
QString qualityText(const Song &s);
}
