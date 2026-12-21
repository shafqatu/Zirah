#include "ora.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QSaveFile>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QtCore/private/qzipreader_p.h>
#include <QtCore/private/qzipwriter_p.h>
#include <algorithm>

namespace Paint
{
namespace
{
QString tr(const char *text) { return QCoreApplication::translate("Paint::Files", text); }

QByteArray pngBytes(const QImage &img)
{
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    QImageWriter w(&buf, "png");
    w.write(img.convertToFormat(QImage::Format_ARGB32));
    return bytes;
}

QRect paintedBounds(const QImage &img)
{
    int x0 = img.width(), y0 = img.height(), x1 = -1, y1 = -1;
    for (int y = 0; y < img.height(); ++y) {
        const QRgb *s = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            if (!qAlpha(s[x])) continue;
            x0 = std::min(x0, x); x1 = std::max(x1, x);
            y0 = std::min(y0, y); y1 = std::max(y1, y);
        }
    }
    return x1 < 0 ? QRect() : QRect(QPoint(x0, y0), QPoint(x1, y1));
}

bool sizeOk(QSize s) { return s.width() > 0 && s.height() > 0 && s.width() <= kMaxSide && s.height() <= kMaxSide && qint64(s.width()) * s.height() <= kMaxPixels; }

// An entry's name as QZipReader lists it (leading dots and slashes, trailing slashes gone)
QString zipName(QString n)
{
    while (n.startsWith(u'.') || n.startsWith(u'/')) n.remove(0, 1);
    while (n.endsWith(u'/')) n.chop(1);
    return n;
}

// Every layer is a whole picture in memory: past these a file is refused, not opened
constexpr int kMaxLayers = 200;
constexpr qint64 kMaxLayerPixels = 8 * kMaxPixels;   // all layers together (about 2 GB)
}

bool Ora::write(const QString &path, const Picture &picture, const QImage &merged, QString *error)
{
    // The zip is made in memory (QZipWriter closes its device, which a
    // QSaveFile refuses), then written in one go
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    {
        QZipWriter zip(&buffer);
        // The spec: `mimetype` first, stored as it is, so a reader can tell the
        // kind of file from its first bytes
        zip.setCompressionPolicy(QZipWriter::NeverCompress);
        zip.addFile(QStringLiteral("mimetype"), QByteArrayLiteral("image/openraster"));
        zip.setCompressionPolicy(QZipWriter::AutoCompress);

        QByteArray xml;
        QXmlStreamWriter x(&xml);
        x.setAutoFormatting(true);
        x.writeStartDocument();
        x.writeStartElement(QStringLiteral("image"));
        x.writeAttribute(QStringLiteral("version"), QStringLiteral("0.0.6"));
        x.writeAttribute(QStringLiteral("w"), QString::number(picture.size.width()));
        x.writeAttribute(QStringLiteral("h"), QString::number(picture.size.height()));
        x.writeAttribute(QStringLiteral("xres"), QStringLiteral("72"));
        x.writeAttribute(QStringLiteral("yres"), QStringLiteral("72"));
        x.writeStartElement(QStringLiteral("stack"));
        // Top first; each layer kept as only its painted part, placed by x and y
        for (int i = picture.layers.size() - 1; i >= 0; --i) {
            const Layer &l = picture.layers[i];
            QRect r = paintedBounds(l.image);
            if (r.isEmpty()) r = QRect(0, 0, 1, 1);
            const QString src = QStringLiteral("data/layer%1.png").arg(i);
            zip.addFile(src, pngBytes(l.image.copy(r)));
            x.writeStartElement(QStringLiteral("layer"));
            x.writeAttribute(QStringLiteral("name"), l.name);
            x.writeAttribute(QStringLiteral("src"), src);
            x.writeAttribute(QStringLiteral("x"), QString::number(r.x()));
            x.writeAttribute(QStringLiteral("y"), QString::number(r.y()));
            x.writeAttribute(QStringLiteral("opacity"), QString::number(l.opacity, 'f', 3));
            x.writeAttribute(QStringLiteral("visibility"), l.visible ? QStringLiteral("visible") : QStringLiteral("hidden"));
            x.writeAttribute(QStringLiteral("composite-op"), blendOraOp(l.blend));
            if (l.locked) x.writeAttribute(QStringLiteral("edit-locked"), QStringLiteral("true"));
            if (i == picture.current) x.writeAttribute(QStringLiteral("selected"), QStringLiteral("true"));
            x.writeEndElement();
        }
        x.writeEndElement();
        x.writeEndElement();
        x.writeEndDocument();
        zip.addFile(QStringLiteral("stack.xml"), xml);
        zip.addFile(QStringLiteral("mergedimage.png"), pngBytes(merged));
        const QImage thumb = merged.width() > 256 || merged.height() > 256
                                 ? merged.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation) : merged;
        zip.addFile(QStringLiteral("Thumbnails/thumbnail.png"), pngBytes(thumb));
        if (!picture.extra.isEmpty())
            zip.addFile(QStringLiteral("zirah/paint.json"), QJsonDocument(QJsonObject::fromVariantMap(picture.extra)).toJson(QJsonDocument::Compact));
        zip.close();
        if (zip.status() != QZipWriter::NoError) {
            if (error) *error = tr("The file couldn't be written.");
            return false;
        }
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        if (error) *error = file.errorString();
        return false;
    }
    return true;
}

