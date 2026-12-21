#pragma once
// Paint's files. Its own is OpenRaster (.ora), the open format other painting
// apps read: a zip with `mimetype` first and uncompressed, `stack.xml` (the
// layers, top first, with opacity, visibility and blend mode), each layer as
// a PNG in data/, a thumbnail and `mergedimage.png` (the whole picture).
// Paint adds zirah/paint.json (colours, last brush), which other apps skip.
//
// PNG, JPEG and WebP are flat pictures: opened as one layer, and saved with
// the layers joined.
#include "document.h"

#include <QVariantMap>

namespace Paint
{
struct Picture {
    QSize size;
    QList<Layer> layers;        // bottom first
    int current = 0;
    QVariantMap extra;          // zirah/paint.json
};

namespace Ora
{
bool write(const QString &path, const Picture &picture, const QImage &merged, QString *error);
bool read(const QString &path, Picture *out, QString *error);
}

// The kinds of file Paint saves: ora, png, jpeg, webp
QString fileKindOf(const QString &path);          // by the name's ending, "" when not a picture Paint opens
QString suffixFor(const QString &kind);           // ora, png, jpg, webp
bool canWrite(const QString &kind);               // WebP needs Qt's image formats plugin
bool readFlat(const QString &path, const QString &layerName, Picture *out, QString *error);
bool writeFlat(const QString &path, const QString &kind, const QImage &merged, QString *error);

// Largest picture Paint opens or makes, in pixels (memory: about 4 bytes a
// pixel for each layer, twice over while painting)
constexpr qint64 kMaxPixels = 64ll * 1024 * 1024;
constexpr int kMaxSide = 16384;
}
