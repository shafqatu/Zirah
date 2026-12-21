// zirah-screenshot-tests: the parts of Screenshot that need no screen.
//   - stitching: a made-up web page "scrolled" under a fixed header and
//     footer, with a moving scroll bar, joined back and compared pixel by pixel
//   - colours as the card shows them, file names, writing pictures, settings
// Run: QT_QPA_PLATFORM=offscreen ./zirah-screenshot-tests
#include "colours.h"
#include "saving.h"
#include "settings.h"
#include "stitcher.h"

#include <QFile>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace
{
quint32 mix(quint32 x)
{
    x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16;
    return x;
}

// A long page: lines of "text" (pixels that differ row to row), blank bands,
// and the same rule line repeated (rows identical to rows elsewhere)
QImage makePage(int w, int h)
{
    QImage page(w, h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < h; ++y) {
        auto *line = reinterpret_cast<quint32 *>(page.scanLine(y));
        const bool blank = (y % 700) >= 520 && (y % 700) < 640;      // 120 blank rows every 700
        const bool rule = (y % 150) == 75;                            // a repeated separator
        for (int x = 0; x < w; ++x) {
            if (blank) { line[x] = 0xFFFFFFFF; continue; }
            if (rule) { line[x] = 0xFF94A3B8; continue; }
            const quint32 v = mix(quint32(x / 3) * 2654435761u ^ quint32(y) * 40503u);
            const quint32 g = (v & 0xFF) > 200 ? 0x20 : 0xF0;   // dark "ink" on a light page
            line[x] = 0xFF000000 | (g << 16) | (g << 8) | g;
        }
    }
    return page;
}

// What the screen shows with the page scrolled to `at`: a fixed header and
// footer, the page between, and a scroll bar whose thumb moves at the right
QImage makeFrame(const QImage &page, int at, int viewH, int header, int footer)
{
    const int w = page.width();
    QImage f(w, header + viewH + footer, QImage::Format_ARGB32_Premultiplied);
    QPainter p(&f);
    p.fillRect(0, 0, w, header, QColor("#1E3A8A"));
    for (int x = 10; x < w; x += 40) p.fillRect(x, 20, 20, 16, Qt::white);
    p.drawImage(QPoint(0, header), page, QRect(0, at, w, viewH));
    p.fillRect(0, header + viewH, w, footer, QColor("#E2E8F0"));
    p.fillRect(30, header + viewH + 8, 90, 12, QColor("#334155"));
    // The scroll bar: a 10 px column with a thumb where the page is
    p.fillRect(w - 12, header, 10, viewH, QColor("#F1F5F9"));
    const int thumbH = 60, thumbY = header + int(double(at) / (page.height() - viewH) * (viewH - thumbH));
    p.fillRect(w - 12, thumbY, 10, thumbH, QColor("#64748B"));
    p.end();
    return f;
}

// Rows [0, h) of a and b agree, leaving out the scroll-bar edge
bool sameBand(const QImage &a, int ay, const QImage &b, int by, int rows, int w)
{
    for (int r = 0; r < rows; ++r)
        if (memcmp(a.constScanLine(ay + r), b.constScanLine(by + r), size_t(w) * 4) != 0) {
            qWarning("rows differ: a %d, b %d", ay + r, by + r);
            return false;
        }
    return true;
}
}

class Logic : public QObject
{
    Q_OBJECT

  private slots:
    void colourWords()
    {
        QCOMPARE(colours::hex(QColor("#3b82f6")), QStringLiteral("#3B82F6"));
        QCOMPARE(colours::rgbText(QColor("#3B82F6")), QStringLiteral("59, 130, 246"));
        // The design's card shows this for the same blue
        QCOMPARE(colours::hslText(QColor("#3B82F6")), QStringLiteral("217°, 91%, 60%"));
        QCOMPARE(colours::hslText(QColor("#FF0000")), QStringLiteral("0°, 100%, 50%"));
        QCOMPARE(colours::hslText(QColor("#808080")), QStringLiteral("0°, 0%, 50%"));
        QCOMPARE(colours::hslText(QColor("#000000")), QStringLiteral("0°, 0%, 0%"));
        QCOMPARE(colours::hslText(QColor("#16A34A")), QStringLiteral("142°, 76%, 36%"));
        const QVariantMap d = colours::describe(QColor(255, 0, 51));
        QCOMPARE(d.value("hex").toString(), QStringLiteral("#FF0033"));
        QVERIFY(qAbs(d.value("b").toDouble() - 0.2) < 1e-9);
    }