bool Ora::read(const QString &path, Picture *out, QString *error)
{
    QZipReader zip(path);
    if (!zip.isReadable() || zip.status() != QZipReader::NoError) {
        if (error) *error = tr("This isn't a picture Paint can read.");
        return false;
    }
    // QZipReader makes room for an entry's stated size before unpacking it, and that size
    // comes from the file: an entry stating more than its part could need isn't read
    const QList<QZipReader::FileInfo> entries = zip.fileInfoList();
    auto entry = [&](const QString &name, qint64 cap) {
        const QString want = zipName(name);
        qint64 stated = -1;
        for (const QZipReader::FileInfo &fi : entries)
            if (fi.filePath == want) stated = std::max<qint64>(stated, fi.size);   // the biggest of same-named ones
        return stated >= 0 && stated <= cap ? zip.fileData(name) : QByteArray();
    };
    const QByteArray mime = entry(QStringLiteral("mimetype"), 1024).trimmed();
    const QByteArray stack = entry(QStringLiteral("stack.xml"), 16 * 1024 * 1024);
    if ((!mime.isEmpty() && mime != "image/openraster") || stack.isEmpty()) {
        if (error) *error = tr("This isn't an OpenRaster picture.");
        return false;
    }
    QXmlStreamReader x(stack);
    QSize size;
    struct Group { int x = 0, y = 0; qreal opacity = 1; bool visible = true; };
    QList<Group> groups;
    QList<Layer> topFirst;
    int selected = -1;
    while (!x.atEnd()) {
        x.readNext();
        if (x.isStartElement()) {
            const auto a = x.attributes();
            const QStringView name = x.name();
            if (name == QLatin1String("image")) {
                size = QSize(a.value(QStringLiteral("w")).toInt(), a.value(QStringLiteral("h")).toInt());
                if (!sizeOk(size)) {
                    if (error) *error = tr("This picture is too large to open.");
                    return false;
                }
                groups = {Group{}};
            } else if (name == QLatin1String("stack") || name == QLatin1String("layer")) {
                if (groups.isEmpty()) continue;
                const Group parent = groups.last();
                Group g;
                g.x = parent.x + a.value(QStringLiteral("x")).toInt();
                g.y = parent.y + a.value(QStringLiteral("y")).toInt();
                g.opacity = parent.opacity * (a.hasAttribute(QStringLiteral("opacity")) ? std::clamp(a.value(QStringLiteral("opacity")).toDouble(), 0.0, 1.0) : 1.0);
                g.visible = parent.visible && a.value(QStringLiteral("visibility")) != QLatin1String("hidden");
                if (name == QLatin1String("stack")) {
                    // Groups have no layer of their own in Paint: their layers come out flat
                    groups << g;
                    continue;
                }
                // The layer count comes from the file, and each layer is the whole picture's size
                if (topFirst.size() >= kMaxLayers || qint64(topFirst.size() + 1) * size.width() * size.height() > kMaxLayerPixels) {
                    if (error) *error = tr("This picture is too large to open.");
                    return false;
                }
                Layer l;
                l.name = a.value(QStringLiteral("name")).toString();
                l.opacity = g.opacity;
                l.visible = g.visible;
                l.blend = blendFromOraOp(a.value(QStringLiteral("composite-op")).toString());
                l.locked = a.value(QStringLiteral("edit-locked")) == QLatin1String("true");
                if (a.value(QStringLiteral("selected")) == QLatin1String("true")) selected = topFirst.size();
                QImage img(size, QImage::Format_ARGB32_Premultiplied);
                img.fill(Qt::transparent);
                // A layer's PNG: no bigger than Paint's largest picture could need, and its
                // stated size checked before it's decoded
                QByteArray data = entry(a.value(QStringLiteral("src")).toString(), 4 * kMaxPixels + 64 * 1024 * 1024);
                QBuffer dataBuf(&data);
                dataBuf.open(QIODevice::ReadOnly);
                QImageReader partReader(&dataBuf);
                QImage part;
                if (!data.isEmpty() && sizeOk(partReader.size()) && partReader.read(&part)) {
                    QPainter p(&img);
                    p.setCompositionMode(QPainter::CompositionMode_Source);
                    p.drawImage(g.x, g.y, part.convertToFormat(QImage::Format_ARGB32_Premultiplied));
                }
                l.image = img;
                topFirst << l;
            }
        } else if (x.isEndElement() && x.name() == QLatin1String("stack")) {
            if (groups.size() > 1) groups.removeLast();
        }
    }
    if (x.hasError() || !size.isValid() || topFirst.isEmpty()) {
        if (error) *error = tr("This OpenRaster picture is damaged.");
        return false;
    }
    out->size = size;
    out->layers.clear();
    for (int i = topFirst.size() - 1; i >= 0; --i) out->layers << topFirst[i];
    out->current = selected >= 0 ? int(topFirst.size()) - 1 - selected : int(out->layers.size()) - 1;
    out->extra = QJsonDocument::fromJson(entry(QStringLiteral("zirah/paint.json"), 256 * 1024)).object().toVariantMap();
    return true;
}

