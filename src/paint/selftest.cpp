#include "selftest.h"

#include "brush.h"
#include "demo.h"
#include "document.h"
#include "images.h"
#include "ora.h"
#include "pixels.h"
#include "shapes.h"
#include "app.h"
#include "canvas.h"
#include "zirahapp.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QThread>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QXmlStreamReader>
#include <QtCore/private/qzipreader_p.h>
#include <cmath>
#include <functional>
#include <cstdio>

namespace Paint
{
namespace
{
int g_failed = 0, g_passed = 0;

void check(bool ok, const QString &what)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
    std::fflush(stdout);
    (ok ? g_passed : g_failed)++;
}

void section(const char *name)
{
    std::printf("\n-- %s\n", name);
}

QImage solid(QSize s, QColor c)
{
    QImage img(s, QImage::Format_ARGB32_Premultiplied);
    img.fill(c);
    return img;
}

bool near(QRgb a, int r, int g, int b, int tol = 1)
{
    const QRgb u = unpremultiplied(a);
    return std::abs(qRed(u) - r) <= tol && std::abs(qGreen(u) - g) <= tol && std::abs(qBlue(u) - b) <= tol;
}

QString rgb(QRgb p)
{
    const QRgb u = unpremultiplied(p);
    return QStringLiteral("(%1,%2,%3,%4)").arg(qRed(u)).arg(qGreen(u)).arg(qBlue(u)).arg(qAlpha(u));
}

int count(const QImage &mask, int atLeast = 1)
{
    int n = 0;
    for (int y = 0; y < mask.height(); ++y) {
        const uchar *m = mask.constScanLine(y);
        for (int x = 0; x < mask.width(); ++x) n += m[x] >= atLeast;
    }
    return n;
}

int columnHeight(const QImage &mask, int x)
{
    int n = 0;
    for (int y = 0; y < mask.height(); ++y) n += mask.constScanLine(y)[x] > 127;
    return n;
}

int maxIn(const QImage &mask)
{
    int v = 0;
    for (int y = 0; y < mask.height(); ++y)
        for (int x = 0; x < mask.width(); ++x) v = std::max<int>(v, mask.constScanLine(y)[x]);
    return v;
}

// ---- brushes -----------------------------------------------------------------------------------------

void testBrushes(const QString &dir)
{
    section("Brush dabs and pressure");
    BrushSettings s;
    s.preset = brushPreset(QStringLiteral("round"));
    s.size = 10;
    s.softness = 0;
    QImage mask = emptyMask(QSize(120, 60));
    StrokeEngine e;
    e.begin(&mask, s, QPointF(10, 30), 1, false);
    for (int x = 12; x <= 110; x += 2) e.moveTo(QPointF(x, 30), 1);
    e.finish();
    bool solidLine = true;
    for (int x = 12; x <= 108; ++x) solidLine = solidLine && mask.constScanLine(30)[x] == 255;
    check(solidLine, "a round brush lays a line with no gaps between dabs (spacing)");
    check(mask.constScanLine(30 + 8)[60] == 0 && mask.constScanLine(30 + 3)[60] == 255, "a 10 px round brush paints 10 px across, hard edged");
    check(e.dirty().contains(QRect(10, 26, 100, 8)), "the stroke reports the area it changed");

    QImage soft = emptyMask(QSize(60, 60));
    s.preset = brushPreset(QStringLiteral("softround"));
    s.size = 30;
    s.softness = 1;
    e.begin(&soft, s, QPointF(30, 30), 1, false);
    e.finish();
    const int centre = soft.constScanLine(30)[30], ring = soft.constScanLine(30)[30 + 10], edge = soft.constScanLine(30)[30 + 15];
    check(centre > 240 && ring > 0 && ring < centre && edge < ring, QStringLiteral("a soft brush fades from the middle (%1, %2, %3)").arg(centre).arg(ring).arg(edge));

    // Pressure: light at the start, firm at the end
    s.preset = brushPreset(QStringLiteral("round"));
    s.size = 20;
    s.softness = 0;
    s.pressureSize = true;
    s.pressureOpacity = false;
    s.firmness = 0.5;
    QImage pressed = emptyMask(QSize(220, 60));
    e.begin(&pressed, s, QPointF(10, 30), 0.1, true);
    for (int x = 12; x <= 210; x += 2) e.moveTo(QPointF(x, 30), 0.1 + 0.9 * (x - 10) / 200.0);
    e.finish();
    const int thin = columnHeight(pressed, 30), thick = columnHeight(pressed, 190);
    check(thin < thick && thick >= 15, QStringLiteral("harder pressing makes a wider stroke (%1 px, then %2 px)").arg(thin).arg(thick));

    s.pressureSize = false;
    s.pressureOpacity = true;
    QImage faint = emptyMask(QSize(60, 60)), strong = emptyMask(QSize(60, 60));
    e.begin(&faint, s, QPointF(30, 30), 0.2, true);
    e.finish();
    e.begin(&strong, s, QPointF(30, 30), 1.0, true);
    e.finish();
    check(maxIn(faint) < maxIn(strong) && maxIn(strong) == 255, QStringLiteral("harder pressing makes a stronger stroke (%1, then %2)").arg(maxIn(faint)).arg(maxIn(strong)));

    check(pressureCurve(0.5, 0.0) > 0.6 && pressureCurve(0.5, 1.0) < 0.4 && std::abs(pressureCurve(0.5, 0.5) - 0.5) < 1e-9,
          "Light hand gets more from soft pressure than Firm hand");
    check(std::abs(pressureCurve(1, 0) - 1) < 1e-9 && std::abs(pressureCurve(1, 1) - 1) < 1e-9 && pressureCurve(0, 0.3) == 0,
          "both hands reach a full stroke at full pressure, nothing at none");

    // A mouse paints at full pressure whatever the settings
    s.pressureSize = s.pressureOpacity = true;
    QImage mouse = emptyMask(QSize(60, 60));
    e.begin(&mouse, s, QPointF(30, 30), 0.1, false);
    e.finish();
    check(maxIn(mouse) == 255 && columnHeight(mouse, 30) >= 19, "a mouse stroke ignores pressure");

    // Every preset draws its tile
    QImage sheet(4 * 176, 2 * 80, QImage::Format_ARGB32_Premultiplied);
    sheet.fill(Qt::white);
    QPainter p(&sheet);
    bool allDraw = true;
    for (int i = 0; i < brushPresets().size(); ++i) {
        const BrushPreset &b = brushPresets()[i];
        const QImage tile = brushTile(b, QSize(176, 80), b.tileColour);
        int ink = 0;
        for (int y = 0; y < tile.height(); ++y)
            for (int x = 0; x < tile.width(); ++x) ink += qAlpha(tile.pixel(x, y)) > 30;
        allDraw = allDraw && ink > 60;
        p.drawImage((i % 4) * 176, (i / 4) * 80, tile);
    }
    p.end();
    sheet.save(dir + QStringLiteral("/brushes.png"));
    check(allDraw && brushPresets().size() == 8, "all eight brushes draw their stroke (brushes.png)");
}

// ---- fills and the wand -------------------------------------------------------------------------------

void testFills()
{
    section("Flood fill and the magic wand");
    QImage img = solid(QSize(100, 80), Qt::white);
    {
        QPainter p(&img);
        p.fillRect(QRect(20, 20, 30, 20), QColor(220, 0, 0));
        p.fillRect(QRect(70, 50, 10, 10), QColor(220, 0, 0));
    }
    const QImage outside = floodMask(img, QPoint(5, 5), 0, Reach::Contiguous);
    check(count(outside) == 100 * 80 - 600 - 100, "the bucket fills the white around the red squares, not them");
    const QImage inside = floodMask(img, QPoint(25, 25), 0, Reach::Contiguous);
    check(count(inside) == 600, "inside a square it fills just that square");
    const QImage everywhere = floodMask(img, QPoint(25, 25), 0, Reach::Everywhere);
    check(count(everywhere) == 700, "same colour anywhere takes both red squares");

    // A gradient: tolerance decides how far from the clicked colour it reaches
    QImage grad(QSize(20, 256), QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 20; ++x) grad.setPixel(x, y, qRgb(y, y, y));
    const QImage band = floodMask(grad, QPoint(5, 100), 10, Reach::Contiguous);
    const int rows = count(band) / 20;
    check(rows == 2 * (10 * 255 / 100) + 1, QStringLiteral("tolerance 10 reaches 25 levels either side of the clicked grey (%1 rows)").arg(rows));

    // The wand spreads through gentle changes and stops at an edge
    {
        QPainter p(&grad);
        p.fillRect(QRect(0, 180, 20, 6), QColor(255, 0, 0));
    }
    const QImage wand = floodMask(grad, QPoint(5, 10), 32, Reach::Spread);
    const int wandRows = count(wand) / 20;
    check(wandRows == 180, QStringLiteral("the magic wand takes the whole gradient above the red bar (%1 rows of 180)").arg(wandRows));
    const QImage seedOnly = floodMask(grad, QPoint(5, 10), 32, Reach::Contiguous);
    check(count(seedOnly) / 20 < 100, "the bucket at the same tolerance stops sooner, comparing with the clicked colour");
    const QImage anywhere = floodMask(grad, QPoint(5, 182), 0, Reach::Everywhere);
    check(count(anywhere) == 6 * 20, "same colour with nothing else red takes just the bar");

    // Through the Document: fill paints the colour into the layer, one undo step
    Document d;
    d.reset(QSize(100, 80), Qt::white, QStringLiteral("Background"));
    d.selectRect(QRect(0, 0, 50, 80));
    const int steps = d.undoCount();
    d.fillAt(QPoint(10, 10), QColor(0, 0, 255), 10, 1.0);
    check(d.undoCount() == steps + 1 && near(d.layers()[0].image.pixel(10, 10), 0, 0, 255) && near(d.layers()[0].image.pixel(80, 10), 255, 255, 255),
          "a fill keeps inside the selection");
}

// ---- blend modes ----------------------------------------------------------------------------------------

void testBlends(const QString &dir)
{
    section("Blend modes, against pixels worked out by hand");
    // Backdrop (200, 100, 50) and source (100, 150, 200), both opaque. By hand,
    // in 0..1 with cb the backdrop and cs the source:
    //   Multiply  cb·cs                     → 78.4, 58.8, 39.2
    //   Screen    cb + cs − cb·cs           → 221.6, 191.2, 210.8
    //   Overlay   cb ≤ ½ ? 2·cb·cs : 1 − 2(1−cb)(1−cs)  → 188.2, 117.6, 78.4
    //   Darken / Lighten                    → 100, 100, 50 / 200, 150, 200
    //   Add       cb + cs, at most 1        → 255, 250, 250
    //   Colour    the source's hue and saturation at the backdrop's lightness:
    //             Lum(b) = .3·200 + .59·100 + .11·50 = 124.5, Lum(s) = 140.5,
    //             so the source moves down 16 → 84, 134, 184
    const QRgb b = qRgb(200, 100, 50), s = qRgb(100, 150, 200);
    struct Case { Blend mode; int r, g, bl; };
    const Case cases[] = {
        {Blend::Normal, 100, 150, 200}, {Blend::Multiply, 78, 59, 39}, {Blend::Screen, 222, 191, 211},
        {Blend::Overlay, 188, 118, 78}, {Blend::Darken, 100, 100, 50}, {Blend::Lighten, 200, 150, 200},
        {Blend::Colour, 84, 134, 184}, {Blend::Add, 255, 250, 250},
    };
    for (const Case &c : cases) {
        const QRgb out = blendPixel(b, s, c.mode, 1.f);
        check(near(out, c.r, c.g, c.bl) && qAlpha(out) == 255,
              QStringLiteral("%1: %2, by hand (%3,%4,%5)").arg(blendId(c.mode), rgb(out)).arg(c.r).arg(c.g).arg(c.bl));
    }
    // Layer opacity: half of the mode's result over half of the backdrop
    //   Normal at 50%: (150, 125, 125); Multiply at 50%: 139.2, 79.4, 44.6
    check(near(blendPixel(b, s, Blend::Normal, 0.5f), 150, 125, 125), "Normal at 50% opacity: halfway (150,125,125)");
    check(near(blendPixel(b, s, Blend::Multiply, 0.5f), 139, 79, 45), QStringLiteral("Multiply at 50%: %1, by hand (139,79,45)").arg(rgb(blendPixel(b, s, Blend::Multiply, 0.5f))));
    // Over nothing every mode is just the layer
    bool overNothing = true;
    for (Blend m : allBlends()) overNothing = overNothing && near(blendPixel(0, s, m, 1.f), 100, 150, 200) && qAlpha(blendPixel(0, s, m, 1.f)) == 255;
    check(overNothing, "over a see-through backdrop every mode shows the layer as it is");
    // A see-through layer pixel changes nothing
    bool clearSource = true;
    for (Blend m : allBlends()) clearSource = clearSource && blendPixel(b, 0, m, 1.f) == b;
    check(clearSource, "a see-through layer pixel leaves the backdrop alone in every mode");
    // Half see-through backdrop, Screen: a = .5 + 1 − .5 = 1;
    // colour = s(1 − .5) + b·(1 − 1) + 1·.5·screen(cb, cs) with b premultiplied
    const QRgb halfB = qPremultiply(qRgba(200, 100, 50, 128));
    const QRgb hs = blendPixel(halfB, s, Blend::Screen, 1.f);
    // By hand (alpha 128/255 = .502): R = 100(.498) + 221.6(.502) = 161.0, G = 150(.498) + 191.2(.502) = 170.7, B = 200(.498) + 210.8(.502) = 205.4
    check(qAlpha(hs) == 255 && near(hs, 161, 171, 205), QStringLiteral("Screen over a half see-through backdrop: %1, by hand (161,171,205)").arg(rgb(hs)));

    // Whole layers through the document
    Document d;
    d.reset(QSize(4, 4), QColor(200, 100, 50), QStringLiteral("Below"));
    Layer top;
    top.name = QStringLiteral("Top");
    top.image = solid(QSize(4, 4), QColor(100, 150, 200));
    top.blend = Blend::Multiply;
    d.addLayerWith(top, 1, QStringLiteral("add"));
    check(near(d.composite().pixel(1, 1), 78, 59, 39), "the picture as shown mixes a Multiply layer");
    Layer hidden = top;
    hidden.id = 0;
    hidden.visible = false;
    hidden.blend = Blend::Normal;
    hidden.image = solid(QSize(4, 4), Qt::black);
    d.addLayerWith(hidden, 2, QStringLiteral("add"));
    check(near(d.composite().pixel(1, 1), 78, 59, 39), "a hidden layer doesn't show");

    QImage tiles(8 * 116, 80, QImage::Format_ARGB32_Premultiplied);
    tiles.fill(Qt::white);
    QPainter p(&tiles);
    for (int i = 0; i < allBlends().size(); ++i) p.drawImage(i * 116, 0, blendTile(blendId(allBlends()[i]), QSize(116, 80)));
    p.end();
    tiles.save(dir + QStringLiteral("/blend-modes.png"));
    check(blendTile(QStringLiteral("screen"), QSize(58, 40)).pixel(29, 8) != blendTile(QStringLiteral("multiply"), QSize(58, 40)).pixel(29, 8),
          "the blend pictures differ by mode (blend-modes.png)");
}

// ---- selections -------------------------------------------------------------------------------------------

void testSelections()
{
    section("Selections");
    Document d;
    d.reset(QSize(100, 100), Qt::white, QStringLiteral("Background"));
    d.selectRect(QRect(20, 20, 40, 30));
    const QImage &m = d.selectionMask();
    check(d.hasSelection() && m.constScanLine(25)[25] == 255 && m.constScanLine(10)[10] == 0 && count(m, 255) == 1200,
          "a rectangle selects exactly its 40 × 30 pixels");
    check(d.selectionBounds() == QRect(20, 20, 40, 30), "its bounds are the rectangle");
    check(!d.selectionOutline().isEmpty(), "it has an outline for the marching ants");

    d.setFeather(4);
    const int edge = d.selectionMask().constScanLine(35)[20], deep = d.selectionMask().constScanLine(35)[40];
    check(edge > 20 && edge < 235 && deep == 255, QStringLiteral("a 4 px soft edge fades across the border (%1 at the edge, %2 inside)").arg(edge).arg(deep));
    d.setFeather(0);

    // Painting only changes what's selected
    BrushSettings b;
    b.preset = brushPreset(QStringLiteral("round"));
    b.size = 12;
    d.beginStroke(b, Qt::black, false, QPointF(5, 35), 1, false);
    for (int x = 6; x <= 95; ++x) d.strokeTo(QPointF(x, 35), 1);
    d.endStroke();
    const QImage &l = d.layers()[0].image;
    check(near(l.pixel(40, 35), 0, 0, 0) && near(l.pixel(10, 35), 255, 255, 255) && near(l.pixel(80, 35), 255, 255, 255),
          "a stroke across the picture only paints inside the selection");

    d.invertSelection();
    check(d.selectionMask().constScanLine(25)[25] == 0 && d.selectionMask().constScanLine(5)[5] == 255, "Everything else turns the selection inside out");
    d.undo();
    check(d.selectionMask().constScanLine(25)[25] == 255, "undo brings the selection back");

    QPolygonF tri{{10, 90}, {90, 90}, {50, 10}};
    d.selectPolygon(tri);
    const int area = count(d.selectionMask(), 128);
    check(std::abs(area - 3200) < 120, QStringLiteral("a lasso selects the triangle's 3200 pixels (%1)").arg(area));

    d.deselect();
    check(!d.hasSelection(), "select nothing clears it");
    d.undo();
    check(d.hasSelection(), "and undo brings it back");

    // The wand's outline is traced, holes and all
    QImage ring = emptyMask(QSize(60, 60));
    {
        QPainter p(&ring);
        p.fillRect(QRect(10, 10, 40, 40), QColor(0, 0, 0, 255));
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        p.fillRect(QRect(25, 25, 10, 10), Qt::transparent);
    }
    Document w;
    w.reset(QSize(60, 60), Qt::white, QStringLiteral("Background"));
    w.selectMask(ring, QStringLiteral("wand"));
    const QPainterPath o = w.selectionOutline();
    check(o.contains(QPointF(15, 15)) && !o.contains(QPointF(30, 30)) && !o.contains(QPointF(5, 5)), "a traced outline keeps the hole");
}

// ---- adjust and filters ---------------------------------------------------------------------------------

void testAdjustAndFilters(const QString &dir)
{
    section("Adjust and filters");
    const QRect all(0, 0, 4, 4);
    auto one = [&](QColor c, const Adjust &a) { return adjusted(solid(QSize(4, 4), c), a, all).pixel(1, 1); };
    Adjust a;
    a.brightness = 20;   // + 20% of the range: 128 → 128 + 51 = 179
    check(near(one(QColor(128, 128, 128), a), 179, 179, 179), QStringLiteral("brightness +20 lifts mid grey to 179 (%1)").arg(rgb(one(QColor(128, 128, 128), a))));
    a = Adjust();
    a.contrast = 25;     // doubles the distance from the middle: (160/255 − ½)·2 + ½ → 192.5
    check(near(one(QColor(160, 160, 160), a), 193, 193, 193), QStringLiteral("contrast +25 pushes 160 out to 193 (%1)").arg(rgb(one(QColor(160, 160, 160), a))));
    a = Adjust();
    a.hue = 120;
    check(near(one(QColor(255, 0, 0), a), 0, 255, 0), "Colour +120° turns red into green");
    a = Adjust();
    a.saturation = -100;
    check(near(one(QColor(255, 0, 0), a), 128, 128, 128), "Colour strength −100% turns red into its grey");
    a = Adjust();
    a.black = 50;
    a.white = 200;       // (125 − 50) / 150 = ½ → 128
    check(near(one(QColor(125, 125, 125), a), 128, 128, 128), "levels 50 to 200 put 125 in the middle");
    check(Adjust().isIdentity() && one(QColor(37, 90, 201), Adjust()) == qRgb(37, 90, 201), "no adjustment changes nothing");

    // Only the selection, through the document
    Document d;
    d.reset(QSize(40, 40), QColor(100, 100, 100), QStringLiteral("Background"));
    d.selectRect(QRect(0, 0, 20, 40));
    Adjust bright;
    bright.brightness = 50;
    d.setPreview(d.adjustedLayer(bright));
    check(d.previewing() && near(d.composite().pixel(5, 5), 228, 228, 228) && near(d.composite().pixel(30, 5), 100, 100, 100),
          "the preview shows the change in the selection only");
    check(near(d.layers()[0].image.pixel(5, 5), 100, 100, 100), "the layer stays as it was until Keep it");
    check(near(d.compositeBefore().pixel(5, 5), 100, 100, 100), "before and after: the before side is the picture as it was");
    d.applyPreview(QStringLiteral("Adjust"));
    check(!d.previewing() && near(d.layers()[0].image.pixel(5, 5), 228, 228, 228), "Keep it puts the change in the layer");
    d.undo();
    check(near(d.layers()[0].image.pixel(5, 5), 100, 100, 100), "and one undo takes it away");

    // Histogram: a picture half black, half white has two peaks
    QImage halves = solid(QSize(10, 10), Qt::black);
    {
        QPainter p(&halves);
        p.fillRect(QRect(5, 0, 5, 10), Qt::white);
    }
    const QList<qreal> h = histogram(halves, QImage(), 51);
    check(std::abs(h.first() - 0.5) < 1e-6 && std::abs(h.last() - 0.5) < 1e-6, "the histogram finds the black half and the white half");

    // Filters
    QImage dot = solid(QSize(21, 21), Qt::black);
    dot.setPixel(10, 10, qRgb(255, 255, 255));
    const QImage blurred = filtered(dot, Filter::Blur, 4, dot.rect());
    check(qRed(blurred.pixel(10, 10)) < 255 && qRed(blurred.pixel(11, 10)) > 0 && qRed(blurred.pixel(10, 10)) >= qRed(blurred.pixel(13, 10)),
          "blur spreads a bright dot to its neighbours");
    QImage grad(QSize(16, 16), QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) grad.setPixel(x, y, qRgb(x * 16, y * 16, 100));
    const QImage px = filtered(grad, Filter::Pixelate, 4, grad.rect());
    // The block at 0,0 averages x = 0..3 (0, 16, 32, 48 → 24) and y the same
    check(px.pixel(0, 0) == px.pixel(3, 3) && px.pixel(0, 0) != px.pixel(4, 0) && near(px.pixel(1, 2), 24, 24, 100),
          "pixelate makes 4 px blocks of their average colour (24, 24, 100)");
    QImage edgeImg = solid(QSize(20, 10), QColor(100, 100, 100));
    {
        QPainter p(&edgeImg);
        p.fillRect(QRect(10, 0, 10, 10), QColor(160, 160, 160));
    }
    const QImage sharp = filtered(edgeImg, Filter::Sharpen, 100, edgeImg.rect());
    check(qRed(sharp.pixel(9, 5)) < 100 && qRed(sharp.pixel(10, 5)) > 160 && qRed(sharp.pixel(2, 5)) == 100,
          "sharpen deepens both sides of an edge and leaves flat parts alone");
    const QImage grain = filtered(solid(QSize(40, 40), QColor(128, 128, 128)), Filter::Grain, 50, QRect(0, 0, 40, 40));
    long sum = 0;
    int changed = 0;
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 40; ++x) {
            sum += qRed(grain.pixel(x, y));
            changed += qRed(grain.pixel(x, y)) != 128;
        }
    check(changed > 1200 && std::abs(sum / 1600.0 - 128) < 4, QStringLiteral("grain speckles the picture and keeps its brightness (mean %1)").arg(sum / 1600.0, 0, 'f', 1));
    check(filtered(solid(QSize(40, 40), QColor(128, 128, 128)), Filter::Grain, 50, QRect(0, 0, 40, 40)) == grain, "grain is the same each time");

