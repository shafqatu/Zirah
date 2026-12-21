#include "loader.h"
#include "imagesave.h"

#include <QBuffer>
#include <QColorSpace>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QMimeDatabase>
#include <QPainter>
#include <QSet>
#include <QtEndian>
#include <cairo.h>
#include <libraw/libraw.h>
// glib (under librsvg) has members called `signals`, which Qt defines as a word
#pragma push_macro("signals")
#undef signals
#include <librsvg/rsvg.h>
#pragma pop_macro("signals")

namespace Pictures
{
namespace
{
const int kPreviewSide = 8192;                 // huge pictures are shown at most this big at first
const qint64 kHugePixels = 100LL * 1000 * 1000;
const int kMaxFrames = 3000;                   // a moving picture this long is cut short
// ... and one whose decoded frames pass this: frame count and size come from the file,
// so a few kilobytes could otherwise ask for thousands of full-size pictures
const qint64 kMaxFrameBytes = 512LL * 1024 * 1024;
// Past the biggest sensors made (~400 MP): a raw file's size comes from the file
const qint64 kMaxRawPixels = 600LL * 1000 * 1000;

const QSet<QString> &rawSuffixes()
{
    static const QSet<QString> s{"dng", "cr2", "cr3", "crw", "nef", "nrw", "arw", "srf", "sr2", "raf", "orf", "rw2", "pef", "srw",
                                 "x3f", "erf", "mrw", "3fr", "mos", "kdc", "dcr", "iiq", "rwl", "fff", "mef", "raw"};
    return s;
}

// What people call each kind, by suffix
const QHash<QString, QString> &kindNames()
{
    static const QHash<QString, QString> k{
        {"jpg", "JPEG"}, {"jpeg", "JPEG"}, {"jpe", "JPEG"}, {"jfif", "JPEG"}, {"png", "PNG"}, {"apng", "APNG"}, {"gif", "GIF"},
        {"webp", "WebP"}, {"bmp", "BMP"}, {"dib", "BMP"}, {"ico", "ICO"}, {"cur", "Cursor"}, {"tif", "TIFF"}, {"tiff", "TIFF"},
        {"heic", "HEIC"}, {"heif", "HEIF"}, {"hif", "HEIF"}, {"avif", "AVIF"}, {"jxl", "JPEG XL"}, {"svg", "SVG"}, {"svgz", "SVG"},
        {"psd", "PSD"}, {"psb", "PSD"}, {"xcf", "XCF"}, {"kra", "Krita"}, {"ora", "OpenRaster"}, {"jp2", "JPEG 2000"},
        {"j2k", "JPEG 2000"}, {"jpx", "JPEG 2000"}, {"exr", "OpenEXR"}, {"hdr", "Radiance HDR"}, {"pic", "Softimage PIC"},
        {"dds", "DDS"}, {"qoi", "QOI"}, {"pcx", "PCX"}, {"tga", "TGA"}, {"icb", "TGA"}, {"vda", "TGA"}, {"vst", "TGA"},
        {"ppm", "PPM"}, {"pgm", "PGM"}, {"pbm", "PBM"}, {"pnm", "PNM"}, {"pam", "PAM"}, {"pfm", "PFM"}, {"xpm", "XPM"},
        {"xbm", "XBM"}, {"wbmp", "WBMP"}, {"icns", "ICNS"}, {"sgi", "SGI"}, {"rgb", "SGI"}, {"rgba", "SGI"}, {"bw", "SGI"},
        {"ras", "Sun raster"}, {"ani", "Animated cursor"}, {"iff", "IFF"}, {"ilbm", "IFF"}};
    return k;
}

QImage forScreen(QImage img)
{
    if (img.isNull()) return img;
    // Colours as meant: Display P3, Adobe RGB and the rest turned into the screen's sRGB
    const QColorSpace cs = img.colorSpace();
    if (cs.isValid() && cs != QColorSpace(QColorSpace::SRgb)) {
        if (img.format() == QImage::Format_Indexed8 || img.format() == QImage::Format_Mono || img.format() == QImage::Format_MonoLSB)
            img = img.convertToFormat(img.hasAlphaChannel() ? QImage::Format_ARGB32 : QImage::Format_RGB32);
        img.convertToColorSpace(QColorSpace(QColorSpace::SRgb));
    }
    return img.convertToFormat(img.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
}

QImage capped(const QImage &img, int maxSide)
{
    if (maxSide <= 0 || img.isNull() || qMax(img.width(), img.height()) <= maxSide) return img;
    return img.scaled(maxSide, maxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

// ---- camera raw (LibRaw) ---------------------------------------------------------------------

QImage rotatedForFlip(const QImage &img, int flip)
{
    QTransform t;
    if (flip == 3) t.rotate(180);
    else if (flip == 5) t.rotate(-90);
    else if (flip == 6) t.rotate(90);
    else return img;
    return img.transformed(t);
}

QImage fromLibRawImage(const libraw_processed_image_t *p)
{
    if (!p) return {};
    if (p->type == LIBRAW_IMAGE_JPEG) return QImage::fromData(QByteArray::fromRawData(reinterpret_cast<const char *>(p->data), int(p->data_size)));
    if (p->type != LIBRAW_IMAGE_BITMAP || p->bits != 8 || (p->colors != 3 && p->colors != 1)) return {};
    QImage out(p->width, p->height, QImage::Format_RGB32);
    const uchar *s = p->data;
    for (int y = 0; y < p->height; ++y) {
        auto *d = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < p->width; ++x, s += p->colors) d[x] = p->colors == 3 ? qRgb(s[0], s[1], s[2]) : qRgb(s[0], s[0], s[0]);
    }
    return out;
}

// The camera's own preview (instant), or a half-size development when it has none
// big enough; `full` develops the whole sensor (slow: seconds)
Loaded loadRaw(const QString &path, int maxSide, bool full)
{
    Loaded l;
    l.format = QStringLiteral("raw");
    l.kind = QObject::tr("Camera raw (%1)").arg(QFileInfo(path).suffix().toUpper());
    LibRaw raw;
    if (raw.open_file(QFile::encodeName(path).constData()) != LIBRAW_SUCCESS) {
        l.error = QObject::tr("This raw file isn't one LibRaw knows, or it's damaged.");
        return l;
    }
    const int flip = raw.imgdata.sizes.flip;
    const int w = raw.imgdata.sizes.width, h = raw.imgdata.sizes.height;
    l.size = (flip == 5 || flip == 6) ? QSize(h, w) : QSize(w, h);
    QImage img;
    if (!full && raw.unpack_thumb() == LIBRAW_SUCCESS) {
        int err = 0;
        libraw_processed_image_t *t = raw.dcraw_make_mem_thumb(&err);
        img = fromLibRawImage(t);
        LibRaw::dcraw_clear_mem(t);
        // The preview is stored as the sensor holds it: turn it as the camera was held
        if (!img.isNull()) img = rotatedForFlip(img, flip);
        if (!img.isNull() && qMax(img.width(), img.height()) < 1600 && maxSide == 0) img = QImage();   // too small to look at
    }
    if (img.isNull()) {
        raw.imgdata.params.use_camera_wb = 1;
        raw.imgdata.params.output_bps = 8;
        raw.imgdata.params.half_size = full ? 0 : 1;
        raw.imgdata.params.user_qual = full ? 3 : 0;   // AHD when developing all of it
        // Developing allocates by the sizes the file gives: absurd ones aren't developed
        const qint64 rawPixels = qint64(raw.imgdata.sizes.raw_width) * raw.imgdata.sizes.raw_height;
        const bool sane = w > 0 && h > 0 && rawPixels > 0 && rawPixels <= kMaxRawPixels && qint64(w) * h <= kMaxRawPixels;
        if (!sane || raw.unpack() != LIBRAW_SUCCESS || raw.dcraw_process() != LIBRAW_SUCCESS) {
            l.error = QObject::tr("This raw file couldn't be developed.");
            return l;
        }
        int err = 0;
        libraw_processed_image_t *p = raw.dcraw_make_mem_image(&err);
        img = fromLibRawImage(p);   // LibRaw has turned it already
        LibRaw::dcraw_clear_mem(p);
    }
    if (img.isNull()) {
        l.error = QObject::tr("This raw file couldn't be read.");
        return l;
    }
    img = forScreen(capped(img, maxSide));
    l.preview = img.width() < l.size.width();
    l.frames.append({img, 0});
    return l;
}

// ---- SVG (librsvg) ---------------------------------------------------------------------------

QSize svgSize(RsvgHandle *h)
{
    gdouble w = 0, ht = 0;
    if (rsvg_handle_get_intrinsic_size_in_pixels(h, &w, &ht) && w > 0 && ht > 0) return QSize(qCeil(w), qCeil(ht));
    // Only a viewBox: its proportions at 1024 across
    RsvgRectangle viewBox{};
    gboolean hasW = false, hasH = false, hasVB = false;
    RsvgLength lw{}, lh{};
    rsvg_handle_get_intrinsic_dimensions(h, &hasW, &lw, &hasH, &lh, &hasVB, &viewBox);
    if (hasVB && viewBox.width > 0 && viewBox.height > 0) return QSize(1024, qMax(1, qRound(1024 * viewBox.height / viewBox.width)));
    return QSize(1024, 1024);
}

QImage drawSvg(RsvgHandle *h, QSize size)
{
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    cairo_surface_t *s = cairo_image_surface_create_for_data(img.bits(), CAIRO_FORMAT_ARGB32, img.width(), img.height(), int(img.bytesPerLine()));
    cairo_t *cr = cairo_create(s);
    RsvgRectangle viewport{0, 0, double(size.width()), double(size.height())};
    GError *err = nullptr;
    const bool ok = rsvg_handle_render_document(h, cr, &viewport, &err);
    if (err) g_error_free(err);
    cairo_destroy(cr);
    cairo_surface_flush(s);
    cairo_surface_destroy(s);
    return ok ? img : QImage();
}

Loaded loadSvg(const QString &path, int maxSide)
{
    Loaded l;
    l.format = QStringLiteral("svg");
    l.kind = QStringLiteral("SVG");
    l.vector = true;
    l.hasAlpha = true;
    GError *err = nullptr;
    RsvgHandle *h = rsvg_handle_new_from_file(QFile::encodeName(path).constData(), &err);
    if (!h) {
        l.error = err ? QString::fromUtf8(err->message) : QObject::tr("This drawing couldn't be read.");
        if (err) g_error_free(err);
        return l;
    }
    rsvg_handle_set_dpi(h, 96);
    l.size = svgSize(h);
    // Drawn at least 2048 across so zooming in stays sharp until it's drawn again
    QSize draw = l.size;
    const int want = maxSide > 0 ? maxSide : 2048;
    if (qMax(draw.width(), draw.height()) != want) draw = l.size.scaled(want, want, Qt::KeepAspectRatio);
    QImage img = drawSvg(h, draw.expandedTo(QSize(1, 1)));
    g_object_unref(h);
    if (img.isNull()) {
        l.error = QObject::tr("This drawing couldn't be drawn.");
        return l;
    }
    l.frames.append({img, 0});
    return l;
}

// ---- APNG ------------------------------------------------------------------------------------

quint32 crc32(const QByteArray &data)
{
    static quint32 table[256];
    static bool made = false;
    if (!made) {
        for (quint32 n = 0; n < 256; ++n) {
            quint32 c = n;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[n] = c;
        }
        made = true;
    }
    quint32 c = 0xFFFFFFFFu;
    for (char b : data) c = table[(c ^ quint8(b)) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

QByteArray chunk(const QByteArray &type, const QByteArray &data)
{
    QByteArray out(4, 0);
    qToBigEndian<quint32>(quint32(data.size()), out.data());
    const QByteArray td = type + data;
    out += td;
    QByteArray crc(4, 0);
    qToBigEndian<quint32>(crc32(td), crc.data());
    return out + crc;
}

bool isApng(const QByteArray &png)
{
    if (!png.startsWith("\x89PNG\r\n\x1a\n")) return false;
    qsizetype pos = 8;
    while (pos + 8 <= png.size()) {
        const quint32 len = qFromBigEndian<quint32>(png.constData() + pos);
        const QByteArray type = png.mid(pos + 4, 4);
        if (type == "acTL") return true;
        if (type == "IDAT") return false;
        pos += 12 + qsizetype(len);
    }
    return false;
}

struct ApngFrame { quint32 w = 0, h = 0, x = 0, y = 0; int delay = 100; quint8 dispose = 0, blend = 0; QByteArray data; };

Loaded loadApng(const QByteArray &png, int maxSide)
{
    Loaded l;
    l.format = QStringLiteral("apng");
    l.kind = QStringLiteral("APNG");
    l.hasAlpha = true;
    QByteArray ihdr, shared;
    QList<ApngFrame> frames;
    ApngFrame *cur = nullptr;
    quint32 plays = 0;
    qsizetype pos = 8;
    while (pos + 12 <= png.size()) {
        const quint32 len = qFromBigEndian<quint32>(png.constData() + pos);
        if (pos + 12 + qsizetype(len) > png.size()) break;
        const QByteArray type = png.mid(pos + 4, 4);
        const QByteArray data = png.mid(pos + 8, len);
        if (type == "IHDR") ihdr = data;
        else if (type == "acTL" && len >= 8) plays = qFromBigEndian<quint32>(data.constData() + 4);
        else if (type == "fcTL" && len >= 26) {
            ApngFrame f;
            f.w = qFromBigEndian<quint32>(data.constData() + 4);
            f.h = qFromBigEndian<quint32>(data.constData() + 8);
            f.x = qFromBigEndian<quint32>(data.constData() + 12);
            f.y = qFromBigEndian<quint32>(data.constData() + 16);
            const quint16 num = qFromBigEndian<quint16>(data.constData() + 20);
            quint16 den = qFromBigEndian<quint16>(data.constData() + 22);
            if (den == 0) den = 100;
            f.delay = qMax(10, int(1000.0 * num / den));
            f.dispose = quint8(data[24]);
            f.blend = quint8(data[25]);
            frames.append(f);
            cur = &frames.last();
        } else if (type == "IDAT") {
            if (cur) cur->data += data;          // the default picture is the first frame
        } else if (type == "fdAT" && len > 4) {
            if (cur) cur->data += data.mid(4);
        } else if (type == "PLTE" || type == "tRNS" || type == "gAMA" || type == "cHRM" || type == "sRGB" || type == "iCCP") {
            shared += chunk(type, data);
        } else if (type == "IEND") break;
        pos += 12 + qsizetype(len);
        if (frames.size() > kMaxFrames) break;
    }
    if (ihdr.size() < 13 || frames.isEmpty()) {
        l.error = QObject::tr("This moving PNG is damaged.");
        return l;
    }
    const quint32 W = qFromBigEndian<quint32>(ihdr.constData()), H = qFromBigEndian<quint32>(ihdr.constData() + 4);
    if (W == 0 || H == 0 || qint64(W) * H > kHugePixels) {
        l.error = QObject::tr("This moving PNG is too big to play.");
        return l;
    }
    l.size = QSize(int(W), int(H));
    l.loops = plays == 0 ? -1 : int(plays);
    QImage canvas(l.size, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    qint64 kept = 0;
    for (const ApngFrame &f : frames) {
        // (in 64 bits: x + w from the file could wrap round in 32)
        if (f.data.isEmpty() || f.w == 0 || f.h == 0 || qint64(f.x) + f.w > W || qint64(f.y) + f.h > H) continue;
        QByteArray hdr = ihdr;
        qToBigEndian<quint32>(f.w, hdr.data());
        qToBigEndian<quint32>(f.h, hdr.data() + 4);
        const QByteArray one = QByteArray("\x89PNG\r\n\x1a\n", 8) + chunk("IHDR", hdr) + shared + chunk("IDAT", f.data) + chunk("IEND", {});
        const QImage part = QImage::fromData(one, "PNG").convertToFormat(QImage::Format_ARGB32_Premultiplied);
        if (part.isNull()) continue;
        const QImage before = f.dispose == 2 ? canvas.copy() : QImage();
        {
            QPainter p(&canvas);
            p.setCompositionMode(f.blend == 0 ? QPainter::CompositionMode_Source : QPainter::CompositionMode_SourceOver);
            p.drawImage(QPoint(int(f.x), int(f.y)), part);
        }
        const QImage shown = capped(canvas, maxSide);
        if (!l.frames.isEmpty() && kept + shown.sizeInBytes() > kMaxFrameBytes) break;   // cut short, as past kMaxFrames
        kept += shown.sizeInBytes();
        l.frames.append({shown, f.delay});
        if (f.dispose == 1) {
            QPainter p(&canvas);
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.fillRect(QRect(int(f.x), int(f.y), int(f.w), int(f.h)), Qt::transparent);
        } else if (f.dispose == 2) {
            canvas = before;
        }
    }
    if (l.frames.isEmpty()) l.error = QObject::tr("This moving PNG is damaged.");
    l.animated = l.frames.size() > 1;
    return l;
}
}

// ---- the rest: QImageReader ------------------------------------------------------------------

void allowBigPictures()
{
    QImageReader::setAllocationLimit(2048);    // MB: a 200-megapixel picture, decoded
}

bool isRaw(const QString &path)
{
    return rawSuffixes().contains(QFileInfo(path).suffix().toLower());
}

QStringList pictureSuffixes()
{
    QStringList s = kindNames().keys();
    for (const QString &r : rawSuffixes()) s << r;
    s.removeDuplicates();
    s.sort();
    return s;
}

bool isPicture(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (kindNames().contains(suffix) || rawSuffixes().contains(suffix)) return true;
    const QString mime = QMimeDatabase().mimeTypeForFile(path, QMimeDatabase::MatchExtension).name();
    return mime.startsWith(QLatin1String("image/")) && QImageReader::supportedMimeTypes().contains(mime.toUtf8());
}

QString kindName(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (rawSuffixes().contains(suffix)) return QObject::tr("Camera raw (%1)").arg(suffix.toUpper());
    return kindNames().value(suffix, suffix.toUpper());
}

QImage renderSvg(const QString &path, QSize size)
{
    GError *err = nullptr;
    RsvgHandle *h = rsvg_handle_new_from_file(QFile::encodeName(path).constData(), &err);
    if (!h) {
        if (err) g_error_free(err);
        return {};
    }
    rsvg_handle_set_dpi(h, 96);
    const QImage img = drawSvg(h, size.expandedTo(QSize(1, 1)));
    g_object_unref(h);
    return img;
}

Loaded load(const QString &path, int page, int maxSide)
{
    Loaded l;
    l.path = path;
    const QFileInfo fi(path);
    l.bytes = fi.size();
    if (!fi.isFile() || !fi.isReadable()) {
        l.error = QObject::tr("The picture isn't there any more, or can't be read.");
        return l;
    }
    const QString suffix = fi.suffix().toLower();
    if (rawSuffixes().contains(suffix)) {
        Loaded r = loadRaw(path, maxSide, maxSide < 0);
        r.path = path;
        r.bytes = l.bytes;
        return r;
    }
    if (suffix == QLatin1String("svg") || suffix == QLatin1String("svgz")) {
        Loaded s = loadSvg(path, maxSide);
        s.path = path;
        s.bytes = l.bytes;
        return s;
    }
    if (suffix == QLatin1String("png") || suffix == QLatin1String("apng")) {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly) && f.size() < 512LL * 1024 * 1024) {
            const QByteArray data = f.readAll();
            if (isApng(data)) {
                Loaded a = loadApng(data, maxSide);
                a.path = path;
                a.bytes = l.bytes;
                if (a.error.isEmpty()) return a;
            }
        }
    }

    // TGA: its own readers first, so no other reader guesses at it (readUnmarkedKind)
    if (const QImage img = readUnmarkedKind(path); !img.isNull()) {
        l.format = QStringLiteral("tga");
        l.kind = kindName(path);
        l.size = img.size();
        const bool huge = qint64(img.width()) * img.height() > kHugePixels;
        const int cap = maxSide > 0 ? maxSide : (maxSide == 0 && huge) ? kPreviewSide : 0;
        l.frames.append({forScreen(capped(img, cap)), 0});
        l.hasAlpha = l.frames.first().image.hasAlphaChannel();
        l.preview = l.frames.first().image.width() < l.size.width();
        return l;
    }

    QImageReader reader(path);
    // How many pictures are inside, asked first: some readers (TIFF) answer 1
    // once the first picture's size has been read
    const int count = reader.imageCount();
    reader.setAutoTransform(true);
    l.format = QString::fromLatin1(reader.format());
    l.kind = kindName(path);
    if (l.format == QLatin1String("heif") && suffix != QLatin1String("heic") && suffix != QLatin1String("heif")) l.kind = QStringLiteral("HEIF");
    QSize size = reader.size();
    if (reader.transformation() & QImageIOHandler::TransformationRotate90) size.transpose();
    l.size = size;
    const bool huge = size.isValid() && qint64(size.width()) * size.height() > kHugePixels;
    // maxSide < 0: all of it, however big (zoomed in past the preview)
    const int cap = maxSide > 0 ? maxSide : (maxSide == 0 && huge) ? kPreviewSide : 0;
    // Readers that can scale while decoding (JPEG, SVG in Qt, some plugins) save time and memory
    if (cap > 0 && size.isValid() && qMax(size.width(), size.height()) > cap && reader.supportsOption(QImageIOHandler::ScaledSize)) {
        QSize scaled = size.scaled(cap, cap, Qt::KeepAspectRatio);
        if (reader.transformation() & QImageIOHandler::TransformationRotate90) scaled.transpose();
        reader.setScaledSize(scaled);
    }
    l.animated = reader.supportsAnimation() && count != 1;
    if (!l.animated && count > 1) {
        l.pages = count;
        l.page = qBound(0, page, count - 1);
        if (l.page > 0 && !reader.jumpToImage(l.page)) l.page = 0;
    }
    if (l.animated) {
        l.loops = reader.loopCount();
        qint64 kept = 0;
        while (l.frames.size() < kMaxFrames) {
            QImage img = reader.read();
            if (img.isNull()) break;
            const int delay = reader.nextImageDelay();
            const QImage shown = forScreen(capped(img, cap));
            // Cut short past the budget too: frame count and size come from the file
            if (!l.frames.isEmpty() && kept + shown.sizeInBytes() > kMaxFrameBytes) break;
            kept += shown.sizeInBytes();
            l.frames.append({shown, delay > 0 ? delay : 100});
            if (!reader.canRead()) break;
        }
        l.animated = l.frames.size() > 1;
    } else {
        QImage img = reader.read();
        if (img.isNull()) {
            // The reader that couldn't read it may still have answered a size: the
            // picture's own is the one to show
            img = readWithOtherReaders(path, reader.format());
            if (!img.isNull()) l.size = img.size();
        }
        if (!img.isNull()) l.frames.append({forScreen(capped(img, cap)), 0});
    }
    if (l.frames.isEmpty()) {
        const QString why = reader.errorString();
        l.error = reader.error() == QImageReader::UnsupportedFormatError
                      ? QObject::tr("Zirah Pictures doesn't know this kind of file.")
                      : QObject::tr("This picture couldn't be read (%1).").arg(why);
        return l;
    }
    if (!l.size.isValid()) l.size = l.frames.first().image.size();
    l.hasAlpha = l.frames.first().image.hasAlphaChannel();
    l.preview = l.frames.first().image.width() < l.size.width();
    return l;
}

QImage thumbnail(const QString &path, int side)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (rawSuffixes().contains(suffix)) {
        LibRaw raw;
        if (raw.open_file(QFile::encodeName(path).constData()) == LIBRAW_SUCCESS && raw.unpack_thumb() == LIBRAW_SUCCESS) {
            int err = 0;
            libraw_processed_image_t *t = raw.dcraw_make_mem_thumb(&err);
            QImage img = fromLibRawImage(t);
            LibRaw::dcraw_clear_mem(t);
            if (!img.isNull()) return forScreen(capped(rotatedForFlip(img, raw.imgdata.sizes.flip), side));
        }
        const Loaded l = load(path, 0, side);
        return l.frames.isEmpty() ? QImage() : l.frames.first().image;
    }
    if (suffix == QLatin1String("svg") || suffix == QLatin1String("svgz")) {
        const Loaded l = loadSvg(path, side);
        return l.frames.isEmpty() ? QImage() : l.frames.first().image;
    }
    if (const QImage img = readUnmarkedKind(path); !img.isNull()) return forScreen(capped(img, side));
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QSize size = reader.size();
    if (size.isValid() && qMax(size.width(), size.height()) > side && reader.supportsOption(QImageIOHandler::ScaledSize)) {
        // Decode a little bigger, then scale smoothly
        QSize scaled = size.scaled(side * 2, side * 2, Qt::KeepAspectRatio);
        if (qMax(scaled.width(), scaled.height()) > qMax(size.width(), size.height())) scaled = size;
        if (reader.transformation() & QImageIOHandler::TransformationRotate90) scaled.transpose();
        reader.setScaledSize(scaled);
    }
    QImage img = reader.read();
    if (img.isNull()) img = readWithOtherReaders(path, reader.format());
    if (img.isNull()) return {};
    return forScreen(capped(img, side));
}
}
