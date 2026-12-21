#include "saving.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageWriter>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>

namespace shots
{
QString baseName(const QDateTime &when, const QString &kind)
{
    // Dots in the time, like the design: colons upset other systems' file names
    return kind + QLatin1Char(' ') + when.toString(QStringLiteral("yyyy-MM-dd")) + QStringLiteral(" at ")
         + when.toString(QStringLiteral("HH.mm.ss"));
}

QString extensionFor(const QString &format)
{
    if (format == QLatin1String("jpeg")) return QStringLiteral("jpg");
    if (format == QLatin1String("webp")) return QStringLiteral("webp");
    return QStringLiteral("png");
}

QString uniquePath(const QString &folder, const QString &base, const QString &ext)
{
    const QDir dir(folder);
    QString path = dir.filePath(base + '.' + ext);
    for (int n = 2; QFileInfo::exists(path) && n < 10000; ++n)
        path = dir.filePath(QStringLiteral("%1 (%2).%3").arg(base).arg(n).arg(ext));
    return path;
}

bool canWrite(const QString &format)
{
    return QImageWriter::supportedImageFormats().contains(format.toLatin1());
}

QString writeImage(const QImage &source, const QString &path, const QString &format)
{
    if (source.isNull()) return QCoreApplication::translate("shots", "There was no picture to save.");
    const QString fmt = canWrite(format) ? format : QStringLiteral("png");
    QImage image = source;
    if (fmt == QLatin1String("jpeg") && image.hasAlphaChannel()) {
        QImage flat(image.size(), QImage::Format_RGB32);
        flat.fill(Qt::white);
        QPainter p(&flat);
        p.drawImage(0, 0, image);
        p.end();
        image = flat;
    }
    // Screens and areas are opaque: without the unused alpha channel the PNG is smaller
    // (window pictures keep theirs, for the see-through shadow)
    if (image.format() == QImage::Format_ARGB32 || image.format() == QImage::Format_ARGB32_Premultiplied) {
        bool opaque = true;
        for (int y = 0; y < image.height() && opaque; ++y) {
            const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
            for (int x = 0; x < image.width(); ++x)
                if (qAlpha(line[x]) != 255) { opaque = false; break; }
        }
        if (opaque) image = image.convertToFormat(QImage::Format_RGB32);
    }
    // 3779.5 dots per metre is 96 dpi, Qt's idea of scale 1
    const qreal scale = source.devicePixelRatio() > 0 ? source.devicePixelRatio() : 1.0;
    image.setDotsPerMeterX(qRound(3779.5 * scale));
    image.setDotsPerMeterY(qRound(3779.5 * scale));

    if (!QDir().mkpath(QFileInfo(path).path()))
        return QCoreApplication::translate("shots", "Couldn’t make the folder %1.").arg(QFileInfo(path).path());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return QCoreApplication::translate("shots", "Couldn’t write in %1: %2").arg(QFileInfo(path).path(), file.errorString());
    QImageWriter writer(&file, fmt.toLatin1());
    if (fmt == QLatin1String("jpeg")) writer.setQuality(92);
    if (fmt == QLatin1String("webp")) writer.setQuality(92);
    // Qt 6's PNG compression ratio runs 0..100 (6 meant hardly any); quality 50 is zlib level 4
    if (fmt == QLatin1String("png")) writer.setQuality(50);
    if (!writer.write(image)) {
        file.cancelWriting();
        return QCoreApplication::translate("shots", "Couldn’t save the picture: %1").arg(writer.errorString());
    }
    if (!file.commit())
        return QCoreApplication::translate("shots", "Couldn’t save the picture: %1").arg(file.errorString());
    return QString();
}

QString privateFolder()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (base.isEmpty()) base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    const QString dir = base + QStringLiteral("/zirah-screenshot");
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    return dir;
}
}
