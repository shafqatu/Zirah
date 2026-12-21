#pragma once
// The hand-drawn look: wobbly double strokes and hachure fills, in the
// manner of rough.js. Everything comes from a small seeded generator, so a
// mark draws the same way every time (and in the saved file).
#include <QLineF>
#include <QList>
#include <QPainterPath>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>

namespace ZirahDraw::Sketch
{
class Rng
{
  public:
    explicit Rng(quint32 seed) : m_state(seed ? seed : 0x9E3779B9u) {}
    qreal next();                                       // [0, 1)
    qreal range(qreal a, qreal b) { return a + (b - a) * next(); }
    qreal jitter(qreal amount) { return range(-amount, amount); }

  private:
    quint32 m_state;
};

// Rough strokes added to `out` (two passes, like a pen gone over twice)
void line(QPainterPath &out, QPointF a, QPointF b, qreal amp, Rng &rng, bool twice = true);
void polygon(QPainterPath &out, const QPolygonF &corners, qreal amp, Rng &rng);
void ellipse(QPainterPath &out, const QRectF &r, qreal amp, Rng &rng);
void curve(QPainterPath &out, const QList<QPointF> &points, qreal amp, Rng &rng, bool twice = true);

// Parallel lines filling a polygon, `gap` apart at `angle` degrees
QList<QLineF> hachure(const QPolygonF &polygon, qreal gap, qreal angle);
QPolygonF ellipsePolygon(const QRectF &r, int steps = 48);
QPolygonF roundedRectPolygon(const QRectF &r, qreal radius);

// A smooth path through freehand points (quadratic curves through the midpoints)
QPainterPath smoothPath(const QList<QPointF> &points);
// A smooth path through every point (Catmull-Rom), open or closed
QPainterPath throughPoints(const QList<QPointF> &points, bool closed);
}
