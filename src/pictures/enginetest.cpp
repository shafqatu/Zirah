#include "enginetest.h"

#include "editengine.h"
#include "imagesave.h"

#include <QColorSpace>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonDocument>
#include <QPainter>
#include <QPainterPath>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>

namespace Pictures
{
namespace
{
int g_fail = 0, g_pass = 0;

void check(bool ok, const QString &what, const QString &detail = QString())
{
    std::printf("%s %s%s\n", ok ? "PASS" : "FAIL", qPrintable(what), detail.isEmpty() ? "" : qPrintable(QStringLiteral("  (") + detail + ")"));
    std::fflush(stdout);
    (ok ? g_pass : g_fail)++;
}

QImage blank(int w, int h, QColor c)
{
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    img.fill(c);
    return img;
}

// A procedural texture, like grass or gravel: smooth colour plus fine detail
QImage texture(int w, int h, quint32 seed = 1)
{
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < h; ++y) {
        QRgb *o = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            quint32 n = quint32(x) * 374761393u + quint32(y) * 668265263u + seed * 2246822519u;
            n = (n ^ (n >> 13)) * 1274126177u;
            const int noise = int((n >> 16) & 31) - 16;
            const double s = std::sin(x * 0.07) * 18 + std::sin(y * 0.05 + x * 0.02) * 14;
            o[x] = qRgb(std::clamp(int(110 + s + noise), 0, 255), std::clamp(int(140 + s * 0.8 + noise), 0, 255), std::clamp(int(80 + s * 0.4 + noise / 2), 0, 255));
        }
    }
    return img;
}

struct Stats { double r = 0, g = 0, b = 0, light = 0, sd = 0; };
Stats statsOf(const QImage &img, QRect rect = QRect())
{
    if (rect.isNull()) rect = img.rect();
    rect &= img.rect();
    Stats s;
    double n = 0, sum2 = 0;
    for (int y = rect.top(); y <= rect.bottom(); ++y) {
        const QRgb *p = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = rect.left(); x <= rect.right(); ++x) {
            const QRgb u = qAlpha(p[x]) == 255 ? p[x] : qUnpremultiply(p[x]);
            const double L = 0.2126 * qRed(u) + 0.7152 * qGreen(u) + 0.0722 * qBlue(u);
            s.r += qRed(u); s.g += qGreen(u); s.b += qBlue(u); s.light += L; sum2 += L * L; n += 1;
        }
    }
    if (n > 0) {
        s.r /= n; s.g /= n; s.b /= n; s.light /= n;
        s.sd = std::sqrt(std::max(0.0, sum2 / n - s.light * s.light));
    }
    return s;
}

double maxDiff(const QImage &a, const QImage &b)
{
    if (a.size() != b.size()) return 1e9;
    const QImage A = a.convertToFormat(QImage::Format_ARGB32), B = b.convertToFormat(QImage::Format_ARGB32);
    int m = 0;
    for (int y = 0; y < A.height(); ++y) {
        const QRgb *p = reinterpret_cast<const QRgb *>(A.constScanLine(y)), *q = reinterpret_cast<const QRgb *>(B.constScanLine(y));
        for (int x = 0; x < A.width(); ++x)
            m = std::max({m, std::abs(qRed(p[x]) - qRed(q[x])), std::abs(qGreen(p[x]) - qGreen(q[x])), std::abs(qBlue(p[x]) - qBlue(q[x])), std::abs(qAlpha(p[x]) - qAlpha(q[x]))});
    }
    return m;
}

double psnr(const QImage &a, const QImage &b)
{
    if (a.size() != b.size()) return 0;
    const QImage A = a.convertToFormat(QImage::Format_RGB32), B = b.convertToFormat(QImage::Format_RGB32);
    double se = 0, n = 0;
    for (int y = 0; y < A.height(); ++y) {
        const QRgb *p = reinterpret_cast<const QRgb *>(A.constScanLine(y)), *q = reinterpret_cast<const QRgb *>(B.constScanLine(y));
        for (int x = 0; x < A.width(); ++x) {
            const int dr = qRed(p[x]) - qRed(q[x]), dg = qGreen(p[x]) - qGreen(q[x]), db = qBlue(p[x]) - qBlue(q[x]);
            se += dr * dr + dg * dg + db * db;
            n += 3;
        }
    }
    if (se == 0) return 99;
    return 10 * std::log10(255.0 * 255.0 / (se / n));
}

// A seaside with its horizon tilted by `deg` (y down: positive rises to the right... downwards)
QImage tiltedHorizon(int w, int h, double deg)
{
    QImage img = blank(w, h, QColor(150, 190, 230));
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(w / 2.0, h / 2.0);
    p.rotate(deg);
    // sea below the line, with a few softer waves
    p.fillRect(QRectF(-w * 2, 0, w * 4, h * 2), QColor(30, 70, 120));
    p.setPen(QPen(QColor(60, 100, 150), 2));
    for (int i = 1; i < 6; ++i) p.drawLine(QPointF(-w * 2, i * h / 14.0), QPointF(w * 2, i * h / 14.0));
    p.end();
    // a little noise and some round clouds, so it isn't only lines
    QPainter c(&img);
    c.setRenderHint(QPainter::Antialiasing);
    c.setPen(Qt::NoPen);
    c.setBrush(QColor(235, 240, 245));
    c.drawEllipse(QRectF(w * 0.15, h * 0.1, w * 0.2, h * 0.08));
    c.drawEllipse(QRectF(w * 0.6, h * 0.15, w * 0.25, h * 0.1));
    c.end();
    return img;
}