    void fileNames()
    {
        const QDateTime when(QDate(2026, 12, 1), QTime(14, 22, 5));
        QCOMPARE(shots::baseName(when), QStringLiteral("Screenshot 2026-12-01 at 14.22.05"));
        QCOMPARE(shots::extensionFor("jpeg"), QStringLiteral("jpg"));
        QCOMPARE(shots::extensionFor("webp"), QStringLiteral("webp"));
        QCOMPARE(shots::extensionFor("png"), QStringLiteral("png"));
        QTemporaryDir dir;
        const QString base = shots::baseName(when);
        const QString first = shots::uniquePath(dir.path(), base, "png");
        QCOMPARE(first, dir.filePath(base + ".png"));
        QFile(first).open(QIODevice::WriteOnly);
        const QString second = shots::uniquePath(dir.path(), base, "png");
        QCOMPARE(second, dir.filePath(base + " (2).png"));
        QFile(second).open(QIODevice::WriteOnly);
        QCOMPARE(shots::uniquePath(dir.path(), base, "png"), dir.filePath(base + " (3).png"));
    }

    void writing()
    {
        QTemporaryDir dir;
        QImage img(40, 30, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter(&img).fillRect(10, 10, 20, 10, QColor("#2563EB"));
        img.setDevicePixelRatio(2);

        const QString png = dir.filePath("a.png");
        QCOMPARE(shots::writeImage(img, png, "png"), QString());
        QImage back(png);
        QCOMPARE(back.size(), QSize(40, 30));
        QCOMPARE(back.pixelColor(0, 0).alpha(), 0);                 // see-through kept
        QCOMPARE(back.pixelColor(15, 15), QColor("#2563EB"));
        QVERIFY(qAbs(back.dotsPerMeterX() - 7559) <= 1);             // 2× = 192 dpi

        const QString jpg = dir.filePath("a.jpg");
        QCOMPARE(shots::writeImage(img, jpg, "jpeg"), QString());
        QImage flat(jpg);
        QVERIFY(!flat.hasAlphaChannel());
        QVERIFY(flat.pixelColor(0, 0).lightness() > 240);            // laid on white

        // A folder that can't be made says so in words
        QVERIFY(!shots::writeImage(img, "/proc/zirah-nope/x.png", "png").isEmpty());
        // WebP needs Qt's image-formats plugins; without them PNG is written
        if (shots::canWrite("webp")) {
            const QString webp = dir.filePath("a.webp");
            QCOMPARE(shots::writeImage(img, webp, "webp"), QString());
            QCOMPARE(QImageReader(webp).format(), QByteArray("webp"));
        } else {
            qInfo("no WebP writer here: skipped");
        }
    }

    void settingsFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("zirah/screenshot.json");
        {
            ShotSettings s(path);
            QCOMPARE(s.saveFolder(), QStringLiteral("~/Pictures/Screenshots"));
            QCOMPARE(s.saveFolderPath(), QDir::homePath() + "/Pictures/Screenshots");
            QCOMPARE(s.saveFolderLabel(), QStringLiteral("Pictures › Screenshots"));
            QCOMPARE(s.format(), QStringLiteral("png"));
            QVERIFY(s.copyToo() && s.thumbnail() && s.windowShadow() && !s.shutterSound() && !s.pointer());
            QCOMPARE(s.timer(), 0);
            QCOMPARE(s.fps(), 30);
            QSignalSpy changed(&s, &ShotSettings::changed);
            QVERIFY(s.set("timer", 5));
            QCOMPARE(s.timer(), 5);
            QVERIFY(changed.count() >= 1);
            QVERIFY(!s.set("timer", 7));                  // not one of Off/3/5/10
            QVERIFY(!s.set("format", "bmp"));
            QVERIFY(!s.set("nonsense", true));
            QVERIFY(s.set("format", "webp"));
            QVERIFY(s.set("copyToo", false));
            QVERIFY(s.set("saveFolder", "~/Desktop"));
            for (int i = 0; i < 14; ++i) s.addRecentColour(QStringLiteral("#0000%1").arg(i, 2, 10, QLatin1Char('0')));
            s.addRecentColour(QStringLiteral("#00000a"));
            s.addRecentColour("#000005");                 // again: moves to the front, no repeat
            QCOMPARE(s.recentColours().size(), 12);
            QCOMPARE(s.recentColours().first(), QStringLiteral("#000005"));
            QCOMPARE(s.recentColours().count("#000005"), 1);
        }
        // Control Panel's own keys survive our saves, and the values are there
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            f.close();
            QCOMPARE(o.value("timer").toInt(), 5);
            QCOMPARE(o.value("format").toString(), QStringLiteral("webp"));
            o.insert("controlPanelOnly", "kept");
            o.insert("fps", 45);                           // not a choice: falls back to 30
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(QJsonDocument(o).toJson());
            f.close();
            ShotSettings s(path);
            QCOMPARE(s.fps(), 30);
            QCOMPARE(s.saveFolderLabel(), QStringLiteral("Desktop"));
            QVERIFY(!s.copyToo());
            QVERIFY(s.set("fps", 60));
            QFile g(path);
            QVERIFY(g.open(QIODevice::ReadOnly));
            const QJsonObject after = QJsonDocument::fromJson(g.readAll()).object();
            QCOMPARE(after.value("controlPanelOnly").toString(), QStringLiteral("kept"));
            QCOMPARE(after.value("fps").toInt(), 60);
        }
        // A broken file means the defaults
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("{ this is not json");
            f.close();
            ShotSettings s(path);
            QCOMPARE(s.timer(), 0);
            QCOMPARE(s.format(), QStringLiteral("png"));
        }
        QCOMPARE(ShotSettings::expandFolder("Pictures"), QDir::homePath() + "/Pictures");
        QCOMPARE(ShotSettings::expandFolder("/tmp/x/../y"), QStringLiteral("/tmp/y"));
        QCOMPARE(ShotSettings::folderLabel("/srv/shots"), QStringLiteral("/srv/shots"));
    }

    void stitchScroll()
    {
        const int W = 420, viewH = 480, header = 64, footer = 32;
        const QImage page = makePage(W, 4200);
        Stitcher st;
        // Small and large steps, a pause, a step back up, across blank bands and repeated rules
        const QList<int> stops{0, 37, 120, 120, 300, 280, 420, 690, 900, 1250, 1600, 1601, 1900, 2300, 2700};
        int furthest = 0;
        for (int at : stops) {
            const Stitcher::Step step = st.add(makeFrame(page, at, viewH, header, footer));
            qInfo("scrolled to %d: step %d, offset %d, rows %d", at, int(step), st.lastOffset(), st.lastRows());
            if (at == 0) QCOMPARE(step, Stitcher::First);
            else if (at < furthest) QCOMPARE(step, Stitcher::Up);
            else if (at == furthest) QCOMPARE(step, Stitcher::Same);
            else {
                QCOMPARE(step, Stitcher::Joined);
                QCOMPARE(st.lastOffset(), at - furthest);
            }
            furthest = qMax(furthest, at);
        }
        QCOMPARE(st.header(), header);
        QCOMPARE(st.footer(), footer);
        const QImage out = st.result();
        QCOMPARE(out.size(), QSize(W, header + furthest + viewH + footer));
        const QImage first = makeFrame(page, 0, viewH, header, footer);
        const int band = W - 48;     // the scroll bar's edge is whatever the newest screen had
        QVERIFY(sameBand(out, 0, first, 0, header, W));                         // the header, once
        QVERIFY(sameBand(out, header, page, 0, furthest + viewH, band));        // the page, joined
        const QImage last = makeFrame(page, furthest, viewH, header, footer);
        QVERIFY(sameBand(out, header + furthest + viewH, last, header + viewH, footer, W));   // the footer, once
        QCOMPARE(st.screens(), qCeil(double(out.height() - 2) / (header + viewH + footer)));
        const QImage preview = st.preview();
        QCOMPARE(preview.width(), 240);
        QVERIFY(preview.height() > 100);
    }

    void stitchBlankFooter()
    {
        // The screen's bottom rows land in the same blank band twice running, so
        // they look like part of the fixed footer for that pair only
        const int W = 360, viewH = 480, header = 40, footer = 24;
        const QImage page = makePage(W, 3000);
        Stitcher st;
        int furthest = 0;
        for (int at : {0, 50, 100, 130, 400, 640}) {
            const Stitcher::Step step = st.add(makeFrame(page, at, viewH, header, footer));
            QCOMPARE(step, at == 0 ? Stitcher::First : Stitcher::Joined);
            furthest = at;
        }
        const QImage out = st.result();
        QCOMPARE(out.height(), header + furthest + viewH + footer);
        QVERIFY(sameBand(out, header, page, 0, furthest + viewH, W - 48));
    }

    void stitchLost()
    {
        const int W = 300, viewH = 300;
        const QImage page = makePage(W, 3000);
        Stitcher st;
        QCOMPARE(st.add(makeFrame(page, 0, viewH, 40, 0)), Stitcher::First);
        // Further than a screen at once: nothing overlaps
        QCOMPARE(st.add(makeFrame(page, 700, viewH, 40, 0)), Stitcher::Lost);
        // Back to where it can join
        QCOMPARE(st.add(makeFrame(page, 150, viewH, 40, 0)), Stitcher::Joined);
        QCOMPARE(st.lastOffset(), 150);
        QCOMPARE(st.footer(), 0);
        // A frame of another size can't be joined
        QCOMPARE(st.add(QImage(10, 10, QImage::Format_ARGB32_Premultiplied)), Stitcher::Lost);
    }

    void stitchFull()
    {
        const QImage page = makePage(200, 3000);
        Stitcher st(900);
        QCOMPARE(st.add(makeFrame(page, 0, 300, 0, 0)), Stitcher::First);
        QCOMPARE(st.add(makeFrame(page, 250, 300, 0, 0)), Stitcher::Joined);
        QCOMPARE(st.add(makeFrame(page, 500, 300, 0, 0)), Stitcher::Joined);
        QCOMPARE(st.add(makeFrame(page, 750, 300, 0, 0)), Stitcher::Full);   // 1050 > 900
        QCOMPARE(st.size().height(), 800);
    }
};

QTEST_GUILESS_MAIN(Logic)
#include "logic.moc"
