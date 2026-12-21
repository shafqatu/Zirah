#include "artcache.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QImageWriter>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

namespace Audio::ArtCache
{
QString folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/audio/art");
}

bool validKey(const QString &key)
{
    if (key.size() != 40) return false;
    for (const QChar c : key)
        if (!((c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f'))) return false;
    return true;
}

QString file(const QString &key, int size)
{
    if (!validKey(key)) return {};
    return folder() + QStringLiteral("/%1-%2.jpg").arg(key).arg(size <= 128 ? 128 : 512);
}

bool has(const QString &key) { return validKey(key) && QFile::exists(file(key, 512)) && QFile::exists(file(key, 128)); }

namespace
{
bool save(const QString &path, const QByteArray &bytes)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(bytes);
    return f.commit();
}

QByteArray jpeg(const QImage &img, int quality)
{
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    QImageWriter w(&buf, "jpeg");
    w.setQuality(quality);
    return w.write(img) ? bytes : QByteArray();
}
}

bool store(const QJsonObject &art)
{
    const QString key = art.value("key").toString();
    if (!validKey(key) || has(key)) return validKey(key);
    const QByteArray large = QByteArray::fromBase64(art.value("large").toString().toLatin1());
    const QByteArray small = QByteArray::fromBase64(art.value("small").toString().toLatin1());
    // Only JPEGs, as the scanner makes them
    if (!large.startsWith("\xFF\xD8\xFF") || !small.startsWith("\xFF\xD8\xFF")) return false;
    QDir().mkpath(folder());
    return save(file(key, 512), large) && save(file(key, 128), small);
}

QString storeImage(const QImage &image, const QByteArray &original)
{
    if (image.isNull()) return {};
    const QString key = QString::fromLatin1(QCryptographicHash::hash(original, QCryptographicHash::Sha1).toHex());
    if (has(key)) return key;
    QImage flat(image.size(), QImage::Format_RGB32);
    flat.fill(Qt::white);
    {
        QImage src = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < flat.height(); ++y) {
            const QRgb *s = reinterpret_cast<const QRgb *>(src.constScanLine(y));
            QRgb *d = reinterpret_cast<QRgb *>(flat.scanLine(y));
            for (int x = 0; x < flat.width(); ++x) {
                const int a = qAlpha(s[x]);
                d[x] = qRgb(qRed(s[x]) + 255 - a, qGreen(s[x]) + 255 - a, qBlue(s[x]) + 255 - a);
            }
        }
    }
    auto fit = [&flat](int size) {
        return flat.width() > size || flat.height() > size ? flat.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation) : flat;
    };
    QDir().mkpath(folder());
    if (!save(file(key, 512), jpeg(fit(512), 88)) || !save(file(key, 128), jpeg(fit(128), 85))) return {};
    return key;
}

QString url(const QString &key, int size)
{
    if (!validKey(key)) return {};
    return QStringLiteral("image://audioart/%1/%2").arg(key).arg(size <= 128 ? 128 : 512);
}

QString fileUrl(const QString &key)
{
    const QString f = file(key, 512);
    return !f.isEmpty() && QFile::exists(f) ? QUrl::fromLocalFile(f).toString() : QString();
}
}

namespace Audio
{
QImage ArtProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    // <key>/<size>[/r<n>]: r asks for a square with rounded corners, n thousandths of its side
    const QString key = id.section(u'/', 0, 0);
    int want = id.section(u'/', 1, 1).toInt();
    const QString round = id.section(u'/', 2, 2);
    const double corner = round.startsWith(u'r') ? round.mid(1).toDouble() / 1000.0 : 0;
    // A size asked for with one side 0 means "keep the shape": a square box
    QSize box(std::max(requestedSize.width(), 0), std::max(requestedSize.height(), 0));
    if (box.width() == 0) box.setWidth(box.height());
    if (box.height() == 0) box.setHeight(box.width());
    if (!box.isEmpty()) want = std::max(box.width(), box.height());
    QImage img(ArtCache::file(key, want > 128 ? 512 : 128));
    if (img.isNull() && want <= 128) img.load(ArtCache::file(key, 512));
    if (!img.isNull() && corner > 0) {
        // The middle square, scaled, inside rounded corners (no shader needed to draw it)
        const int side = std::min(img.width(), img.height());
        QImage square = img.copy((img.width() - side) / 2, (img.height() - side) / 2, side, side);
        const int out = !box.isEmpty() ? std::min(want, side) : side;
        if (out != side) square = square.scaled(out, out, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        QImage rounded(out, out, QImage::Format_ARGB32_Premultiplied);
        rounded.fill(Qt::transparent);
        QPainter p(&rounded);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath path;
        path.addRoundedRect(QRectF(0, 0, out, out), corner * out, corner * out);
        p.setClipPath(path);
        p.drawImage(0, 0, square);
        p.end();
        img = rounded;
    } else if (!img.isNull() && !box.isEmpty() && (img.width() > box.width() || img.height() > box.height())) {
        img = img.scaled(box, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (size) *size = img.size();
    return img;
}
}