QImage building(int w, int h, double deg)
{
    QImage img = blank(w, h, QColor(200, 210, 220));
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(w / 2.0, h / 2.0);
    p.rotate(deg);
    p.fillRect(QRectF(-w * 0.2, -h * 0.4, w * 0.4, h * 0.9), QColor(150, 90, 70));
    p.setBrush(QColor(60, 70, 90));
    p.setPen(Qt::NoPen);
    for (int r = 0; r < 6; ++r)
        for (int c = 0; c < 3; ++c) p.drawRect(QRectF(-w * 0.16 + c * w * 0.12, -h * 0.35 + r * h * 0.13, w * 0.06, h * 0.08));
    p.end();
    return img;
}

QString saved(const QString &dir, const QString &name, const QImage &img)
{
    const QString path = QDir(dir).filePath(name + ".png");
    img.save(path);
    return path;
}

QImage samplePhoto()
{
    // A real photograph when one is at hand (ZIRAH_SAMPLE_PHOTO, e.g. the
    // repository's branding/wallpapers/photos/frosted-lake.jpg), else a made-up texture
    for (const QString &p : {qEnvironmentVariable("ZIRAH_SAMPLE_PHOTO"),
                             QStringLiteral("/var/tmp/fp-samples/photo.jpg")}) {
        if (QFileInfo::exists(p)) {
            QImage img = readPicture(p);
            if (!img.isNull()) return img;
        }
    }
    return texture(1600, 1200, 7);
}
}

