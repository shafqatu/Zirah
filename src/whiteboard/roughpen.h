#pragma once
// The Whiteboard's hand-drawn look, ported from the design's reference
// generator (canvas boards Whiteboard and WhiteboardMore): every stroke is
// drawn twice, bowed a little and overshooting its corners; fills are pencil
// hatching at 45° clipped to the shape, or a marker-like area that doesn't
// quite match its outline. Everything comes from a small seeded generator, so
// a shape draws the same way every time, on screen and in exported files.
//
// `rough` is how sketchy: 0 draws clean, exact geometry (the normal style);
// 0.5, 1 and 1.8 are A little, Medium and Very. Catmull-Rom smoothing is
// Zirah.Draw's (ZirahDraw::Sketch::throughPoints), shared with Screenshot.
#include <QList>
#include <QPainterPath>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <QString>
#include <QStringList>

namespace Wb::Rough
{
// The design's generator: mulberry32 seeded with seed × 2654435761
class Rng
{
  public:
    explicit Rng(quint32 seed) : m_a(seed * 2654435761u) {}
    qreal operator()();

  private:
    quint32 m_a;
};

// A straight stroke (sketchy: `passes` loose strokes, each a quadratic curve
// that overshoots both ends and bows to one side)
void line(QPainterPath &out, QPointF a, QPointF b, quint32 seed, qreal rough, int passes = 2);
// A polygon's edges
void poly(QPainterPath &out, const QPolygonF &pts, quint32 seed, qreal rough, bool closed = true);
// A polygon with rounded corners (radius in board pixels)
void roundPoly(QPainterPath &out, const QPolygonF &pts, qreal radius, quint32 seed, qreal rough);
// The rounded outline as points (for fills and hit tests)
QPolygonF roundPolyOutline(const QPolygonF &pts, qreal radius);
// An ellipse in the box (sketchy: two loose loops past the full turn)
void ellipse(QPainterPath &out, const QRectF &box, quint32 seed, qreal rough);
// Diagonal pencil hatching inside any polygon, `gap` apart
void hatch(QPainterPath &out, const QPolygonF &pts, qreal gap, quint32 seed, qreal rough);
// A filled area offset a little from its outline, like a marker fill
QPainterPath blob(const QPolygonF &pts, quint32 seed, qreal rough);
QPainterPath blobRound(const QPolygonF &pts, quint32 seed, qreal rough);
// Freehand points, shaken a little and smoothed
QPainterPath wobble(const QList<QPointF> &pts, quint32 seed, qreal amp, bool closed);
// A curve through sampled points (an arrow's body): loose double strokes when sketchy
void curve(QPainterPath &out, const QList<QPointF> &pts, quint32 seed, qreal rough);
// An arrowhead's two strokes at `tip`, coming from direction `from` → tip
void arrowHead(QPainterPath &out, QPointF from, QPointF tip, qreal length, quint32 seed, qreal rough);
// A pen line whose thickness follows the pressure: a filled outline
QPainterPath ink(const QList<QPointF> &pts, const QList<qreal> &widths);
// A mind map's branch: a soft S-curve, drawn twice when sketchy
void bend(QPainterPath &out, QPointF a, QPointF b, quint32 seed, qreal rough);
QList<QPointF> bendPoints(QPointF a, QPointF b, int steps = 24);

// Shape library symbols, drawn into the box
void symbol(QPainterPath &out, const QString &id, const QRectF &box, quint32 seed, qreal rough);
// A symbol's main outline (what its fill covers); empty when it has none
QPolygonF symbolOutline(const QString &id, const QRectF &box);
QStringList symbolIds();

// Shapes' corner points
QPolygonF rectPts(const QRectF &r);
QPolygonF ellipsePts(const QRectF &r, int steps = 36);
}