QString fileKindOf(const QString &path)
{
    const QString s = QFileInfo(path).suffix().toLower();
    if (s == QLatin1String("ora")) return QStringLiteral("ora");
    if (s == QLatin1String("png")) return QStringLiteral("png");
    if (s == QLatin1String("jpg") || s == QLatin1String("jpeg")) return QStringLiteral("jpeg");
    if (s == QLatin1String("webp")) return QStringLiteral("webp");
    return {};
}

QString suffixFor(const QString &kind)
{
    if (kind == QLatin1String("png")) return QStringLiteral("png");
    if (kind == QLatin1String("jpeg")) return QStringLiteral("jpg");
    if (kind == QLatin1String("webp")) return QStringLiteral("webp");
    return QStringLiteral("ora");
}

bool canWrite(const QString &kind)
{
    if (kind == QLatin1String("ora")) return true;
    return QImageWriter::supportedImageFormats().contains(kind.toLatin1());
}

bool readFlat(const QString &path, const QString &layerName, Picture *out, QString *error)
{
    QImageReader r(path);
    r.setAutoTransform(true);   // photos stand the right way up
    const QSize s = r.size();
    if (s.isValid() && !sizeOk(s)) {
        if (error) *error = tr("This picture is too large to open.");
        return false;
    }
    const QImage img = r.read();
    if (img.isNull()) {
        if (error) *error = r.error() == QImageReader::UnsupportedFormatError ? tr("Paint can't open this kind of picture.") : tr("This picture couldn't be read.");
        return false;
    }
    if (!sizeOk(img.size())) {
        if (error) *error = tr("This picture is too large to open.");
        return false;
    }
    Layer l;
    l.name = layerName;
    l.image = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    out->size = img.size();
    out->layers = {l};
    out->current = 0;
    out->extra.clear();
    return true;
}

bool writeFlat(const QString &path, const QString &kind, const QImage &merged, QString *error)
{
    QImage img = merged;
    if (kind == QLatin1String("jpeg")) {
        // JPEG has no see-through parts: they become white, as on paper
        QImage white(merged.size(), QImage::Format_RGB32);
        white.fill(Qt::white);
        QPainter p(&white);
        p.drawImage(0, 0, merged);
        p.end();
        img = white;
    } else {
        img = merged.convertToFormat(QImage::Format_ARGB32);
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) *error = file.errorString();
        return false;
    }
    QImageWriter w(&file, kind == QLatin1String("jpeg") ? "jpeg" : kind.toLatin1());
    if (kind != QLatin1String("png")) w.setQuality(92);
    if (!w.write(img)) {
        if (error) *error = w.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        if (error) *error = file.errorString();
        return false;
    }
    return true;
}
}
