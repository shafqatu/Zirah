#pragma once
// Recognising freehand pen strokes as clean shapes: a line, an arrow drawn
// in one stroke (shaft then head, or head then shaft), a rectangle, an ellipse
// or circle, a triangle or a diamond; and, when asked, right-angle (elbow)
// connectors and curved lines.
#include "mark.h"

namespace ZirahDraw::Shapes
{
struct Result {
    bool recognized = false;
    Kind kind = Kind::Pen;
    QList<QPointF> points;      // in the shape's own form (see Mark)
    qreal rotation = 0;
    QString name;               // line, arrow, rectangle, square, ellipse, circle, triangle, diamond
};

// What else to look for. Zirah Draw takes the defaults; the whiteboard asks for
// all of it (its lines can turn corners and bow)
struct Options {
    bool elbows = false;    // an L or a Z: "elbow", its corners in points (start, corners, end)
    bool curves = false;    // one smooth bow: "curve", points start, end and the point midway along
};

Result recognize(const QList<QPointF> &stroke, const Options &options = {});

// A stroke drawn as an arrowhead on the end `tip` of a line arriving from `from`:
// 2 for both wings (a V or a "<"), 1 for one wing (`side` says which: 1 or -1),
// 0 for neither. `near`: how far from the tip it may start
int headAt(const QList<QPointF> &stroke, QPointF tip, QPointF from, qreal near, int *side = nullptr);

// Helpers, shared with the canvas
QList<QPointF> resample(const QList<QPointF> &points, int count);
QList<QPointF> simplify(const QList<QPointF> &points, qreal tolerance);   // Douglas-Peucker
qreal pathLength(const QList<QPointF> &points);
}
