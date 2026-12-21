#include "selftest.h"
#include "codes.h"
#include "filmer.h"
#include "shots.h"

extern "C" {
#include <libavformat/avformat.h>
}

#include <ZXing/ReadBarcode.h>
#include <exiv2/exiv2.hpp>
#include <qrencode.h>

#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QImageWriter>
#include <QJsonDocument>
#include <QJsonValue>
#include <QPainter>
#include <QThread>

#include <cmath>
#include <cstdio>

namespace Cam
{
namespace
{
int g_fail = 0, g_pass = 0;

void check(bool ok, const QString &what)
{
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.toUtf8().constData());
    (ok ? g_pass : g_fail)++;
}

QImage qrPicture(const QString &text, int scale = 8)
{
    QRcode *code = QRcode_encodeString(text.toUtf8().constData(), 0, QR_ECLEVEL_M, QR_MODE_8, 1);
    if (!code) return {};
    const int n = code->width, quiet = 4, side = (n + 2 * quiet) * scale;
    QImage img(side * 2, side + 200, QImage::Format_RGB32);
    img.fill(QColor("#D9C6A8"));   // a wall
    QPainter p(&img);
    p.fillRect(QRect(side / 2, 100, side, side), Qt::white);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            if (code->data[y * n + x] & 1) p.fillRect(side / 2 + (x + quiet) * scale, 100 + (y + quiet) * scale, scale, scale, Qt::black);
    p.end();
    QRcode_free(code);
    return img;
}

QString readCode(const QImage &picture)
{
    QImage gray = picture.convertToFormat(QImage::Format_Grayscale8);
    const ZXing::ImageView view(gray.constBits(), gray.width(), gray.height(), ZXing::ImageFormat::Lum, int(gray.bytesPerLine()));
    ZXing::ReaderOptions o;
    o.setTryHarder(true);
    o.setTextMode(ZXing::TextMode::Plain);
    for (const auto &r : ZXing::ReadBarcodes(view, o))
        if (r.isValid()) return QString::fromStdString(r.text());
    return {};
}

// A made-up camera picture: a gradient with a moving square
QImage madeUpPicture(int n, int w, int h)
{
    QImage img(w, h, QImage::Format_RGB32);
    QPainter p(&img);
    QLinearGradient g(0, 0, w, h);
    g.setColorAt(0, QColor("#F1E6D4"));
    g.setColorAt(1, QColor("#2F6FB0"));
    p.fillRect(img.rect(), g);
    p.fillRect(QRect((n * 12) % (w - 80), h / 3, 80, 80), QColor("#C2410C"));
    return img;
}

struct Probe
{
    QString video, audio;
    double seconds = 0;
    int width = 0, height = 0;
};

Probe probe(const QString &path)
{
    Probe out;
    AVFormatContext *fmt = nullptr;
    if (avformat_open_input(&fmt, path.toLocal8Bit().constData(), nullptr, nullptr) != 0) return out;
    avformat_find_stream_info(fmt, nullptr);
    out.seconds = fmt->duration > 0 ? double(fmt->duration) / AV_TIME_BASE : 0;
    for (unsigned i = 0; i < fmt->nb_streams; ++i) {
        const AVCodecParameters *c = fmt->streams[i]->codecpar;
        if (c->codec_type == AVMEDIA_TYPE_VIDEO) {
            out.video = QString::fromLatin1(avcodec_get_name(c->codec_id));
            out.width = c->width;
            out.height = c->height;
        } else if (c->codec_type == AVMEDIA_TYPE_AUDIO) {
            out.audio = QString::fromLatin1(avcodec_get_name(c->codec_id));
        }
    }
    avformat_close_input(&fmt);
    return out;
}

bool film(const QString &path, const QString &codec, int frames, int fps)
{
    Filmer f;
    FilmSettings s;
    s.path = path;
    s.codec = codec;
    s.maxHeight = 720;
    s.sound = true;
    QString error;
    if (!f.start(s, &error)) {
        std::printf("  (%s)\n", error.toUtf8().constData());
        return false;
    }
    std::vector<float> tone(size_t(48000 / fps) * 2);
    for (int n = 0; n < frames; ++n) {
        f.addPicture(madeUpPicture(n, 1280, 720), qint64(n) * 1000000 / fps);
        for (size_t i = 0; i < tone.size() / 2; ++i) {
            const float v = 0.2f * std::sin(2.0f * 3.14159f * 440.0f * float(size_t(n) * tone.size() / 2 + i) / 48000.0f);
            tone[2 * i] = tone[2 * i + 1] = v;
        }
        f.addSound(tone.data(), int(tone.size() / 2));
        // As a camera would: one picture each 1/fps (shorter, the test needn't wait)
        QThread::msleep(5);
    }
    return f.stop(&error) > 0 || (std::printf("  (%s)\n", error.toUtf8().constData()), false);
}
}

