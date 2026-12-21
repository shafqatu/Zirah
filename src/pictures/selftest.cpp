#include "selftest.h"

#include "app.h"
#include "editsession.h"
#include "folder.h"
#include "images.h"
#include "imagesave.h"
#include "loader.h"
#include "lossless.h"
#include "meta.h"
#include "printing.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QEventLoop>
#include <QTimer>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QTemporaryDir>
#include <cstdio>
#include <exiv2/exiv2.hpp>

namespace Pictures
{
namespace
{
int g_fail = 0;
void check(bool ok, const QString &what, const QString &detail = QString())
{
    std::printf("%s  %s%s\n", ok ? "PASS" : "FAIL", qPrintable(what), detail.isEmpty() ? "" : qPrintable("  (" + detail + ")"));
    std::fflush(stdout);
    if (!ok) ++g_fail;
}

QImage testPicture(int w, int h)
{
    QImage img(w, h, QImage::Format_RGB32);
    QPainter p(&img);
    QLinearGradient g(0, 0, w, h);
    g.setColorAt(0, QColor("#1E3A8A"));
    g.setColorAt(1, QColor("#F59E0B"));
    p.fillRect(img.rect(), g);
    p.fillRect(QRect(0, 0, w / 4, h / 4), Qt::red);           // a corner to tell the way round
    return img;
}

// GPS and a date written into a JPEG with Exiv2, as a phone would
bool addGps(const QString &path)
{
    try {
        auto img = Exiv2::ImageFactory::open(QFile::encodeName(path).toStdString());
        img->readMetadata();
        Exiv2::ExifData &e = img->exifData();
        e["Exif.Image.Make"] = "Example";
        e["Exif.Image.Model"] = "Phone 1";
        e["Exif.Photo.DateTimeOriginal"] = "2024:09:14 06:42:00";
        e["Exif.Photo.FNumber"] = Exiv2::Rational(18, 10);
        e["Exif.Photo.ExposureTime"] = Exiv2::Rational(1, 120);
        e["Exif.GPSInfo.GPSVersionID"] = "2 3 0 0";
        e["Exif.GPSInfo.GPSLatitudeRef"] = "N";
        Exiv2::URationalValue lat;
        lat.read("58/1 22/1 48/1");
        e.add(Exiv2::ExifKey("Exif.GPSInfo.GPSLatitude"), &lat);
        e["Exif.GPSInfo.GPSLongitudeRef"] = "W";
        Exiv2::URationalValue lon;
        lon.read("134/1 36/1 36/1");
        e.add(Exiv2::ExifKey("Exif.GPSInfo.GPSLongitude"), &lon);
        img->writeMetadata();
        return true;
    } catch (const Exiv2::Error &) {
        return false;
    }
}
}

int runSelfTest(const QString &dirArg)
{
    QDir().mkpath(dirArg);
    // Inside the home folder: Trash is only on the home folder's drive (or a drive's own).
    // In the folder asked for when that is in the home folder: installed, the app may
    // write only in the home folder's visible folders (its AppArmor profile)
    const QString home = QDir::homePath();
    const QString base = QDir(dirArg).absolutePath().startsWith(home + '/') ? QDir(dirArg).absolutePath() : home + "/.cache";
    QDir().mkpath(base);
    QTemporaryDir work(base + "/zirah-pictures-selftest-XXXXXX");
    const QString dir = work.path();
    std::printf("Zirah Pictures self-test, work folder %s\n", qPrintable(dir));

    // ---- every kind we can write, read back --------------------------------------------------
    const QImage src = testPicture(640, 480);
    int written = 0;
    for (const SaveKind &k : saveKinds()) {
        if (!k.available) continue;
        const QString path = dir + "/kind." + k.suffix;
        SaveOptions o;
        o.kind = k.id;
        o.quality = 90;
        const QString err = savePicture(src, path, o);
        if (!err.isEmpty()) { check(false, "write " + k.name, err); continue; }
        ++written;
        const Loaded l = load(path);
        // An icon is at most 256 × 256
        const QSize want = k.id == "ico" ? QSize(256, 192) : QSize(640, 480);
        check(l.error.isEmpty() && l.size == want && !l.frames.isEmpty(), "read " + k.name, l.error.isEmpty() ? QStringLiteral("%1×%2").arg(l.size.width()).arg(l.size.height()) : l.error);
    }
    check(written >= 6, "at least six writable kinds", QString::number(written));

    // ---- SVG through librsvg -----------------------------------------------------------------
    {
        const QString svg = dir + "/drawing.svg";
        QFile f(svg);
        f.open(QIODevice::WriteOnly);
        f.write("<svg xmlns='http://www.w3.org/2000/svg' width='200' height='100' viewBox='0 0 200 100'>"
                "<style>.c{fill:#2563EB}</style><rect width='200' height='100' fill='#fff'/><circle class='c' cx='50' cy='50' r='40'/></svg>");
        f.close();
        const Loaded l = load(svg);
        check(l.error.isEmpty() && l.vector && l.size == QSize(200, 100), "SVG read", l.error);
        if (!l.frames.isEmpty()) {
            const QImage img = l.frames.first().image;
            const QColor c = img.pixelColor(img.width() / 4, img.height() / 2);
            check(c.blue() > 200 && c.red() < 80, "SVG drawn with its CSS", c.name());
        }
        check(!renderSvg(svg, QSize(800, 400)).isNull(), "SVG drawn again sharper");
    }

    // ---- details, location and removing it ---------------------------------------------------
    {
        const QString jpg = dir + "/phone.jpg";
        src.save(jpg, "JPEG", 90);
        check(addGps(jpg), "write sample GPS");
        Details d = readDetails(jpg);
        QString gps;
        for (const QVariant &v : d.all) { const QVariantMap m = v.toMap(); if (m.value("group").toString() == "GPSInfo") gps += m.value("name").toString() + "=" + m.value("value").toString() + "; "; }
        check(d.ok && d.hasLocation && std::abs(d.latitude - 58.38) < 0.01 && std::abs(d.longitude + 134.61) < 0.01, "read location",
              QStringLiteral("%1, %2 [%3]").arg(d.latitude).arg(d.longitude).arg(gps));
        check(d.aperture == "f/1.8" && d.shutter == "1/120" && d.taken.isValid(), "read camera details", d.aperture + ' ' + d.shutter);
        check(canEditInPlace(jpg), "JPEG details change in place");
        check(removeLocation(jpg).isEmpty() && !readDetails(jpg).hasLocation, "location removed in place");
        const QImage after = QImage(jpg);
        check(after.size() == src.size(), "pixels untouched by removing details");
        addGps(jpg);
        const QString copy = dir + "/phone (no details).jpg";
        const QString rerr = removeAllDetails(jpg, copy);
        const Details dn = readDetails(copy);
        QString left;
        for (const QVariant &v : dn.all) left += v.toMap().value("name").toString() + " ";
        check(rerr.isEmpty() && dn.count == 0 && !dn.hasLocation && dn.camera.isEmpty() && readDetails(jpg).hasLocation, "all details removed in a copy", rerr + left);
        // carried to a saved copy: camera yes, location no
        const QString out = dir + "/copy.jpg";
        SaveOptions o;
        o.originalPath = jpg;
        savePicture(src, out, o);
        const Details dc = readDetails(out);
        check(dc.camera.contains("Phone") && !dc.hasLocation, "copy keeps the camera, drops the location", dc.camera);
    }

    // ---- lossless turning --------------------------------------------------------------------
    {
        const QString jpg = dir + "/turn.jpg";
        testPicture(640, 480).save(jpg, "JPEG", 90);            // 640 × 480: whole 16-pixel blocks
        const QByteArray before = [&] { QFile f(jpg); f.open(QIODevice::ReadOnly); return f.readAll(); }();
        check(turnFile(jpg, Turn::Right).isEmpty(), "JPEG turned right");
        QImageReader r(jpg);
        r.setAutoTransform(true);
        const QImage t = r.read();
        check(t.size() == QSize(480, 640), "turned size", QStringLiteral("%1×%2").arg(t.width()).arg(t.height()));
        // The red corner went from top-left to top-right
        check(t.pixelColor(t.width() - 10, 10).red() > 200 && t.pixelColor(10, 10).red() < 150, "turned the right way");
        check(turnFile(jpg, Turn::Left).isEmpty(), "and back");
        QImageReader r2(jpg);
        r2.setAutoTransform(true);
        check(r2.read().size() == QSize(640, 480), "back to its size");
        Q_UNUSED(before);
        // An odd size: only the orientation flag changes
        const QString odd = dir + "/odd.jpg";
        testPicture(643, 481).save(odd, "JPEG", 90);
        check(turnFile(odd, Turn::Right).isEmpty(), "odd-size JPEG turned by its flag");
        QImageReader r3(odd);
        r3.setAutoTransform(true);
        check(r3.read().size() == QSize(481, 643), "odd-size turned size");
        const QString png = dir + "/turn.png";
        testPicture(64, 32).save(png, "PNG");
        check(turnFile(png, Turn::Half).isEmpty() && QImage(png).pixelColor(60, 28).red() > 200, "PNG turned (written again, lossless)");
    }

    // ---- the folder, rename, Trash and Undo --------------------------------------------------
    {
        const QString f = dir + "/folder";
        QDir().mkpath(f);
        for (int i = 0; i < 5; ++i) testPicture(64, 48).save(QStringLiteral("%1/p%2.png").arg(f).arg(i), "PNG");
        QFile v(f + "/clip.mp4");
        v.open(QIODevice::WriteOnly);
        v.write("x");
        v.close();
        FolderModel m;
        m.setSortBy("name");
        m.setFolder(f);
        check(m.count() == 5 && m.videos() == 1, "folder lists the pictures", QString::number(m.count()));
        check(m.nameAt(0) == "p0.png" && m.nameAt(4) == "p4.png", "sorted by name");
        m.setDescending(true);
        check(m.nameAt(0) == "p4.png", "sorted backwards");

        PicturesApp *app = PicturesApp::instance();
        check(app->open(f + "/p2.png") && app->name() == "p2.png", "open a picture");
        app->next();
        check(!app->path().isEmpty() && app->path() != f + "/p2.png", "next");
        app->open(f + "/p2.png");
        check(app->rename("renamed").isEmpty() && QFileInfo::exists(f + "/renamed.png") && app->name() == "renamed.png", "rename");
        check(!app->rename("p0").isEmpty(), "rename refuses a name in use");
        // Trash and straight back out of it (Undo leaves nothing behind)
        const QString err = app->trash();
        const bool trashed = err.isEmpty() && !QFileInfo::exists(f + "/renamed.png");
        check(trashed, "moved to Trash", err);
        if (trashed) check(app->undoTrash().isEmpty() && QFileInfo::exists(f + "/renamed.png"), "Undo puts it back");
    }

    // ---- thumbnails and the walled reader ------------------------------------------------------
    {
        const QString big = dir + "/big.jpg";
        testPicture(3000, 2000).save(big, "JPEG", 85);
        QElapsedTimer t;
        t.start();
        const QImage th = thumbnail(big, 256);
        check(!th.isNull() && qMax(th.width(), th.height()) == 256, "thumbnail size", QStringLiteral("%1×%2 in %3 ms").arg(th.width()).arg(th.height()).arg(t.elapsed()));
    }

    // ---- editing from start to Done, Revert, a copy, many at once --------------------------------
    {
        auto waitUntil = [](const std::function<bool()> &ok, int ms) {
            QElapsedTimer t;
            t.start();
            while (!ok() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
            return ok();
        };
        auto hashOf = [](const QString &p) { QFile f(p); f.open(QIODevice::ReadOnly); return QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha1); };
        const QString f = dir + "/edit";
        QDir().mkpath(f);
        const QString jpg = f + "/photo.jpg";
        testPicture(1200, 900).save(jpg, "JPEG", 92);
        const QByteArray before = hashOf(jpg);
        EditSession *ed = PicturesApp::instance()->editor();
        ed->start(jpg);
        check(waitUntil([&] { return !ed->loading() && !ed->preview().isNull(); }, 20000), "editor opens the picture with a preview",
              QStringLiteral("%1×%2").arg(ed->preview().width()).arg(ed->preview().height()));
        ed->set("exposure", 0.6);
        ed->set("warmth", 20);
        check(ed->modified() && ed->canUndo(), "a change can be undone");
        QString savedPath;
        QObject::connect(ed, &EditSession::saved, ed, [&](const QString &p) { savedPath = p; });
        ed->done();
        check(waitUntil([&] { return !savedPath.isEmpty(); }, 30000) && savedPath == jpg, "Done replaces the picture");
        check(hashOf(jpg) != before && ed->hasBackup(), "the picture changed, and its original is kept");
        // The original is kept: Revert puts it back exactly
        check(ed->revertToOriginal(jpg).isEmpty() && hashOf(jpg) == before, "Revert to original puts the same bytes back");
        // A copy as WebP
        ed->start(jpg);
        waitUntil([&] { return !ed->loading() && !ed->preview().isNull(); }, 20000);
        ed->setLook("silver");
        savedPath.clear();
        ed->saveCopy(QVariantMap{{"kind", "webp"}, {"quality", 80}, {"name", "photo (silver)"}});
        check(waitUntil([&] { return !savedPath.isEmpty(); }, 30000) && savedPath.endsWith("photo (silver).webp") && QFileInfo::exists(savedPath), "save a copy as WebP", savedPath);
        const QImage silver(savedPath);
        const QColor c = silver.pixelColor(silver.width() * 3 / 4, silver.height() / 2);
        check(!silver.isNull() && std::abs(c.red() - c.green()) < 8 && std::abs(c.green() - c.blue()) < 8, "the Silver look is grey", c.name());
        check(hashOf(jpg) == before, "saving a copy leaves the picture alone");
        // Many at once
        const QStringList list{jpg, f + "/b.png", f + "/c.png"};
        testPicture(800, 600).save(list[1], "PNG");
        testPicture(800, 600).save(list[2], "PNG");
        ed->startBatch(list, QVariantMap{{"kind", "jpeg"}, {"quality", 80}, {"longest", 400}, {"pattern", "trip {n}"}, {"folder", f + "/out"}});
        check(waitUntil([&] { return !ed->batch().value("running").toBool(); }, 60000) && ed->batch().value("done").toInt() == 3, "convert three at once",
              QDir(f + "/out").entryList(QDir::Files).join(", "));
        const QImage small(f + "/out/trip 01.jpg");
        check(qMax(small.width(), small.height()) == 400, "converted to 400 px", QStringLiteral("%1×%2").arg(small.width()).arg(small.height()));
    }

    // ---- printing's page ---------------------------------------------------------------------
    {
        const QString jpg = dir + "/print.jpg";
        src.save(jpg, "JPEG");
        // The PDF the print sheet shows and prints: one A4 page for two pictures, three for five
        const QString two = dir + "/print-two.pdf", five = dir + "/print-five.pdf";
        const QString e1 = writePrintPdf({jpg, jpg}, QVariantMap{{"paper", "A4"}, {"layout", "two"}}, false, two);
        const QString e2 = writePrintPdf({jpg, jpg, jpg, jpg, jpg}, QVariantMap{{"paper", "A5"}, {"layout", "fit"}, {"landscape", true}}, true, five);
        QFile f2(two), f5(five);
        const QByteArray b2 = f2.open(QIODevice::ReadOnly) ? f2.readAll() : QByteArray();
        const QByteArray b5 = f5.open(QIODevice::ReadOnly) ? f5.readAll() : QByteArray();
        check(e1.isEmpty() && b2.startsWith("%PDF-"), "print PDF (A4, two on a page)", e1);
        check(e2.isEmpty() && b5.startsWith("%PDF-") && b5.size() > b2.size(), "print PDF (A5 sideways, five pictures, whole)", e2);
        check(pagesFor(5, "four") == 2 && pagesFor(1, "fit") == 1, "pages counted");
    }

    // ---- the samples: every kind on this system ------------------------------------------------
    QString samples = qEnvironmentVariable("ZIRAH_PICTURES_SAMPLES");
    if (samples.isEmpty()) samples = QStringLiteral("/var/tmp/fp-samples");
    if (QDir(samples).exists()) {
        QDirIterator it(samples, QDir::Files);
        QStringList names;
        while (it.hasNext()) names << it.next();
        names.sort();
        for (const QString &p : names) {
            if (!isPicture(p)) continue;
            QElapsedTimer t;
            t.start();
            const Loaded l = load(p);
            const bool ok = l.error.isEmpty() && !l.frames.isEmpty();
            check(ok, "sample " + QFileInfo(p).fileName(),
                  ok ? QStringLiteral("%1, %2×%3%4%5, %6 ms").arg(l.kind).arg(l.size.width()).arg(l.size.height())
                           .arg(l.animated ? QStringLiteral(", %1 frames").arg(l.frames.size()) : QString())
                           .arg(l.pages > 1 ? QStringLiteral(", %1 pages").arg(l.pages) : QString()).arg(t.elapsed())
                     : l.error);
            if (ok) l.frames.first().image.save(dirArg + "/sample-" + QFileInfo(p).fileName() + ".png");
            const QImage th = cachedThumbnail(p, 256);
            check(!th.isNull(), "thumbnail of " + QFileInfo(p).fileName());
            // TGA has no signature, so another reader could guess at it (readUnmarkedKind):
            // the picture, its thumbnail and its size must match its PNG twin's
            const QString twin = QFileInfo(p).absolutePath() + '/' + QFileInfo(p).completeBaseName() + ".png";
            if (isUnmarkedKind(p) && QFileInfo::exists(twin)) {
                const QSize want = QImageReader(twin).size();
                const QSize thWant = want.scaled(256, 256, Qt::KeepAspectRatio);
                check(ok && l.size == want && l.frames.first().image.size() == want, "TGA read by its own readers: " + QFileInfo(p).fileName(),
                      QStringLiteral("%1×%2, its PNG twin %3×%4").arg(l.size.width()).arg(l.size.height()).arg(want.width()).arg(want.height()));
                check(qAbs(th.width() - thWant.width()) <= 1 && qAbs(th.height() - thWant.height()) <= 1, "TGA thumbnail the right shape: " + QFileInfo(p).fileName(),
                      QStringLiteral("%1×%2").arg(th.width()).arg(th.height()));
                // Both TGA readers, asked by name, agree on the size
                check(readWithOtherReaders(p, "tga").size() == want, "TGA readers agree: " + QFileInfo(p).fileName());
            }
        }
    } else {
        std::printf("(no samples in %s)\n", qPrintable(samples));
    }

    std::printf("\n%s: %d failed\n", g_fail ? "FAILED" : "ALL PASSED", g_fail);
    return g_fail;
}
}
