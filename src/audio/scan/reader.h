#pragma once
// What zirah-audio-scan says about one sound file: its tags (TagLib's
// PropertyMap, the same keys for every format), its sound (length, rate,
// bits, codec) and its cover art (the front picture in the file, else
// cover.jpg, folder.jpg, front.png… beside it), decoded and scaled here to
// 512 px and 128 px JPEGs so the app never decodes a picture from a file.
//
// One JSON line per file:
//   {"path", "ok": true, "tags": {title, artist, album, albumArtist, genre, composer, comment, lyrics,
//     year, track, tracks, disc, discs, rgTrackGain, rgTrackPeak, rgAlbumGain, rgAlbumPeak},
//    "audio": {length, bitrate, rate, channels, bits, codec},
//    "art": {key, source: "embedded"|"folder", width, height, large, small}}     (large/small: base64 JPEG,
//                                                                               the first time a key comes up)
//   {"path", "ok": false, "error": "…"}
#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QString>

namespace scan
{
// What one run has seen already: pictures sent, each folder's own picture
struct Memo
{
    QSet<QString> sentArt;
    QHash<QString, QByteArray> folderArt;   // folder → its picture's bytes ("" when it has none)
};

/** Before sealing: the picture decoders cover art uses, loaded now (nothing can be loaded after). */
void warmUp();
/** After sealing (--check-sandbox): a JPEG and a PNG still decode and scale. */
bool decodesPicture();
/** One file's line (see above). */
QJsonObject readFile(const QString &path, Memo &memo);
/** The picture's kind from its first bytes: "jpeg", "png", "gif", "webp", "bmp" or "" (not read) */
QByteArray pictureKind(const QByteArray &bytes);
}