    // A filter in the selection only
    const Picture demo = eveningLake();
    Document lake;
    lake.load(demo.size, demo.layers, 1);
    lake.selectRect(QRect(180, 170, 160, 120));
    const QImage hills = lake.filteredLayer(Filter::Pixelate, 20);
    lake.setPreview(hills);
    const QImage shown = lake.composite().copy();
    shown.save(dir + QStringLiteral("/filter-pixelate.png"));
    // Blocks of 20 lined up with the selection's corner (180, 170): 250..269 is one row of them
    // and the block at 220, 190 straddles the ridge: the sky there was empty, now it's part hill
    const QImage &before = lake.layers()[1].image;
    check(hills.pixel(190, 260) == hills.pixel(199, 269) && hills.pixel(221, 191) == hills.pixel(238, 208) && hills.pixel(221, 191) != before.pixel(221, 191)
              && hills.pixel(100, 260) == before.pixel(100, 260) && shown.pixel(100, 260) == lake.compositeBefore().pixel(100, 260),
          "pixelate on the Hills layer: 20 px blocks inside the selection, nothing outside (filter-pixelate.png)");
    lake.clearPreview();
    check(!lake.previewing() && lake.composite().pixel(190, 260) == lake.compositeBefore().pixel(190, 260), "Cancel leaves the picture as it was");
}

