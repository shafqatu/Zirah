#pragma once
// Zirah Pictures' editing engine (canvas board PicturesEdit): everything the
// Edit panel does to the pixels, kept apart from the window so the self-test
// can check it. An edit is a Recipe; the original picture is never changed in
// memory, and the same recipe renders the small preview while you drag a
// slider and the full-size picture when you save.
//
// The order is fixed: retouch spots (on the original's pixels), then turn and
// flip, straighten, lean (perspective) and crop, then light and colour, the
// look, detail (sharpen, less noise, vignette), and last the new size. Mark-up
// (Zirah.Draw) is laid on the result by the app.
//
// Pictures are QImage::Format_ARGB32_Premultiplied (or RGB32); the engine keeps
// transparency where the picture has it. Nothing here uses AI: retouching is
// worked out from the pixels around.
#include <QImage>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QVariantMap>

namespace Pictures
{
// One retouch: Heal paints a spot away from the texture around it; Clone copies
// from `from` (Ctrl-click) to `at`; RedEye fixes a flash eye inside the circle.
// Points and radius are fractions of the ORIGINAL picture (x and radius of its
// width, y of its height), so the same spot fits the preview and the full size.
struct Spot {
    enum Kind { Heal, Clone, RedEye };
    Kind kind = Heal;
    QPointF at;                 // the centre of the brush
    QPointF from;               // Clone: where it copies from (same units)
    qreal radius = 0.02;        // of the width
    qreal softness = 0.6;       // 0 hard edge … 1 very soft
    QList<QPointF> path;        // a painted stroke (at = path.first()); empty = one dab
    QVariantMap toMap() const;
    static Spot fromMap(const QVariantMap &m);
};

struct Recipe {
    // ---- light (each -100..100 unless said) ----
    qreal exposure = 0;         // stops, -2..2
    int contrast = 0;
    int highlights = 0;         // negative pulls bright parts down
    int shadows = 0;            // positive lifts dark parts
    int whites = 0;
    int blacks = 0;             // the black point
    // ---- colour ----
    int warmth = 0;             // + warmer (orange), - cooler (blue)
    int tint = 0;               // + magenta, - green
    int vibrance = 0;           // saturation that spares already-strong colours and skin
    int saturation = 0;
    // ---- curves: points (x, y) in 0..1, sorted by x; empty = straight ----
    QList<QPointF> curve;       // all channels
    QList<QPointF> curveR, curveG, curveB;
    // ---- the look (see looks()) and how much of it ----
    QString look;               // "" = none
    int lookStrength = 100;     // 0..100
    // ---- detail ----
    int sharpen = 0;            // 0..100
    int noise = 0;              // 0..100, less noise
    int vignette = 0;           // -100 (dark edges) .. 100 (light edges)
    // ---- geometry ----
    int quarterTurns = 0;       // clockwise, 0..3
    bool flipH = false, flipV = false;
    qreal straighten = 0;       // degrees, -45..45; the picture is enlarged so no corner shows
    qreal leanV = 0, leanH = 0; // perspective, -1..1 (buildings that tip back / sideways)
    QRectF crop;                // fractions of the turned, straightened picture; null = all of it
    QSize resize;               // the final size in pixels; empty = as it comes
    bool sharpestResize = true; // Lanczos-like (true) or smooth area averaging
    // ---- retouch ----
    QList<Spot> spots;

    bool isIdentity() const;    // nothing changes
    bool geometryOnly() const;  // only turns and flips: a JPEG can be turned without loss
    QVariantMap toMap() const;  // for the app's settings, undo and QML
    static Recipe fromMap(const QVariantMap &m);
};

// The size of the picture after the geometry steps (before resize) for an original of `size`
QSize geometrySize(QSize original, const Recipe &r);

// The whole recipe on `original`. With `maxSide` > 0 the picture is first scaled so its
// longer side is at most that (the preview); spots and crop still land in the same place.
QImage render(const QImage &original, const Recipe &r, int maxSide = 0);

// The steps on their own, for the preview's speed and for tests
QImage applyRetouch(const QImage &src, const QList<Spot> &spots);
QImage applyGeometry(const QImage &src, const Recipe &r);           // turns, flips, straighten, lean, crop
QImage applyTone(const QImage &src, const Recipe &r);               // light, colour, curves, look
QImage applyDetail(const QImage &src, const Recipe &r);             // sharpen, noise, vignette
QImage resized(const QImage &src, QSize size, bool sharpest);

// Auto-enhance: light and colour set from the picture itself (levels per channel
// for a neutral white balance, gentle contrast, a little vibrance). `amount` 0..100.
Recipe autoEnhance(const QImage &picture, int amount = 100);

// "Pick grey": the warmth and tint that make the colour at `at` (fractions) grey
void greyPoint(const QImage &picture, QPointF at, int &warmth, int &tint);

// Level the horizon: the angle (degrees, -45..45) that makes the strongest long
// nearly-level (or nearly-upright) lines straight; 0 when there are none.
qreal levelAngle(const QImage &picture);

// The twelve looks, in order: id, name. Ids: original vivid warm cool matte faded
// steel ember harbour silver noir sepia. A look is a set of the Adjust settings plus
// its own curve and colour mix, so lookRecipe() can show it in the sliders.
struct Look { QString id; QString name; };
QList<Look> looks();
Recipe lookRecipe(const QString &id);     // the settings a look stands for

// A small picture with a look applied (the Looks grid's tiles)
QImage lookTile(const QImage &small, const QString &id);

// Histogram of the picture: 4 × `bins` values (red, green, blue, light), each 0..1
// with the largest bucket of all four at 1.
QList<qreal> histogram(const QImage &picture, int bins = 64);
}
