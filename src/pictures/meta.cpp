#include "meta.h"

#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QStringList>
#include <QTimeZone>
#include <cmath>
#include <exiv2/exiv2.hpp>
#include <mutex>

namespace Pictures
{
namespace
{
// Exiv2's XMP side must be set up once per process, before threads use it
void initExiv2()
{
    static std::once_flag once;
    std::call_once(once, [] {
        Exiv2::XmpParser::initialize();
        Exiv2::LogMsg::setLevel(Exiv2::LogMsg::mute);
    });
}

QString str(const std::string &s) { return QString::fromStdString(s).trimmed(); }

// A tag by name; end() when it's missing or Exiv2 doesn't know the name
// (an unknown name throws, which mustn't cut the rest of the details short)
Exiv2::ExifData::const_iterator find(const Exiv2::ExifData &exif, const char *key)
{
    try {
        return exif.findKey(Exiv2::ExifKey(key));
    } catch (const Exiv2::Error &) {
        return exif.end();
    }
}

// A rational as a number (0 when the tag is missing)
double number(const Exiv2::ExifData &exif, const char *key, bool *found = nullptr)
{
    const auto it = find(exif, key);
    if (found) *found = it != exif.end() && it->count() > 0;
    if (it == exif.end() || it->count() == 0) return 0;
    const Exiv2::Rational r = it->toRational(0);
    return r.second ? double(r.first) / r.second : double(it->toInt64(0));
}

QString text(const Exiv2::ExifData &exif, const char *key)
{
    const auto it = find(exif, key);
    return it == exif.end() ? QString() : str(it->toString());
}

// A GPS coordinate: three rationals (degrees, minutes, seconds) and N/S or E/W
bool coordinate(const Exiv2::ExifData &exif, const char *valueKey, const char *refKey, double &out)
{
    const auto it = find(exif, valueKey);
    if (it == exif.end() || it->count() < 3) return false;
    double parts[3];
    for (int i = 0; i < 3; ++i) {
        const Exiv2::Rational r = it->toRational(i);
        if (r.second == 0) return false;
        parts[i] = double(r.first) / r.second;
    }
    out = parts[0] + parts[1] / 60.0 + parts[2] / 3600.0;
    const QString ref = text(exif, refKey).toUpper();
    if (ref.startsWith('S') || ref.startsWith('W')) out = -out;
    return std::isfinite(out);
}

QString shutterText(double seconds)
{
    if (seconds <= 0) return {};
    if (seconds >= 1) return QString::number(seconds, 'g', 3);
    return QStringLiteral("1/%1").arg(qRound(1.0 / seconds));
}

QString tidyCamera(QString make, QString model)
{
    make = make.simplified();
    model = model.simplified();
    // Many cameras repeat the maker in the model ("Canon" "Canon EOS R6")
    if (!make.isEmpty() && model.startsWith(make, Qt::CaseInsensitive)) return model;
    const QString firstWord = make.section(' ', 0, 0);
    if (!firstWord.isEmpty() && model.startsWith(firstWord, Qt::CaseInsensitive)) return model;
    return (make + ' ' + model).simplified();
}

// The colour profile's own name, from the ICC 'desc' tag (v2 'desc' or v4 'mluc')
QString iccName(const Exiv2::DataBuf &icc)
{
    if (icc.size() < 132) return {};
    const auto *p = icc.c_data();
    auto be32 = [&](size_t o) -> quint32 { return o + 4 <= icc.size() ? (quint32(p[o]) << 24) | (quint32(p[o + 1]) << 16) | (quint32(p[o + 2]) << 8) | quint32(p[o + 3]) : 0; };
    const quint32 tags = be32(128);
    for (quint32 i = 0; i < tags && i < 100; ++i) {
        const size_t e = 132 + i * 12;
        if (be32(e) != 0x64657363) continue;   // 'desc'
        const size_t off = be32(e + 4), len = be32(e + 8);
        if (off + len > icc.size() || len < 12) return {};
        const quint32 type = be32(off);
        if (type == 0x64657363) {               // textDescriptionType: ASCII
            const quint32 n = be32(off + 8);
            if (off + 12 + n > icc.size()) return {};
            return QString::fromLatin1(reinterpret_cast<const char *>(p + off + 12), int(n)).remove(QChar(0)).trimmed();
        }
        if (type == 0x6D6C7563) {               // multiLocalizedUnicodeType: UTF-16BE, first record
            const quint32 recLen = be32(off + 20), recOff = be32(off + 24);
            if (off + recOff + recLen > icc.size()) return {};
            QString s;
            for (quint32 k = 0; k + 1 < recLen; k += 2) s += QChar(ushort((p[off + recOff + k] << 8) | p[off + recOff + k + 1]));
            return s.remove(QChar(0)).trimmed();
        }
    }
    return {};
}

std::unique_ptr<Exiv2::Image> openImage(const QString &path, QString *error)
{
    initExiv2();
    try {
        auto img = Exiv2::ImageFactory::open(QFile::encodeName(path).toStdString());
        if (!img) { if (error) *error = QObject::tr("This kind of picture has no details Zirah can read."); return nullptr; }
        img->readMetadata();
        return img;
    } catch (const Exiv2::Error &e) {
        if (error) *error = QString::fromUtf8(e.what());
        return nullptr;
    }
}

// The GPS tags (EXIF Exif.GPSInfo.*) and the XMP ones (exif:GPS*)
void dropLocation(Exiv2::Image &img)
{
    Exiv2::ExifData &exif = img.exifData();
    for (auto it = exif.begin(); it != exif.end();) {
        if (it->groupName() == "GPSInfo" || it->key() == "Exif.Image.GPSTag") it = exif.erase(it);
        else ++it;
    }
    Exiv2::XmpData &xmp = img.xmpData();
    for (auto it = xmp.begin(); it != xmp.end();) {
        const std::string k = it->key();
        if (k.rfind("Xmp.exif.GPS", 0) == 0 || k.rfind("Xmp.photoshop.City", 0) == 0 || k.rfind("Xmp.photoshop.State", 0) == 0
            || k.rfind("Xmp.photoshop.Country", 0) == 0 || k.rfind("Xmp.iptc.Location", 0) == 0 || k.rfind("Xmp.iptcExt.Location", 0) == 0)
            it = xmp.erase(it);
        else ++it;
    }
    Exiv2::IptcData &iptc = img.iptcData();
    for (auto it = iptc.begin(); it != iptc.end();) {
        const std::string k = it->key();
        if (k == "Iptc.Application2.City" || k == "Iptc.Application2.ProvinceState" || k == "Iptc.Application2.CountryName"
            || k == "Iptc.Application2.CountryCode" || k == "Iptc.Application2.SubLocation")
            it = iptc.erase(it);
        else ++it;
    }
}

// Writing changes into `path` itself, or into a copy first. Exiv2 rewrites the
// file's metadata blocks; the compressed pixels are copied as they are.
QString writeWith(const QString &path, const QString &copyPath, const std::function<void(Exiv2::Image &)> &change)
{
    QString target = path;
    if (!copyPath.isEmpty() && copyPath != path) {
        QFile::remove(copyPath);
        if (!QFile::copy(path, copyPath)) return QObject::tr("Couldn't make the copy “%1”.").arg(QFileInfo(copyPath).fileName());
        target = copyPath;
    }
    QString err;
    auto img = openImage(target, &err);
    if (!img) return err.isEmpty() ? QObject::tr("Couldn't read the picture's details.") : err;
    try {
        change(*img);
        img->writeMetadata();
    } catch (const Exiv2::Error &e) {
        if (target != path) QFile::remove(target);
        return QObject::tr("Couldn't change the details: %1").arg(QString::fromUtf8(e.what()));
    }
    return {};
}
}

Details readDetails(const QString &path)
{
    Details d;
    auto img = openImage(path, nullptr);
    if (!img) return d;
    d.ok = true;
    try {
        const Exiv2::ExifData &exif = img->exifData();
        QString when = text(exif, "Exif.Photo.DateTimeOriginal");
        if (when.isEmpty()) when = text(exif, "Exif.Image.DateTime");
        if (!when.isEmpty()) {
            d.taken = QDateTime::fromString(when.left(19), QStringLiteral("yyyy:MM:dd HH:mm:ss"));
            // The camera's own time, not moved to this computer's zone
            if (d.taken.isValid()) d.taken.setTimeZone(QTimeZone::LocalTime);
        }
        d.camera = tidyCamera(text(exif, "Exif.Image.Make"), text(exif, "Exif.Image.Model"));
        d.lens = text(exif, "Exif.Photo.LensModel");
        bool f = false;
        const double fnum = number(exif, "Exif.Photo.FNumber", &f);
        if (f && fnum > 0) d.aperture = QStringLiteral("f/%1").arg(QString::number(fnum, 'g', 2));
        d.shutter = shutterText(number(exif, "Exif.Photo.ExposureTime"));
        const QString iso = text(exif, "Exif.Photo.ISOSpeedRatings");
        d.iso = iso;
        const double bias = number(exif, "Exif.Photo.ExposureBiasValue", &f);
        if (f && std::abs(bias) > 0.01) d.exposureBias = (bias > 0 ? QStringLiteral("+") : QString()) + QString::number(bias, 'f', 1);
        double focal = number(exif, "Exif.Photo.FocalLengthIn35mmFilm", &f);
        if (!f || focal <= 0) focal = number(exif, "Exif.Photo.FocalLength");
        if (focal > 0) d.focal = QStringLiteral("%1 mm").arg(qRound(focal));
        double lat = 0, lon = 0;
        if (coordinate(exif, "Exif.GPSInfo.GPSLatitude", "Exif.GPSInfo.GPSLatitudeRef", lat)
            && coordinate(exif, "Exif.GPSInfo.GPSLongitude", "Exif.GPSInfo.GPSLongitudeRef", lon)
            && !(lat == 0 && lon == 0)) {
            d.hasLocation = true;
            d.latitude = lat;
            d.longitude = lon;
            d.altitude = number(exif, "Exif.GPSInfo.GPSAltitude");
        }
        const auto o = find(exif, "Exif.Image.Orientation");
        if (o != exif.end() && o->count() > 0) d.orientation = int(o->toInt64(0));
        if (img->iccProfileDefined()) d.colourProfile = iccName(img->iccProfile());
        else if (text(exif, "Exif.Photo.ColorSpace") == QLatin1String("1")) d.colourProfile = QStringLiteral("sRGB");

        // Everything, for "All details": readable names, values shortened
        for (const auto &x : exif) {
            if (x.typeId() == Exiv2::undefined && x.size() > 64) continue;    // maker notes and blobs
            QString v = str(x.print(&exif));
            if (v.size() > 120) v = v.left(117) + QStringLiteral("…");
            d.all.append(QVariantMap{{"group", str(x.groupName())}, {"name", str(x.tagLabel()).isEmpty() ? str(x.tagName()) : str(x.tagLabel())}, {"value", v}});
        }
        for (const auto &x : img->xmpData()) {
            QString v = str(x.toString());
            if (v.size() > 120) v = v.left(117) + QStringLiteral("…");
            d.all.append(QVariantMap{{"group", QStringLiteral("XMP")}, {"name", str(x.tagName())}, {"value", v}});
        }
        for (const auto &x : img->iptcData())
            d.all.append(QVariantMap{{"group", QStringLiteral("IPTC")}, {"name", str(x.tagName())}, {"value", str(x.toString()).left(120)}});
        d.count = int(d.all.size());
    } catch (const Exiv2::Error &) {
        // Damaged details: what was read is shown
    }
    return d;
}

bool canEditInPlace(const QString &path)
{
    // Exiv2 rewrites these without touching the picture data (HEIF/AVIF/JPEG XL/raw are read-only in 0.28)
    static const QStringList kinds{"image/jpeg", "image/png", "image/webp", "image/tiff", "image/x-portable-anymap"};
    const QString mime = QMimeDatabase().mimeTypeForFile(path).name();
    return kinds.contains(mime) || mime == QLatin1String("image/x-adobe-dng");
}

QString removeLocation(const QString &path, const QString &copyPath)
{
    if (copyPath.isEmpty() && !canEditInPlace(path)) return QObject::tr("This kind of picture can't be changed in place; save a copy instead.");
    return writeWith(path, copyPath, [](Exiv2::Image &img) { dropLocation(img); });
}

QString removeAllDetails(const QString &path, const QString &copyPath)
{
    if (copyPath.isEmpty() && !canEditInPlace(path)) return QObject::tr("This kind of picture can't be changed in place; save a copy instead.");
    return writeWith(path, copyPath, [](Exiv2::Image &img) {
        // The orientation stays, or the picture would turn on its side
        const auto &exif = img.exifData();
        const auto o = exif.findKey(Exiv2::ExifKey("Exif.Image.Orientation"));
        const long orientation = o != exif.end() && o->count() > 0 ? long(o->toInt64(0)) : 1;
        img.clearExifData();
        img.clearXmpData();
        img.clearIptcData();
        img.clearComment();
        if (orientation != 1) img.exifData()["Exif.Image.Orientation"] = uint16_t(orientation);
    });
}

QString copyDetails(const QString &from, const QString &to, bool keepDetails, bool keepLocation)
{
    if (from.isEmpty() || !keepDetails) return {};
    auto src = openImage(from, nullptr);
    if (!src) return {};
    QString err;
    auto dst = openImage(to, &err);
    if (!dst) return {};      // a kind Exiv2 can't write (GIF, BMP, ICO, AVIF …): nothing to carry
    try {
        dst->setExifData(src->exifData());
        dst->setXmpData(src->xmpData());
        dst->setIptcData(src->iptcData());
        if (!keepLocation) dropLocation(*dst);
        Exiv2::ExifData &exif = dst->exifData();
        exif["Exif.Image.Orientation"] = uint16_t(1);
        // The camera's small preview shows the old picture: drop it
        Exiv2::ExifThumb thumb(exif);
        thumb.erase();
        for (const char *k : {"Exif.Photo.PixelXDimension", "Exif.Photo.PixelYDimension"}) {
            const auto it = exif.findKey(Exiv2::ExifKey(k));
            if (it != exif.end()) exif.erase(it);
        }
        dst->writeMetadata();
    } catch (const Exiv2::Error &e) {
        return QObject::tr("The picture was saved, but its details couldn't be copied: %1").arg(QString::fromUtf8(e.what()));
    }
    return {};
}
}
