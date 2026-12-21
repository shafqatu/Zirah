#pragma once
// Reading pictures for the viewer: every kind Zirah Pictures opens, as frames
// ready to show (turned upright, colours turned into sRGB for the screen).
//
//   Qt's readers (PNG, JPEG, GIF, WebP, TIFF, BMP, ICO, PPM, TGA, ICNS, WBMP) and
//   KDE's image-format plugins (HEIC/HEIF, AVIF, JPEG XL, PSD, XCF, Krita,
//   OpenRaster, JPEG 2000, OpenEXR, HDR, DDS, QOI, PCX, PIC, SGI, raw …) through
//   QImageReader; camera raw first as the camera's own preview (LibRaw), which is
//   instant; SVG drawn by librsvg; APNG frames put together here (Qt's PNG reader
//   shows only the first).
//
// Pictures above 100 megapixels come as a sharp preview (longest side 8192) with
// `preview` set; the full picture is read for editing.
#include <QImage>
#include <QList>
#include <QSize>
#include <QString>
#include <QStringList>

namespace Pictures
{
struct Frame {
    QImage image;
    int delay = 0;               // ms before the next frame (moving pictures)
};

struct Loaded {
    QString path;
    QString error;               // "" when it loaded
    QString kind;                // "HEIC", "JPEG", "Camera raw (CR3)" …
    QString format;              // QImageReader's name or ours: "heif", "jpeg", "svg", "apng", "raw" …
    QSize size;                  // the picture's own size, upright
    QList<Frame> frames;         // one for a still picture
    bool animated = false;
    int loops = -1;              // -1 forever
    int page = 0, pages = 1;     // TIFF pages, ICO sizes
    bool preview = false;        // frames[0] is smaller than `size`
    bool vector = false;         // SVG: can be drawn again sharper
    bool hasAlpha = false;
    qint64 bytes = 0;
};

// Read a picture. `page` for multi-page files; `maxSide` > 0 asks for at most that
// many pixels on the longer side (thumbnails, previews), 0 the usual (huge pictures
// and raw as previews), < 0 everything at full size (raw developed: slow).
// Safe on worker threads.
Loaded load(const QString &path, int page = 0, int maxSide = 0);

// Draw an SVG again at `size` (sharp at the zoom it's shown at)
QImage renderSvg(const QString &path, QSize size);

// A small picture for the strip, the grid and Files: at most `side` pixels,
// from the camera's own preview where there is one. Safe on worker threads.
QImage thumbnail(const QString &path, int side);

// Every suffix the viewer opens (lower case, no dot), and the MIME types
bool isPicture(const QString &path);
QStringList pictureSuffixes();
QString kindName(const QString &path);
bool isRaw(const QString &path);

// Raise Qt's 256 MB picture limit (call once at start)
void allowBigPictures();
}