int runEngineSelfTest(const QString &dirIn)
{
    g_fail = g_pass = 0;
    QDir().mkpath(dirIn);
    const QString dir = QDir(dirIn).absolutePath();
    QElapsedTimer clock;

    // ---- recipe round trip and identity ----
    {
        Recipe r;
        r.exposure = 0.3; r.contrast = 12; r.highlights = -40; r.shadows = 35; r.blacks = -8; r.warmth = 8; r.vibrance = 20;
        r.curve = {QPointF(0, 0.05), QPointF(0.5, 0.55), QPointF(1, 1)};
        r.look = "harbour"; r.lookStrength = 80; r.sharpen = 20; r.vignette = -10; r.quarterTurns = 1; r.flipH = true;
        r.straighten = 2.4; r.leanV = 0.2; r.crop = QRectF(0.1, 0.1, 0.8, 0.7); r.resize = QSize(800, 600);
        Spot s; s.kind = Spot::Clone; s.at = QPointF(0.3, 0.4); s.from = QPointF(0.5, 0.5); s.path = {QPointF(0.3, 0.4), QPointF(0.35, 0.42)};
        r.spots << s;
        const Recipe back = Recipe::fromMap(r.toMap());
        check(back.toMap() == r.toMap(), "recipe survives toMap/fromMap");
        check(Recipe().isIdentity() && !r.isIdentity(), "isIdentity");
        Recipe g; g.quarterTurns = 1; g.flipV = true;
        check(g.geometryOnly() && !r.geometryOnly(), "geometryOnly (turns and flips only)");
        const QImage t = texture(300, 200);
        check(maxDiff(render(t, Recipe()), t) <= 1, "an empty recipe leaves the pixels alone");
        check(geometrySize(QSize(400, 300), r) == QSize(240, 280), "geometrySize after a turn and a crop", QStringLiteral("%1x%2").arg(geometrySize(QSize(400, 300), r).width()).arg(geometrySize(QSize(400, 300), r).height()));
    }

    // ---- light ----
    {
        const QImage grey = blank(64, 64, QColor(128, 128, 128));
        Recipe r; r.exposure = 1;
        const Stats s = statsOf(applyTone(grey, r));
        // 128 → linear 0.216 × 2 → sRGB ≈ 0.69 (176), under the shoulder
        check(std::abs(s.r - 176) <= 4, "exposure +1 stop doubles the light", QString::number(s.r, 'f', 1));
        r.exposure = -1;
        check(std::abs(statsOf(applyTone(grey, r)).r - 94) <= 4, "exposure -1 stop halves it", QString::number(statsOf(applyTone(grey, r)).r, 'f', 1));
        QImage ramp(256, 32, QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 256; ++x) ramp.setPixel(x, y, qRgb(x, x, x));
        Recipe c; c.contrast = 50;
        const double sd0 = statsOf(ramp).sd, sdUp = statsOf(applyTone(ramp, c)).sd;
        c.contrast = -50;
        const double sdDown = statsOf(applyTone(ramp, c)).sd;
        check(sdUp > sd0 * 1.08 && sdDown < sd0 * 0.9, "contrast spreads and squeezes the tones", QStringLiteral("%1 → %2 / %3").arg(sd0, 0, 'f', 1).arg(sdUp, 0, 'f', 1).arg(sdDown, 0, 'f', 1));
        // a dark half and a bright half
        QImage halves = blank(400, 200, QColor(40, 40, 40));
        { QPainter p(&halves); p.fillRect(200, 0, 200, 200, QColor(225, 225, 225)); }
        const QRect darkPart(20, 20, 140, 160), brightPart(240, 20, 140, 160);
        Recipe hl; hl.highlights = -70;
        const QImage h1 = applyTone(halves, hl);
        Recipe sh; sh.shadows = 70;
        const QImage s1 = applyTone(halves, sh);
        const double b0 = statsOf(halves, brightPart).light, d0 = statsOf(halves, darkPart).light;
        check(statsOf(h1, brightPart).light < b0 - 12 && std::abs(statsOf(h1, darkPart).light - d0) < 3, "highlights -70 pulls the bright half down only",
              QStringLiteral("%1→%2, dark %3→%4").arg(b0, 0, 'f', 0).arg(statsOf(h1, brightPart).light, 0, 'f', 0).arg(d0, 0, 'f', 0).arg(statsOf(h1, darkPart).light, 0, 'f', 0));
        check(statsOf(s1, darkPart).light > d0 + 10 && std::abs(statsOf(s1, brightPart).light - b0) < 4, "shadows +70 lifts the dark half only",
              QStringLiteral("%1→%2, bright %3→%4").arg(d0, 0, 'f', 0).arg(statsOf(s1, darkPart).light, 0, 'f', 0).arg(b0, 0, 'f', 0).arg(statsOf(s1, brightPart).light, 0, 'f', 0));
        Recipe lv; lv.blacks = -50; lv.whites = 50;
        const Stats l1 = statsOf(applyTone(ramp, lv));
        check(l1.sd > sd0 * 1.05, "blacks and whites stretch the levels");
    }

    // ---- colour ----
    {
        const QImage grey = blank(32, 32, QColor(128, 128, 128));
        Recipe w; w.warmth = 50;
        const Stats s = statsOf(applyTone(grey, w));
        check(s.r > s.b + 15, "warmth makes grey warmer", QStringLiteral("r %1 b %2").arg(s.r, 0, 'f', 0).arg(s.b, 0, 'f', 0));
        // pick grey on a blue-cast grey neutralises it
        const QImage cast = blank(64, 64, QColor(110, 128, 160));
        int wa = 0, ti = 0;
        greyPoint(cast, QPointF(0.5, 0.5), wa, ti);
        Recipe fix; fix.warmth = wa; fix.tint = ti;
        const Stats f = statsOf(applyTone(cast, fix));
        check(std::abs(f.r - f.b) < 5 && std::abs(f.g - (f.r + f.b) / 2) < 5, "Pick grey neutralises a colour cast",
              QStringLiteral("warmth %1 tint %2 → %3 %4 %5").arg(wa).arg(ti).arg(f.r, 0, 'f', 0).arg(f.g, 0, 'f', 0).arg(f.b, 0, 'f', 0));
        const QImage colour = blank(16, 16, QColor(200, 80, 60));
        Recipe sat; sat.saturation = -100;
        const Stats g = statsOf(applyTone(colour, sat));
        check(std::abs(g.r - g.g) <= 1 && std::abs(g.g - g.b) <= 1, "saturation -100 is grey");
        // vibrance: a dull colour gains more than a strong one
        auto chroma = [](const QImage &i) { const Stats s = statsOf(i); return std::max({s.r, s.g, s.b}) - std::min({s.r, s.g, s.b}); };
        const QImage dull = blank(16, 16, QColor(120, 130, 150)), strong = blank(16, 16, QColor(30, 90, 230));
        Recipe vib; vib.vibrance = 80;
        const double gainDull = chroma(applyTone(dull, vib)) / chroma(dull), gainStrong = chroma(applyTone(strong, vib)) / chroma(strong);
        check(gainDull > gainStrong + 0.15, "vibrance favours dull colours", QStringLiteral("%1 vs %2").arg(gainDull, 0, 'f', 2).arg(gainStrong, 0, 'f', 2));
        Recipe cv; cv.curve = {QPointF(0, 0), QPointF(0.25, 0.15), QPointF(0.75, 0.85), QPointF(1, 1)};
        QImage ramp(256, 4, QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 256; ++x) ramp.setPixel(x, y, qRgb(x, x, x));
        const QImage cr = applyTone(ramp, cv);
        bool mono = true;
        for (int x = 1; x < 256; ++x) mono = mono && qRed(cr.pixel(x, 0)) >= qRed(cr.pixel(x - 1, 0));
        check(mono && qRed(cr.pixel(64, 0)) < 52 && qRed(cr.pixel(192, 0)) > 203, "curves are smooth and keep their order", QStringLiteral("64→%1 192→%2").arg(qRed(cr.pixel(64, 0))).arg(qRed(cr.pixel(192, 0))));
    }

    // ---- looks ----
    {
        const QImage photo = samplePhoto();
        const QImage small = photo.scaled(240, 180, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        const QList<Look> ls = looks();
        check(ls.size() == 12, "twelve looks");
        QImage sheet(4 * 244, 3 * 184, QImage::Format_RGB32);
        sheet.fill(Qt::white);
        QPainter p(&sheet);
        bool allMade = true;
        for (int i = 0; i < ls.size(); ++i) {
            const QImage tile = lookTile(small, ls[i].id);
            allMade = allMade && !tile.isNull() && tile.size() == small.size();
            p.drawImage((i % 4) * 244 + 2, (i / 4) * 184 + 2, tile);
        }
        p.end();
        saved(dir, "looks", sheet);
        check(allMade, "every look makes a tile");
        const Stats silver = statsOf(lookTile(small, "silver"));
        check(std::abs(silver.r - silver.g) < 1.5 && std::abs(silver.g - silver.b) < 1.5, "Silver is black and white");
        const Stats sepia = statsOf(lookTile(small, "sepia"));
        check(sepia.r > sepia.b + 10, "Sepia is warm brown");
        Recipe none; none.look = "ember"; none.lookStrength = 0;
        check(maxDiff(applyTone(small, none), small.convertToFormat(QImage::Format_ARGB32_Premultiplied)) <= 1, "a look at 0% changes nothing");
    }

    // ---- detail ----
    {
        const QImage t = texture(400, 300);
        Recipe sh; sh.sharpen = 80;
        check(statsOf(applyDetail(t, sh)).sd > statsOf(t).sd, "sharpen adds local contrast");
        // noise: a flat colour with strong noise gets quieter, an edge stays
        QImage noisy = blank(400, 300, QColor(120, 120, 120));
        { QPainter p(&noisy); p.fillRect(200, 0, 200, 300, QColor(200, 200, 200)); }
        for (int y = 0; y < 300; ++y)
            for (int x = 0; x < 400; ++x) {
                quint32 n = quint32(x) * 2654435761u ^ quint32(y) * 2246822519u;
                n = (n ^ (n >> 15)) * 2246822519u;
                const QRgb c = noisy.pixel(x, y);
                const int dl = int((n >> 8) & 31) - 16, dc = int((n >> 20) & 31) - 16;
                noisy.setPixel(x, y, qRgb(std::clamp(qRed(c) + dl + dc, 0, 255), std::clamp(qGreen(c) + dl, 0, 255), std::clamp(qBlue(c) + dl - dc, 0, 255)));
            }
        Recipe dn; dn.noise = 80;
        const QImage clean = applyDetail(noisy, dn);
        const double sdBefore = statsOf(noisy, QRect(20, 20, 150, 260)).sd, sdAfter = statsOf(clean, QRect(20, 20, 150, 260)).sd;
        // chroma noise: spread of r - b
        auto chromaNoise = [](const QImage &i) {
            double s = 0, s2 = 0, n = 0;
            for (int y = 20; y < 280; ++y)
                for (int x = 20; x < 170; ++x) { const QRgb c = i.pixel(x, y); const double d = qRed(c) - qBlue(c); s += d; s2 += d * d; n++; }
            return std::sqrt(std::max(0.0, s2 / n - (s / n) * (s / n)));
        };
        const double edgeBefore = std::abs(qRed(noisy.pixel(205, 150)) - qRed(noisy.pixel(195, 150)));
        Q_UNUSED(edgeBefore);
        const double edgeAfter = statsOf(clean, QRect(205, 100, 10, 100)).light - statsOf(clean, QRect(185, 100, 10, 100)).light;
        check(sdAfter < sdBefore * 0.8 && chromaNoise(clean) < chromaNoise(noisy) * 0.5 && edgeAfter > 60, "less noise: quieter flat parts, sharp edge kept",
              QStringLiteral("light sd %1→%2, colour %3→%4, edge %5").arg(sdBefore, 0, 'f', 1).arg(sdAfter, 0, 'f', 1).arg(chromaNoise(noisy), 0, 'f', 1).arg(chromaNoise(clean), 0, 'f', 1).arg(edgeAfter, 0, 'f', 0));
        saved(dir, "noise-before", noisy);
        saved(dir, "noise-after", clean);
        Recipe vg; vg.vignette = -80;
        const QImage v = applyDetail(blank(300, 200, QColor(180, 180, 180)), vg);
        check(statsOf(v, QRect(0, 0, 20, 20)).light < statsOf(v, QRect(140, 90, 20, 20)).light - 25, "vignette darkens the corners");
    }

    // ---- geometry ----
    {
        QImage t = blank(300, 200, Qt::white);
        t.setPixel(0, 0, qRgb(255, 0, 0));
        Recipe r; r.quarterTurns = 1;
        const QImage turned = applyGeometry(t, r);
        check(turned.size() == QSize(200, 300) && qRed(turned.pixel(199, 0)) == 255 && qGreen(turned.pixel(199, 0)) == 0, "a quarter turn clockwise");
        Recipe f; f.flipH = true;
        check(qGreen(applyGeometry(t, f).pixel(299, 0)) == 0, "flip across");
        // straighten and lean show no empty corners
        const QImage white = blank(400, 300, QColor(250, 250, 250));
        Recipe st; st.straighten = 12; st.leanV = 0.6; st.leanH = -0.4;
        const QImage g = applyGeometry(white, st);
        const Stats corners = statsOf(g, QRect(0, 0, 3, 3));
        check(g.size() == white.size() && corners.light > 245, "straighten and lean leave no empty corners", QString::number(corners.light, 'f', 0));
        Recipe cr; cr.crop = QRectF(0.25, 0.5, 0.5, 0.25);
        check(applyGeometry(texture(400, 300), cr).size() == QSize(200, 75), "crop by fractions");
        // level the horizon: measure, straighten, measure again
        const double tilts[] = {3.0, -2.2, 6.5};
        for (double tilt : tilts) {
            const QImage sea = tiltedHorizon(1200, 800, tilt);
            const double a = levelAngle(sea);
            Recipe lvl; lvl.straighten = a;
            const double after = levelAngle(applyGeometry(sea, lvl));
            check(std::abs(a + tilt) < 0.3 && std::abs(after) < 0.3, QStringLiteral("level the horizon (tilted %1°)").arg(tilt), QStringLiteral("found %1°, after %2°").arg(a, 0, 'f', 2).arg(after, 0, 'f', 2));
            if (tilt == 3.0) { saved(dir, "horizon-before", sea); saved(dir, "horizon-after", applyGeometry(sea, lvl)); }
        }
        const double tower = levelAngle(building(900, 1200, -2.0));
        check(std::abs(tower - 2.0) < 0.3, "upright lines are levelled too", QStringLiteral("%1°").arg(tower, 0, 'f', 2));
        const double none = levelAngle(texture(600, 400));
        check(std::abs(none) < 0.01, "no lines, no turn", QStringLiteral("%1°").arg(none, 0, 'f', 2));
    }

    // ---- retouch ----
    {
        const QImage clean = texture(600, 400, 3);
        QImage spotted = clean.copy();
        {
            QPainter p(&spotted);
            p.setRenderHint(QPainter::Antialiasing);
            QRadialGradient g(QPointF(300, 200), 16);
            g.setColorAt(0, QColor(20, 20, 20, 240));
            g.setColorAt(0.7, QColor(20, 20, 20, 200));
            g.setColorAt(1, QColor(20, 20, 20, 0));
            p.setBrush(g);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(300, 200), 16, 16);
        }
        Spot h; h.kind = Spot::Heal; h.at = QPointF(0.5, 0.5); h.radius = 20.0 / 600; h.softness = 0.5;
        const QImage healed = applyRetouch(spotted, {h});
        const QRect disc(288, 188, 24, 24);
        const double before = std::abs(statsOf(spotted, disc).light - statsOf(clean, disc).light);
        const double after = std::abs(statsOf(healed, disc).light - statsOf(clean, disc).light);
        const double sdHealed = statsOf(healed, disc).sd, sdClean = statsOf(clean, disc).sd;
        check(after < 8 && before > 40 && sdHealed > sdClean * 0.5, "heal paints the spot away with texture", QStringLiteral("light off by %1 → %2, texture %3 vs %4").arg(before, 0, 'f', 1).arg(after, 0, 'f', 1).arg(sdHealed, 0, 'f', 1).arg(sdClean, 0, 'f', 1));
        // nothing outside the brush changes
        check(maxDiff(healed.copy(0, 0, 200, 400), spotted.copy(0, 0, 200, 400)) == 0, "heal leaves the rest alone");
        saved(dir, "heal-before", spotted);
        saved(dir, "heal-after", healed);
        // heal along a stroke (a wire across the texture)
        QImage wired = clean.copy();
        { QPainter p(&wired); p.setRenderHint(QPainter::Antialiasing); p.setPen(QPen(QColor(15, 15, 15), 4)); p.drawLine(QPointF(100, 120), QPointF(500, 160)); }
        Spot w; w.kind = Spot::Heal; w.radius = 7.0 / 600; w.softness = 0.4;
        for (int i = 0; i <= 8; ++i) w.path << QPointF((100 + i * 50) / 600.0, (120 + i * 5) / 400.0);
        w.at = w.path.first();
        const QImage unwired = applyRetouch(wired, {w});
        const QRect mid(290, 134, 20, 12);
        check(std::abs(statsOf(unwired, mid).light - statsOf(clean, mid).light) < 8, "heal along a stroke removes a wire", QStringLiteral("%1 → %2").arg(std::abs(statsOf(wired, mid).light - statsOf(clean, mid).light), 0, 'f', 1).arg(std::abs(statsOf(unwired, mid).light - statsOf(clean, mid).light), 0, 'f', 1));
        saved(dir, "wire-before", wired);
        saved(dir, "wire-after", unwired);
        // clone copies from the source
        QImage marked = clean.copy();
        { QPainter p(&marked); p.fillRect(QRect(95, 95, 10, 10), QColor(255, 0, 255)); }
        Spot c; c.kind = Spot::Clone; c.at = QPointF(400 / 600.0, 300 / 400.0); c.from = QPointF(100 / 600.0, 100 / 400.0); c.radius = 12.0 / 600; c.softness = 0.2;
        const QImage cloned = applyRetouch(marked, {c});
        const QRgb got = cloned.pixel(400, 300);
        check(qRed(got) > 240 && qGreen(got) < 15 && qBlue(got) > 240, "clone copies from where you Ctrl-clicked");
        // red eye
        QImage eye = blank(200, 200, QColor(205, 170, 150));
        {
            QPainter p(&eye);
            p.setRenderHint(QPainter::Antialiasing);
            p.setBrush(QColor(250, 250, 250)); p.setPen(Qt::NoPen); p.drawEllipse(QPointF(100, 100), 40, 22);
            p.setBrush(QColor(200, 30, 30)); p.drawEllipse(QPointF(100, 100), 14, 14);
            p.setBrush(QColor(255, 255, 255)); p.drawEllipse(QPointF(95, 95), 3, 3);
            p.setBrush(QColor(210, 40, 40)); p.drawEllipse(QPointF(170, 30), 8, 8);    // a red thing elsewhere
        }
        Spot re; re.kind = Spot::RedEye; re.at = QPointF(0.5, 0.5); re.radius = 18.0 / 200; re.softness = 0.3;
        const QImage fixedEye = applyRetouch(eye, {re});
        const Stats pupil0 = statsOf(eye, QRect(96, 100, 8, 8)), pupil1 = statsOf(fixedEye, QRect(96, 100, 8, 8));
        check(pupil1.r < pupil0.r * 0.4 && qRed(fixedEye.pixel(170, 30)) > 190 && statsOf(fixedEye, QRect(65, 95, 6, 6)).light > 240,
              "red eye: the pupil goes dark, the white of the eye and other reds stay", QStringLiteral("red %1 → %2").arg(pupil0.r, 0, 'f', 0).arg(pupil1.r, 0, 'f', 0));
        saved(dir, "redeye-before", eye);
        saved(dir, "redeye-after", fixedEye);
    }

    // ---- auto, histogram, resize ----
    {
        // a flat, blue-cast picture
        QImage dull = texture(400, 300, 5);
        for (int y = 0; y < dull.height(); ++y) {
            QRgb *o = reinterpret_cast<QRgb *>(dull.scanLine(y));
            for (int x = 0; x < dull.width(); ++x)
                o[x] = qRgb(70 + qRed(o[x]) / 3, 80 + qGreen(o[x]) / 3, 110 + qBlue(o[x]) / 3);
        }
        const Recipe a = autoEnhance(dull, 100);
        if (qEnvironmentVariableIsSet("PICENGINE_DEBUG")) {
            const QVariantMap m = a.toMap();
            for (auto it = m.begin(); it != m.end(); ++it) std::printf("  auto %s = %s\n", qPrintable(it.key()), qPrintable(QVariant(it.value()).toString().isEmpty() ? QString::fromUtf8(QJsonDocument::fromVariant(it.value()).toJson(QJsonDocument::Compact)) : it.value().toString()));
        }
        const QImage better = applyTone(dull, a);
        const QList<qreal> h0 = histogram(dull, 64), h1 = histogram(better, 64);
        auto spread = [](const QList<qreal> &h) {
            int lo = 0, hi = 63;
            while (lo < 63 && h[3 * 64 + lo] < 0.01) ++lo;
            while (hi > 0 && h[3 * 64 + hi] < 0.01) --hi;
            return hi - lo;
        };
        const Stats s0 = statsOf(dull), s1 = statsOf(better);
        check(spread(h1) >= spread(h0) * 2.5 && std::abs(s1.b - s1.r) < std::abs(s0.b - s0.r) * 0.6, "auto-enhance stretches the tones and lessens the cast",
              QStringLiteral("spread %1→%2, blue-red %3→%4").arg(spread(h0)).arg(spread(h1)).arg(s0.b - s0.r, 0, 'f', 0).arg(s1.b - s1.r, 0, 'f', 0));
        const Recipe half = autoEnhance(dull, 50);
        check(half.contrast < a.contrast && !half.curveR.isEmpty(), "auto-enhance at 50% is gentler");
        check(h0.size() == 256 && *std::max_element(h0.begin(), h0.end()) == 1.0, "histogram: four channels, the biggest bucket at 1");
        saved(dir, "auto-before", dull);
        saved(dir, "auto-after", better);
        const QImage big = texture(1600, 1200);
        check(resized(big, QSize(400, 300), true).size() == QSize(400, 300) && resized(big, QSize(3200, 2400), true).size() == QSize(3200, 2400), "resize down and up");
        // a fine pattern shrinks to its average (area averaging, no moiré)
        QImage stripes(400, 400, QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < 400; ++y)
            for (int x = 0; x < 400; ++x) stripes.setPixel(x, y, (x % 2) ? qRgb(255, 255, 255) : qRgb(0, 0, 0));
        const Stats small = statsOf(resized(stripes, QSize(100, 100), false));
        check(std::abs(small.light - 127.5) < 6 && small.sd < 6, "shrinking averages fine detail", QStringLiteral("mean %1 sd %2").arg(small.light, 0, 'f', 1).arg(small.sd, 0, 'f', 1));
    }

    // ---- the whole recipe, and its speed ----
    {
        const QImage photo = samplePhoto();
        Recipe r;
        r.exposure = 0.3; r.contrast = 12; r.highlights = -40; r.shadows = 35; r.blacks = -8; r.warmth = 8; r.vibrance = 20;
        r.look = "harbour"; r.lookStrength = 80; r.sharpen = 25; r.vignette = -15; r.straighten = 2.4;
        r.crop = QRectF(0.05, 0.05, 0.9, 0.9);
        clock.start();
        const QImage preview = render(photo, r, 1600);
        const qint64 tPreview = clock.elapsed();
        saved(dir, "photo-before", photo.scaled(1600, 1600, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        saved(dir, "photo-after", preview);
        // 12 MP
        const QImage big = photo.scaled(4032, 3024, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        clock.restart();
        const QImage full = render(big, r);
        const qint64 tFull = clock.elapsed();
        Recipe tone = r;
        tone.sharpen = 0; tone.vignette = 0; tone.straighten = 0; tone.crop = QRectF(); tone.look.clear();
        clock.restart();
        render(big, tone);
        const qint64 tTone = clock.elapsed();
        Recipe dn; dn.noise = 50;
        clock.restart();
        render(big, dn);
        const qint64 tNoise = clock.elapsed();
        std::printf("TIME preview 1600 px: %lld ms; 12 MP all: %lld ms; 12 MP light and colour only: %lld ms; 12 MP less noise: %lld ms\n",
                    qint64(tPreview), qint64(tFull), qint64(tTone), qint64(tNoise));
        check(!full.isNull() && tTone < 1500 && tPreview < 1500, "fast enough", QStringLiteral("preview %1 ms, 12 MP tone %2 ms").arg(tPreview).arg(tTone));
    }

    // ---- saving every kind ----
    {
        const QImage photo = samplePhoto().scaled(640, 480, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QImage seeThrough = photo.convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < 60; ++y)
            for (int x = 0; x < 60; ++x) seeThrough.setPixel(x, y, qRgba(0, 0, 0, 0));
        QStringList avail, missing;
        for (const SaveKind &k : saveKinds()) {
            (k.available ? avail : missing) << k.id;
            if (!k.available) continue;
            SaveOptions o;
            o.kind = k.id;
            o.quality = 85;
            const QString path = QDir(dir).filePath("roundtrip." + k.suffix);
            const QString err = savePicture(k.alpha ? QImage(seeThrough) : photo, path, o);
            QImageReader rd(path);
            const QImage back = rd.read();
            // the reference as it was written: turned into sRGB (the photo is Display P3), ICO at 256 px
            QImage ref = photo;
            if (ref.colorSpace().isValid() && ref.colorSpace() != QColorSpace(QColorSpace::SRgb)) ref = ref.convertedToColorSpace(QColorSpace(QColorSpace::SRgb));
            if (k.id == "ico") ref = ref.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            const bool sizeOk = !back.isNull() && back.size() == ref.size();
            double q = 0;
            if (sizeOk) {
                // compare away from the see-through corner
                const QRect part(80, 80, ref.width() - 100, ref.height() - 100);
                q = psnr(back.copy(part).convertToFormat(QImage::Format_RGB32), ref.copy(part).convertToFormat(QImage::Format_RGB32));
            }
            const double need = k.id == "gif" ? 24 : k.lossy ? 30 : 45;
            bool alphaOk = true;
            if (k.alpha && sizeOk && k.id != "ico") alphaOk = qAlpha(back.pixel(10, 10)) < 20 && qAlpha(back.pixel(200, 200)) > 240;
            check(err.isEmpty() && sizeOk && q >= need && alphaOk, QStringLiteral("save %1 and read it back").arg(k.name),
                  err.isEmpty() ? QStringLiteral("%1 KB, PSNR %2 dB%3").arg(QFileInfo(path).size() / 1024).arg(q, 0, 'f', 1).arg(k.alpha ? (alphaOk ? ", see-through kept" : ", see-through LOST") : "") : err);
            if (k.alpha) {
                // nothing see-through: written without an alpha channel, and it still reads back right
                const QString opath = QDir(dir).filePath("opaque." + k.suffix);
                const QString oerr = savePicture(photo, opath, o);
                const QImage oback = QImageReader(opath).read();
                const bool osize = !oback.isNull() && oback.size() == ref.size();
                const double oq = osize ? psnr(oback, ref) : 0;
                check(oerr.isEmpty() && osize && oq >= need && qAlpha(oback.pixel(10, 10)) == 255, QStringLiteral("save %1 with nothing see-through").arg(k.name),
                      oerr.isEmpty() ? QStringLiteral("%1 KB, PSNR %2 dB").arg(QFileInfo(opath).size() / 1024).arg(oq, 0, 'f', 1) : oerr);
            }
        }
        std::printf("KINDS can write: %s; can't: %s\n", qPrintable(avail.join(' ')), qPrintable(missing.join(' ')));
        // the estimate is close to the real thing
        const QImage big = samplePhoto().scaled(2400, 1800, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        SaveOptions jo;
        jo.kind = "jpeg";
        jo.quality = 82;
        const qint64 real = encode(big, jo).size();
        const QImage sample = big.copy(QRect(big.width() / 2 - 300, big.height() / 2 - 300, 600, 600));
        const qint64 est = estimateSize(sample, big.size(), jo);
        check(est > real / 2 && est < real * 2, "the size estimate is near the real size", QStringLiteral("%1 KB estimated, %2 KB real").arg(est / 1024).arg(real / 1024));
        // GIF with see-through
        const QByteArray gif = encodeGif(seeThrough);
        QImage gifBack;
        gifBack.loadFromData(gif, "GIF");
        check(!gifBack.isNull() && gifBack.size() == seeThrough.size() && qAlpha(gifBack.pixel(5, 5)) == 0, "our GIF writer: readable, see-through kept", QStringLiteral("%1 KB").arg(gif.size() / 1024));
        // P3 picture saved for any screen comes out tagged sRGB
        QImage p3 = photo.copy();
        p3.setColorSpace(QColorSpace(QColorSpace::DisplayP3));
        SaveOptions so;
        so.kind = "png";
        const QString pp = QDir(dir).filePath("p3-to-srgb.png");
        savePicture(p3, pp, so);
        const QImage pBack(pp);
        check(!pBack.colorSpace().isValid() || pBack.colorSpace() == QColorSpace(QColorSpace::SRgb), "Display P3 is turned into sRGB");
        // PNG really compresses (setCompression(1) once wrote it all but raw, 4-6x the original):
        // pixel for pixel, well under the raw size, no alpha channel when nothing is see-through
        QImage pic = samplePhoto().scaled(1600, 1000, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        pic.setColorSpace(QColorSpace(QColorSpace::SRgb));      // compare the very pixels
        so.kind = "png";
        QElapsedTimer pt;
        pt.start();
        const QByteArray png = encode(pic, so);
        const qint64 pngMs = pt.elapsed();
        const qint64 raw = qint64(pic.width()) * pic.height() * 3;
        QImage pngBack;
        pngBack.loadFromData(png, "PNG");
        check(!png.isEmpty() && png.size() < raw * 6 / 10 && !pngBack.isNull() && !pngBack.hasAlphaChannel() && maxDiff(pngBack, pic) == 0 && pngMs < 1500,
              "PNG is compressed, lossless, without alpha when nothing is see-through",
              QStringLiteral("%1 KB, raw %2 KB, %3 ms").arg(png.size() / 1024).arg(raw / 1024).arg(pngMs));
        // a PNG opened and saved again comes out about the size it was (made at zlib's usual level 6)
        const QString origPng = QDir(dir).filePath("png-original.png"), resavedPng = QDir(dir).filePath("png-resaved.png");
        {
            QImageWriter ow(origPng, "png");
            ow.setQuality(30);
            ow.write(pic.convertToFormat(QImage::Format_RGB32));
        }
        const QString resaveErr = savePicture(readPicture(origPng), resavedPng, so);
        const qint64 origSize = QFileInfo(origPng).size(), resavedSize = QFileInfo(resavedPng).size();
        check(resaveErr.isEmpty() && origSize > 0 && resavedSize > 0 && resavedSize < origSize * 13 / 10, "a PNG saved again stays about its size",
              QStringLiteral("%1 KB, was %2 KB").arg(resavedSize / 1024).arg(origSize / 1024));
        // and the size estimate follows the real PNG
        const qint64 pngEst = estimateSize(pic.copy(QRect(pic.width() / 2 - 300, pic.height() / 2 - 300, 600, 600)), pic.size(), so);
        check(pngEst > png.size() / 2 && pngEst < png.size() * 2, "the PNG size estimate is near the real size",
              QStringLiteral("%1 KB estimated, %2 KB real").arg(pngEst / 1024).arg(png.size() / 1024));
    }

    // ---- many at once ----
    {
        const QString in = QDir(dir).filePath("batch-in"), out = QDir(dir).filePath("batch-out");
        QDir(in).removeRecursively();
        QDir(out).removeRecursively();
        QDir().mkpath(in);
        QStringList paths;
        for (int i = 0; i < 4; ++i) {
            const QString p = QDir(in).filePath(QStringLiteral("pic %1.png").arg(i));
            texture(1200 - i * 100, 800, i + 1).save(p);
            paths << p;
        }
        paths << QDir(in).filePath("missing.png");
        BatchJob job;
        job.paths = paths;
        job.folder = out;
        job.pattern = "Trip {n}";
        job.longestSide = 500;
        job.save.kind = "jpeg";
        job.save.quality = 80;
        std::atomic_bool stop{false};
        int calls = 0;
        const BatchResult res = runBatch(job, stop, [&](int, int, const QString &, const QString &) { ++calls; });
        const QImage first(QDir(out).filePath("Trip 01.jpg"));
        check(res.done == 4 && res.failed == 1 && calls == 5 && first.width() == 500, "many at once: four converted, the missing one reported",
              QStringLiteral("%1 done, %2 failed, first %3 px wide").arg(res.done).arg(res.failed).arg(first.width()));
        // from a background thread, as the app runs it (with a 12 MP picture so the engine's own threads work)
        texture(4032, 3024, 9).save(QDir(in).filePath("big.png"));
        BatchJob bg = job;
        bg.paths = {QDir(in).filePath("big.png")};
        bg.folder = QDir(dir).filePath("batch-bg");
        bg.longestSide = 0;
        bg.save.kind = "webp";
        std::atomic_bool keepGoing{false};
        const BatchResult bgRes = QtConcurrent::run([&] { return runBatch(bg, keepGoing, {}); }).result();
        check(bgRes.done == 1, "many at once from a background thread");
        std::atomic_bool stopNow{true};
        check(runBatch(job, stopNow, {}).done == 0, "Stop stops");
    }

    // ---- the samples folder, when there ----
    {
        const QDir samples("/var/tmp/fp-samples");
        if (samples.exists()) {
            int ok = 0, bad = 0;
            QStringList failed;
            for (const QFileInfo &f : samples.entryInfoList(QDir::Files)) {
                QString err;
                const QImage img = readPicture(f.absoluteFilePath(), &err);
                if (img.isNull()) { ++bad; failed << f.fileName(); }
                else ++ok;
            }
            std::printf("SAMPLES read %d, not read %d %s\n", ok, bad, qPrintable(failed.join(' ')));
        }
    }

    std::printf("RESULT %d passed, %d failed\n", g_pass, g_fail);
    return g_fail;
}
}