int runSelfTest(const QString &folder)
{
    QDir().mkpath(folder);
    qputenv("ZIRAH_CAMERA_PICTURES", (folder + "/Pictures/Camera").toLocal8Bit());
    qputenv("ZIRAH_CAMERA_VIDEOS", (folder + "/Videos/Camera").toLocal8Bit());
    qputenv("ZIRAH_CAMERA_CACHE", (folder + "/cache").toLocal8Bit());

    // ---- what codes hold
    QVariantMap c = Codes::describe(QStringLiteral("WIFI:S:Cafe Example;T:WPA;P:p\\;ss;;"));
    check(c.value("kind") == "wifi" && c.value("ssid") == "Cafe Example" && !c.value("open").toBool(), "Wi-Fi code: network and security");
    check(!QJsonValue::fromVariant(c).toString().contains("p;ss") && !c.value("lines").toList().isEmpty()
              && !QString::fromUtf8(QJsonDocument::fromVariant(c.value("lines")).toJson()).contains("p;ss"),
          "Wi-Fi code: the password isn't among what's shown");
    c = Codes::describe(QStringLiteral("WIFI:T:nopass;S:Open Cafe;;"));
    check(c.value("open").toBool(), "Wi-Fi code without a password: open");
    c = Codes::describe(QStringLiteral("https://menu.example.com/table/12?lang=en"));
    check(c.value("kind") == "url" && c.value("host") == "menu.example.com" && c.value("ok").toBool(), "web address: host, all checks fine");
    c = Codes::describe(QStringLiteral("http://shop.example.net"));
    check(c.value("kind") == "url" && !c.value("encrypted").toBool(), "plain http: not encrypted");
    c = Codes::describe(QStringLiteral("https://exаmple.com/login"));   // Cyrillic а
    check(c.value("lookAlike").toBool() && c.value("host").toString().startsWith("xn--") && c.value("spelled").toString().contains("U+0430"),
          "look-alike letters: shown as xn-- and spelled out");
    c = Codes::describe(QStringLiteral("https://bit.ly/3abcde"));
    check(c.value("shortLink").toBool() && !c.value("ok").toBool(), "short link: flagged");
    c = Codes::describe(QStringLiteral("MECARD:N:Lee,Sam;TEL:+15550142;EMAIL:sam.lee@example.com;ORG:Northwind;;"));
    check(c.value("kind") == "contact" && c.value("name") == "Sam Lee" && c.value("vcard").toString().contains("TEL:+15550142"), "MECARD: a vCard for Contacts");
    c = Codes::describe(QStringLiteral("BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Alex Rivera\r\nTEL;TYPE=cell:+1 555 0100\r\nEND:VCARD"));
    check(c.value("kind") == "contact" && c.value("name") == "Alex Rivera" && c.value("initials") == "AR", "vCard: name and initials");
    c = Codes::describe(QStringLiteral("BEGIN:VEVENT\nSUMMARY:Standup\nDTSTART:20261207T093000\nLOCATION:Room 4\nEND:VEVENT"));
    check(c.value("kind") == "event" && c.value("title") == "Standup" && c.value("ics").toString().startsWith("BEGIN:VCALENDAR"), "event: wrapped for Calendar");
    c = Codes::describe(QStringLiteral("geo:48.8584,2.2945"));
    check(c.value("kind") == "place" && c.value("map").toString().startsWith("https://www.openstreetmap.org/"), "place: a map address");
    c = Codes::describe(QStringLiteral("otpauth://totp/Example:alex@example.com?secret=JBSWY3DPEHPK3PXP&issuer=Example"));
    check(c.value("kind") == "secret" && c.value("private").toBool() && !QJsonDocument::fromVariant(c.value("lines")).toJson().contains("JBSWY3"),
          "sign-in secret: private, secret not shown");
    c = Codes::describe(QStringLiteral("4006381333931"), QStringLiteral("EAN-13"));
    check(c.value("kind") == "barcode", "EAN-13: a barcode");
    c = Codes::describe(QStringLiteral("Locker 14 · code 4471 · back by 18:00"));
    check(c.value("kind") == "text", "plain text");
    c = Codes::describe(QStringLiteral("tel:+15550142"));
    check(c.value("kind") == "phone", "tel: a phone number");
    c = Codes::describe(QStringLiteral("mailto:sam.lee@example.com?subject=Hi"));
    check(c.value("kind") == "email" && c.value("mailto").toString().startsWith("mailto:sam.lee@example.com"), "mailto: an address");

    // ---- reading codes from pictures
    for (const QString &t : {QStringLiteral("WIFI:S:Cafe Example;T:WPA;P:made-up;;"), QStringLiteral("https://menu.example.com/t/12"),
                             QStringLiteral("BEGIN:VCARD\nVERSION:3.0\nFN:Sam Lee\nEND:VCARD")}) {
        const QImage img = qrPicture(t);
        img.save(folder + "/code.png");
        check(readCode(img) == t, QStringLiteral("QR code read back: %1").arg(t.left(24).replace('\n', ' ')));
    }

    // ---- a photo: JPEG, the camera's name and time, no location
    {
        const QString path = newShotPath(false);
        const QImage picture = madeUpPicture(3, 1920, 1080);
        QImageWriter w(path, "jpeg");
        w.setQuality(92);
        bool ok = w.write(picture);
        try {
            auto image = Exiv2::ImageFactory::open(path.toStdString());
            image->readMetadata();
            image->exifData()["Exif.Image.Model"] = std::string("Test camera");
            image->exifData()["Exif.Photo.DateTimeOriginal"] = std::string("2026:12:06 10:24:11");
            image->writeMetadata();
            auto again = Exiv2::ImageFactory::open(path.toStdString());
            again->readMetadata();
            bool gps = false;
            for (const auto &d : again->exifData()) gps |= d.groupName() == "GPSInfo";
            ok = ok && again->exifData()["Exif.Image.Model"].toString() == "Test camera" && !gps;
        } catch (const std::exception &e) {
            std::printf("  (%s)\n", e.what());
            ok = false;
        }
        check(ok && QFileInfo(path).fileName().startsWith("Photo ") && QFileInfo(path).absolutePath().endsWith("Pictures/Camera"),
              "photo: Pictures/Camera, JPEG, camera's name, no location");
    }

    // ---- films
    {
        const QString path = newShotPath(true);
        const bool ok = film(path, QStringLiteral("vp9"), 60, 30);
        const Probe p = probe(path);
        std::printf("  vp9 film: %s + %s, %dx%d, %.2f s, %lld bytes\n", qPrintable(p.video), qPrintable(p.audio), p.width, p.height, p.seconds,
                    qlonglong(QFileInfo(path).size()));
        check(ok && p.video == "vp9" && p.audio == "opus" && p.height == 720 && p.seconds > 1.5 && p.seconds < 2.6, "film: WebM, VP9 + Opus, 720p, about 2 s");
        double secs = 0;
        const QImage first = filmPicture(path, &secs);
        check(!first.isNull() && first.width() == 1280, "film: its first picture for the list");
    }
    if (Filmer::codecs().contains("av1")) {
        const QString path = folder + "/Videos/Camera/av1-test.webm";
        const bool ok = film(path, QStringLiteral("av1"), 30, 30);
        const Probe p = probe(path);
        std::printf("  av1 film: %s + %s, %.2f s, %lld bytes\n", qPrintable(p.video), qPrintable(p.audio), p.seconds, qlonglong(QFileInfo(path).size()));
        check(ok && p.video == "av1" && p.audio == "opus", "film: AV1 + Opus (the option)");
    } else {
        std::printf("SKIP AV1: this FFmpeg has no AV1 encoder\n");
    }
    {
        Shots shots;
        check(shots.photosToday() >= 1 && shots.filmsToday() >= 1 && shots.today().size() >= 2, "today's shots: the photo and the film listed");
    }

    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
}
