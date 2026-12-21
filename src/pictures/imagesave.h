#pragma once
// Saving and converting pictures (Edit › Export, and Many at once): every kind
// Zirah Pictures can write, with a quality, the size the file will be, the
// camera details carried over (and the location left out unless kept), colours
// turned into sRGB for any screen, and a background job for many pictures.
//
// Writers: Qt's (JPEG, PNG, WebP, TIFF, BMP, ICO, PPM) and KDE's image-format
// plugins (AVIF, HEIC, JPEG XL, QOI, TGA) through QImageWriter, and our own GIF
// writer (Qt has none). Details are copied by meta.h (Exiv2).
#include <QImage>
#include <QList>
#include <QObject>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <atomic>
#include <functional>

#include "editengine.h"

namespace Pictures
{
struct SaveKind {
    QString id;          // jpeg png webp avif heic jxl tiff gif bmp ico qoi
    QString name;        // "JPEG", "JPEG XL" …
    QString suffix;      // "jpg", "jxl" …
    bool lossy;          // has a quality
    bool alpha;          // keeps see-through parts
    bool details;        // can carry camera details (EXIF/XMP)
    bool available;      // the writer is installed here
};
QList<SaveKind> saveKinds();
const SaveKind *saveKind(const QString &id);
QString kindForSuffix(const QString &suffix);      // "jpg" → "jpeg"; "" when it can't be written

struct SaveOptions {
    QString kind = "jpeg";
    int quality = 85;              // 1..100 for lossy kinds
    bool keepDetails = true;       // camera, date, lens (EXIF), ratings (XMP)
    bool keepLocation = false;     // GPS: off unless asked
    bool sRGB = true;              // turn other colour spaces (Display P3, Adobe RGB) into sRGB
    QString originalPath;          // where the details come from ("" = none)
};

// Encode `picture` and write it to `path` (replacing it atomically). "" or a plain message.
QString savePicture(const QImage &picture, const QString &path, const SaveOptions &o);

// Encode into memory (the size estimate and the 100% peek)
QByteArray encode(const QImage &picture, const SaveOptions &o, QString *error = nullptr);

// About how big the file of `fullSize` pixels will be: encodes `sample` (a part of
// the picture at 100%) and scales by pixel count. Bytes.
qint64 estimateSize(const QImage &sample, QSize fullSize, const SaveOptions &o);

// Our own GIF writer: one picture, 256 colours (median cut, ordered dithering off),
// see-through kept as one transparent colour
QByteArray encodeGif(const QImage &picture);

// Many at once. Run on a worker thread (QtConcurrent); `progress` is called after each
// picture with (done, total, path written or "", message or ""). `stop` set → stops after
// the current one. Names: `pattern` with {n} (01, 02 …) and {name} (the old name).
struct BatchJob {
    QStringList paths;
    QString folder;                // made if missing
    QString pattern = "{name}";
    int longestSide = 0;           // 0 = keep
    bool upright = true;           // apply the camera's rotation flag to the pixels
    SaveOptions save;
};
struct BatchResult { int done = 0; int failed = 0; qint64 bytesIn = 0; qint64 bytesOut = 0; QStringList written; QStringList errors; };
BatchResult runBatch(const BatchJob &job, const std::atomic_bool &stop,
                     const std::function<void(int, int, const QString &, const QString &)> &progress);

// Read a picture for editing or converting: the first page/frame, turned upright
// by its camera flag, at full size. "" error or a message.
QImage readPicture(const QString &path, QString *error = nullptr);
/** When the reader Qt picked for a kind fails, the picture read by any other installed
 *  reader of that kind (@p format, else the file's suffix): Qt's own TGA reader and KDE's
 *  both say "tga", and which one Qt asks first depends on the order it finds them; Qt's
 *  takes only TGA 2.0 files, KDE's the older ones too. Null when none can. */
QImage readWithOtherReaders(const QString &path, QByteArray format = {});
/** TGA files carry no signature. When the reader Qt asks first refuses one (Qt's own
 *  takes TGA 2.0 files only), Qt asks every reader whether it knows the bytes, and the
 *  icon reader may answer with a 256×256 jumble; which TGA reader comes first depends on
 *  the order the plugins sit on the disk. So these kinds are read by their name's readers
 *  first, in a fixed order (KDE's, then Qt's). isUnmarkedKind: the file is such a kind;
 *  readUnmarkedKind: the picture, null for other kinds or when neither reader can. */
bool isUnmarkedKind(const QString &path);
QImage readUnmarkedKind(const QString &path);
}