// ---- undo -------------------------------------------------------------------------------------------------

void testUndo()
{
    section("Undo and redo");
    Document d;
    d.reset(QSize(400, 300), Qt::white, QStringLiteral("Background"));
    const QImage before = d.layers()[0].image.copy();
    BrushSettings b;
    b.preset = brushPreset(QStringLiteral("round"));
    b.size = 10;
    d.beginStroke(b, Qt::red, false, QPointF(50, 50), 1, false);
    for (int i = 1; i <= 40; ++i) d.strokeTo(QPointF(50 + i * 2, 50 + i), 1);
    d.endStroke();
    const QImage after = d.layers()[0].image.copy();
    check(after != before && d.canUndo(), "a stroke is one step to undo");
    check(d.undoLabel() == QStringLiteral("Brush stroke"), "named for what it was");
    d.undo();
    check(d.layers()[0].image == before && d.canRedo(), "undo puts every pixel back");
    d.redo();
    check(d.layers()[0].image == after, "redo paints it again");
    d.undo();
    d.redo();
    check(d.layers()[0].image == after, "and again, the same");

    // What undo keeps: the stroke's rectangle, not the whole layer
    Document probe;
    probe.reset(QSize(1000, 1000), Qt::white, QStringLiteral("Background"));
    probe.beginStroke(b, Qt::red, false, QPointF(10, 10), 1, false);
    probe.strokeTo(QPointF(40, 30), 1);
    probe.endStroke();
    check(probe.historyBytes() > 0 && probe.historyBytes() < 1000 * 1000 * 4 / 100,
          QStringLiteral("a small stroke keeps a %1 KB patch, not the 4 MB layer").arg(probe.historyBytes() / 1024));
    probe.addLayer(QStringLiteral("x"));
    probe.undo();
    check(probe.layers().size() == 1, "adding a layer undoes");

    // Layers
    d.addLayer(QStringLiteral("Two"));
    d.addLayer(QStringLiteral("Three"));
    check(d.layers().size() == 3 && d.layers()[2].name == QStringLiteral("Three") && d.currentIndex() == 2, "new layers go above the current one");
    d.moveLayer(2, 0);
    check(d.layers()[0].name == QStringLiteral("Three"), "a layer can be moved down");
    d.undo();
    check(d.layers()[2].name == QStringLiteral("Three"), "and the move undone");
    LayerProps p = Document::propsOf(d.layers()[1]);
    p.opacity = 0.4;
    p.blend = Blend::Screen;
    p.visible = false;
    d.setProps(1, p, QStringLiteral("props"));
    check(d.layers()[1].opacity == 0.4 && d.layers()[1].blend == Blend::Screen && !d.layers()[1].visible, "opacity, blend mode and hiding");
    d.undo();
    check(d.layers()[1].opacity == 1 && d.layers()[1].blend == Blend::Normal && d.layers()[1].visible, "undo returns them");
    d.dragOpacity(1, 0.7, false);
    d.dragOpacity(1, 0.5, false);
    d.dragOpacity(1, 0.3, true);
    d.undo();
    check(d.layers()[1].opacity == 1, "an opacity drag is one undo step");

    // Join down
    Document j;
    j.reset(QSize(10, 10), QColor(200, 100, 50), QStringLiteral("Below"));
    Layer top;
    top.name = QStringLiteral("Top");
    top.image = solid(QSize(10, 10), Qt::transparent);
    {
        QPainter p(&top.image);
        p.fillRect(QRect(0, 0, 5, 10), QColor(100, 150, 200));
    }
    top.blend = Blend::Multiply;
    j.addLayerWith(top, 1, QStringLiteral("add"));
    const QImage shown = j.composite().copy();
    j.joinDown();
    check(j.layers().size() == 1 && near(j.layers()[0].image.pixel(2, 2), 78, 59, 39) && near(j.layers()[0].image.pixel(8, 2), 200, 100, 50),
          "join down mixes the layer into the one below, in its mode");
    check(j.composite() == shown, "the picture looks the same after joining");
    j.undo();
    check(j.layers().size() == 2 && near(j.layers()[0].image.pixel(2, 2), 200, 100, 50), "undo splits them again");

    // Delete, crop
    j.deleteLayer();
    check(j.layers().size() == 1, "delete a layer");
    check(!j.deleteLayer(), "the last layer stays");
    j.undo();
    check(j.layers().size() == 2, "undo brings the deleted layer back");
    j.crop(QRect(2, 2, 5, 4));
    check(j.size() == QSize(5, 4) && j.layers()[0].image.size() == QSize(5, 4), "crop makes every layer smaller");
    j.undo();
    check(j.size() == QSize(10, 10) && near(j.layers()[1].image.pixel(0, 0), 100, 150, 200), "and undo brings the edges back");

    // Move with a selection, and Turn or resize
    Document m;
    m.reset(QSize(100, 100), Qt::transparent, QStringLiteral("L"));
    {
        QImage img(QSize(100, 100), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        p.fillRect(QRect(10, 10, 20, 20), Qt::blue);
        p.end();
        m.load(QSize(100, 100), {Layer{0, QStringLiteral("L"), img}}, 0);
    }
    m.selectRect(QRect(10, 10, 20, 20));
    m.lift();
    m.setFloatTransform(QTransform::fromTranslate(50, 0));
    m.dropFloat(true, QStringLiteral("Move"));
    check(near(m.layers()[0].image.pixel(65, 15), 0, 0, 255) && qAlpha(m.layers()[0].image.pixel(15, 15)) == 0 && m.selectionBounds().left() == 60,
          "moving the selection moves its pixels and the selection with them");
    m.undo();
    check(near(m.layers()[0].image.pixel(15, 15), 0, 0, 255) && qAlpha(m.layers()[0].image.pixel(65, 15)) == 0, "undo puts them back");
    m.lift();
    QTransform t;
    t.translate(20, 20);
    t.scale(2, 2);
    t.translate(-20, -20);
    m.setFloatTransform(t);
    m.dropFloat(true, QStringLiteral("Turn or resize"));
    // Twice the size around its corner at 20, 20: from 0, 0 to 40, 40
    check(near(m.layers()[0].image.pixel(35, 35), 0, 0, 255) && qAlpha(m.layers()[0].image.pixel(45, 45)) == 0 && m.selectionBounds().width() >= 39,
          QStringLiteral("resizing doubles the selected square (the selection now %1 px across)").arg(m.selectionBounds().width()));
}

// ---- OpenRaster ----------------------------------------------------------------------------------------------

void testOra(const QString &dir)
{
    section("OpenRaster files");
    const Picture demo = eveningLake();
    Document d;
    d.load(demo.size, demo.layers, demo.current);
    const QString path = dir + QStringLiteral("/Evening lake.ora");
    QFile::remove(path);
    Picture out{d.size(), d.layers(), d.currentIndex(), {{"colour", "#FBCFE8"}}};
    QString error;
    check(Ora::write(path, out, d.flattened(), &error), QStringLiteral("writes Evening lake.ora %1").arg(error));
    d.flattened().save(dir + QStringLiteral("/demo.png"));

    // As a reader of the spec sees it
    QFile f(path);
    f.open(QIODevice::ReadOnly);
    const QByteArray bytes = f.readAll();
    f.close();
    const auto u16 = [&](int at) { return int(uchar(bytes[at])) | (int(uchar(bytes[at + 1])) << 8); };
    check(bytes.startsWith("PK\x03\x04") && u16(8) == 0 && bytes.mid(30, 8) == "mimetype" && bytes.mid(38, 16) == "image/openraster",
          "mimetype is the first file, stored, “image/openraster” at byte 38");
    QZipReader zip(path);
    const QByteArray stack = zip.fileData(QStringLiteral("stack.xml"));
    QXmlStreamReader x(stack);
    int w = 0, h = 0, layers = 0;
    bool srcOk = true, opsOk = true, attrsOk = true;
    const QStringList ops{"svg:src-over", "svg:multiply", "svg:screen", "svg:overlay", "svg:darken", "svg:lighten", "svg:color", "svg:plus"};
    while (!x.atEnd()) {
        x.readNext();
        if (!x.isStartElement()) continue;
        const auto a = x.attributes();
        if (x.name() == QLatin1String("image")) {
            w = a.value(QStringLiteral("w")).toInt();
            h = a.value(QStringLiteral("h")).toInt();
        } else if (x.name() == QLatin1String("layer")) {
            ++layers;
            QImage part;
            srcOk = srcOk && part.loadFromData(zip.fileData(a.value(QStringLiteral("src")).toString()), "PNG");
            opsOk = opsOk && ops.contains(a.value(QStringLiteral("composite-op")).toString());
            const double op = a.value(QStringLiteral("opacity")).toDouble();
            const QString vis = a.value(QStringLiteral("visibility")).toString();
            attrsOk = attrsOk && op >= 0 && op <= 1 && (vis == QLatin1String("visible") || vis == QLatin1String("hidden")) && a.hasAttribute(QStringLiteral("x"));
        }
    }
    check(!x.hasError() && w == 800 && h == 500 && layers == 6, "stack.xml: an <image> 800 × 500 with six <layer>s");
    check(srcOk && opsOk && attrsOk, "every layer's PNG is in the zip; opacity, visibility and composite-op as the spec names them");
    QImage merged, thumb;
    merged.loadFromData(zip.fileData(QStringLiteral("mergedimage.png")));
    thumb.loadFromData(zip.fileData(QStringLiteral("Thumbnails/thumbnail.png")));
    check(merged.size() == QSize(800, 500) && thumb.width() <= 256 && thumb.height() <= 256 && !thumb.isNull(),
          "mergedimage.png at full size, a thumbnail within 256 × 256");
    const QImage mergedPre = merged.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    check(near(mergedPre.pixel(400, 100), qRed(unpremultiplied(d.flattened().pixel(400, 100))), qGreen(unpremultiplied(d.flattened().pixel(400, 100))),
               qBlue(unpremultiplied(d.flattened().pixel(400, 100)))),
          "the merged picture is the picture as shown");

    // Back again
    Picture in;
    check(Ora::read(path, &in, &error), QStringLiteral("reads it back %1").arg(error));
    bool same = in.size == d.size() && in.layers.size() == d.layers().size();
    for (int i = 0; same && i < in.layers.size(); ++i) {
        const Layer &a = in.layers[i], &b = d.layers()[i];
        same = a.name == b.name && std::abs(a.opacity - b.opacity) < 0.001 && a.blend == b.blend && a.visible == b.visible && a.locked == b.locked;
    }
    check(same, "names, order, opacity, blend modes, hidden and locked come back");
    check(in.current == d.currentIndex() && in.extra.value(QStringLiteral("colour")).toString() == QStringLiteral("#FBCFE8"),
          "the chosen layer and Paint's own settings come back");
    bool pixels = same;
    for (int i = 0; pixels && i < in.layers.size(); ++i) {
        const QImage &a = in.layers[i].image, &b = d.layers()[i].image;
        for (int y = 0; pixels && y < a.height(); y += 7)
            for (int x = 0; pixels && x < a.width(); x += 7) {
                const QRgb pa = unpremultiplied(a.pixel(x, y)), pb = unpremultiplied(b.pixel(x, y));
                if (qAlpha(pa) != qAlpha(pb)) pixels = false;
                else if (qAlpha(pa) > 8 && (std::abs(qRed(pa) - qRed(pb)) > 3 || std::abs(qGreen(pa) - qGreen(pb)) > 3 || std::abs(qBlue(pa) - qBlue(pb)) > 3))
                    pixels = false;
            }
    }
    check(pixels, "every layer's pixels come back");

    // A file from another app: layers placed by x and y, in a group, no mimetype trouble
    check(fileKindOf(QStringLiteral("a.ORA")) == QStringLiteral("ora") && fileKindOf(QStringLiteral("b.jpeg")) == QStringLiteral("jpeg")
              && fileKindOf(QStringLiteral("c.txt")).isEmpty(), "pictures are known by their names' endings");

    section("PNG, JPEG and WebP");
    const QImage flat = d.flattened();
    for (const QString &kind : {QStringLiteral("png"), QStringLiteral("jpeg"), QStringLiteral("webp")}) {
        if (!canWrite(kind)) {
            std::printf("skip  %s: this system's Qt has no writer for it (qt6-image-formats-plugins)\n", qPrintable(kind));
            continue;
        }
        const QString p = dir + QStringLiteral("/Evening lake.") + suffixFor(kind);
        check(writeFlat(p, kind, flat, &error), QStringLiteral("exports %1, the layers joined").arg(kind));
        Picture back;
        check(readFlat(p, QStringLiteral("Background"), &back, &error) && back.layers.size() == 1 && back.size == QSize(800, 500),
              QStringLiteral("and opens it as one layer"));
        const QRgb a = unpremultiplied(back.layers[0].image.pixel(400, 450)), b = unpremultiplied(flat.pixel(400, 450));
        const int tol = kind == QLatin1String("png") ? 0 : 12;
        check(std::abs(qRed(a) - qRed(b)) <= tol && std::abs(qGreen(a) - qGreen(b)) <= tol && std::abs(qBlue(a) - qBlue(b)) <= tol,
              QStringLiteral("%1 keeps the colours").arg(kind));
    }
}

// ---- tidy shapes ------------------------------------------------------------------------------------------------

void testTidy(const QString &dir)
{
    section("Tidy shapes");
    Document d;
    d.reset(QSize(400, 200), QColor(30, 16, 51), QStringLiteral("Background"));
    const QImage blank = d.layers()[0].image.copy();
    BrushSettings b;
    b.preset = brushPreset(QStringLiteral("round"));
    b.size = 8;
    const QList<QPointF> rough = wobblyCircle(QPointF(200, 92), 36);
    d.beginStroke(b, QColor(0xFB, 0xCF, 0xE8), false, rough.first(), 1, false);
    for (int i = 1; i < rough.size(); ++i) d.strokeTo(rough[i], 1);
    const ZirahDraw::Shapes::Result shape = ZirahDraw::Shapes::recognize(d.strokePoints());
    check(shape.recognized && shape.name == QStringLiteral("circle"), QStringLiteral("a wobbly round stroke is found to be a circle (%1)").arg(shape.name));
    const QImage roughLayer = d.layers()[0].image.copy();
    check(d.tidyStroke(shape, ShapeFill::Both, Qt::white), "and tidied into one");
    d.strokeTo(QPointF(300, 150), 1);   // the pen moves on after the tidy: nothing more is drawn
    d.endStroke();
    const QImage tidy = d.layers()[0].image.copy();
    tidy.save(dir + QStringLiteral("/tidy-circle.png"));
    // The clean circle: its outline at the recognised radius all round, filled white
    ZirahDraw::Mark mark;
    mark.kind = shape.kind;
    mark.points = shape.points;
    const QRectF box = ZirahDraw::boxRect(mark);
    const qreal r = (box.width() + box.height()) / 4;
    int onRing = 0;
    for (int i = 0; i < 36; ++i) {
        const qreal a = i * 10 * M_PI / 180;
        const QPointF p = box.center() + QPointF(std::cos(a), std::sin(a)) * r;
        onRing += near(tidy.pixel(p.toPoint()), 0xFB, 0xCF, 0xE8, 6);
    }
    check(onRing >= 34, QStringLiteral("the outline runs all the way round in the brush's colour (%1 of 36 points)").arg(onRing));
    check(near(tidy.pixel(box.center().toPoint()), 255, 255, 255), "Both: filled with the second colour");
    check(near(tidy.pixel(300, 150), 30, 16, 51), "nothing drawn after the tidy");
    check(d.undoCount() == 2 && d.undoLabel() == QStringLiteral("Tidy shape"), "two steps: the rough stroke, then its tidying");
    d.undo();
    check(d.layers()[0].image == roughLayer, "one undo brings the rough one back, exactly");
    d.undo();
    check(d.layers()[0].image == blank, "a second undo takes the stroke away");
    d.redo();
    d.redo();
    check(d.layers()[0].image == tidy, "redo tidies it again");

    // Lines and rectangles too
    Document l;
    l.reset(QSize(300, 200), Qt::white, QStringLiteral("Background"));
    QList<QPointF> line;
    for (int i = 0; i <= 40; ++i) line << QPointF(20 + i * 6, 100 + std::sin(i * 0.9) * 2.5);
    l.beginStroke(b, Qt::black, false, line.first(), 1, false);
    for (int i = 1; i < line.size(); ++i) l.strokeTo(line[i], 1);
    const auto lineShape = ZirahDraw::Shapes::recognize(l.strokePoints());
    check(lineShape.recognized && lineShape.name == QStringLiteral("line"), QStringLiteral("a shaky straight stroke is a line (%1)").arg(lineShape.name));
    l.endStroke();
}

// ---- the window, driven like a person would ---------------------------------------------------------

void wait(int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
}

void testWindow(const QString &dir)
{
    section("The window, with a pointer");
    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider(QStringLiteral("paint"), new Images);
    engine.addImageProvider(QStringLiteral("paintfile"), new FileThumbs);
    PaintApp *app = PaintApp::instance();
    app->setDemo({{"theme", "Frosted"}, {"dark", false}, {"step", "tool:brush"}});
    app->setUpDemo(QStringLiteral("tool:brush"));
    engine.loadFromModule("Zirah.Paint", "Main");
    auto *window = engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    check(window != nullptr, "the window loads");
    if (!window) return;
    wait(600);
    std::function<Canvas *(QQuickItem *)> find = [&](QQuickItem *item) -> Canvas * {
        if (auto *c = qobject_cast<Canvas *>(item)) return c;
        for (QQuickItem *child : item->childItems())
            if (Canvas *c = find(child)) return c;
        return nullptr;
    };
    Canvas *canvas = find(window->contentItem());
    check(canvas != nullptr, "the picture is in it");
    if (!canvas) return;
    Document *d = app->document();

    auto send = [&](QEvent::Type type, QPointF docPos, Qt::MouseButtons buttons, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        const QPointF item = canvas->toItem(docPos.x(), docPos.y());
        const QPointF scene = canvas->mapToScene(item);
        QMouseEvent e(type, scene, scene, window->mapToGlobal(scene), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, buttons, mods);
        QCoreApplication::sendEvent(window, &e);
    };
    auto drag = [&](const QList<QPointF> &pts, int holdMs = 0) {
        send(QEvent::MouseButtonPress, pts.first(), Qt::LeftButton);
        for (int i = 1; i < pts.size(); ++i) send(QEvent::MouseMove, pts[i], Qt::LeftButton);
        if (holdMs) wait(holdMs);
        send(QEvent::MouseButtonRelease, pts.last(), Qt::NoButton);
        wait(50);
    };

    // A brush stroke on Clouds
    app->set(QStringLiteral("tool"), QStringLiteral("brush"));
    wait(50);
    const int before = d->undoCount();
    const QImage clouds = d->current()->image.copy();
    QList<QPointF> line;
    for (int i = 0; i <= 30; ++i) line << QPointF(100 + i * 10, 420 + std::sin(i * 0.5) * 8);
    drag(line);
    check(d->undoCount() == before + 1 && d->current()->image != clouds, "a drag with the brush paints a stroke, one step to undo");

    // Tidy shapes: a rough circle, held still at its end
    QVariantList rough;
    for (const QPointF &p : wobblyCircle(QPointF(620, 120), 40)) rough << p;
    QList<QPointF> circle;
    for (const QVariant &v : rough) circle << v.toPointF();
    app->set(QStringLiteral("tidy.on"), true);
    drag(circle, 800);
    check(d->undoLabel() == QStringLiteral("Tidy shape"), QStringLiteral("held still for 0.6 s, the stroke is tidied (%1)").arg(d->undoLabel()));
    app->undo();
    check(d->undoLabel() == QStringLiteral("Brush stroke"), "Ctrl+Z brings the rough one back");
    drag(circle, 0);
    check(d->undoLabel() == QStringLiteral("Brush stroke"), "without the hold, it stays as drawn");

    // A locked layer can't be painted
    app->selectLayer(0);   // Sky and lake, locked
    const int locked = d->undoCount();
    drag(line);
    check(d->undoCount() == locked, "a locked layer isn't painted on");
    app->selectLayer(4);

    // Selecting
    app->set(QStringLiteral("tool"), QStringLiteral("rect"));
    wait(50);
    drag({QPointF(100, 100), QPointF(200, 150), QPointF(300, 200)});
    check(d->hasSelection() && d->selectionHardBounds() == QRect(100, 100, 200, 100), "dragging a rectangle selects it");
    app->set(QStringLiteral("tool"), QStringLiteral("wand"));
    wait(50);
    drag({QPointF(300, 60)});
    check(d->hasSelection() && d->selectionHardBounds().width() == 800, "a click with the magic wand takes the sky");
    app->set(QStringLiteral("tool"), QStringLiteral("lasso"));
    wait(50);
    drag({QPointF(400, 300), QPointF(500, 300), QPointF(500, 400), QPointF(400, 400)});
    check(d->hasSelection() && std::abs(d->selectionHardBounds().width() - 100) <= 1, "the lasso selects what it went round");

    // Fill, shapes and the colour picker
    d->deselect();
    app->setColour(QColor("#16A34A"));
    app->set(QStringLiteral("tool"), QStringLiteral("shapes"));
    app->set(QStringLiteral("shape.kind"), QStringLiteral("rectangle"));
    app->set(QStringLiteral("shape.fill"), QStringLiteral("filled"));
    wait(50);
    drag({QPointF(50, 50), QPointF(90, 80), QPointF(120, 100)});
    check(near(d->current()->image.pixel(85, 75), 0x16, 0xA3, 0x4A), "a filled rectangle drawn with the shapes tool");
    app->set(QStringLiteral("tool"), QStringLiteral("picker"));
    wait(50);
    drag({QPointF(560, 250)});
    check(app->colour() != QColor("#16A34A"), QStringLiteral("the colour picker takes the sun's colour (%1)").arg(app->colour().name()));

    // Move with nothing selected moves the whole layer
    app->set(QStringLiteral("tool"), QStringLiteral("move"));
    wait(50);
    const QImage beforeMove = d->current()->image.copy();
    drag({QPointF(300, 300), QPointF(310, 300), QPointF(320, 310)});
    check(d->undoLabel() == QStringLiteral("Move") && d->current()->image != beforeMove, "Move drags the whole layer");
    app->undo();
    check(d->current()->image == beforeMove, "and undo puts it back");

    window->grabWindow().save(dir + QStringLiteral("/window.png"));

    // A large picture shown small comes from a smaller copy, which keeps up with painting
    app->newPicture(3200, 2400, QStringLiteral("white"));
    wait(200);
    check(canvas->zoom() < 0.25, QStringLiteral("a 3200 × 2400 picture fits the window at %1%").arg(canvas->zoomPercent()));
    app->set(QStringLiteral("tool"), QStringLiteral("brush"));
    app->setColour(QColor("#1E1033"));
    app->set(QStringLiteral("brush.size"), 120);
    app->set(QStringLiteral("brush.opacity"), 100);
    app->set(QStringLiteral("brush.softness"), 0);
    wait(50);
    drag({QPointF(800, 1200), QPointF(1600, 1200), QPointF(2400, 1200)});
    wait(100);
    const QImage shown = window->grabWindow();
    const QPointF at = canvas->mapToScene(canvas->toItem(1600, 1200));
    const QRgb seen = shown.pixel((at * window->devicePixelRatio()).toPoint());
    check(qRed(seen) < 90 && qBlue(seen) < 120, QStringLiteral("the stroke shows at that size (%1)").arg(QColor(seen).name()));
    window->close();
    wait(50);
}

}

int runSelfTest(const QString &folder)
{
    QDir().mkpath(folder);
    std::printf("Zirah Paint self-test, pictures in %s\n", qPrintable(QDir(folder).absolutePath()));
    testBrushes(folder);
    testFills();
    testBlends(folder);
    testSelections();
    testAdjustAndFilters(folder);
    testUndo();
    testOra(folder);
    testTidy(folder);
    testWindow(folder);
    std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
    return g_failed ? 1 : 0;
}
}
