#include "sketch.h"

#include <QTransform>
#include <algorithm>
#include <cmath>

namespace ZirahDraw::Sketch
{
qreal Rng::next()
{
    // mulberry32: tiny, fast and the same on every machine
    m_state += 0x6D2B79F5u;
    quint32 t = m_state;
    t = (t ^ (t >> 15)) * (t | 1u);
    t ^= t + (t ^ (t >> 7)) * (t | 61u);
    return qreal((t ^ (t >> 14)) & 0xFFFFFFu) / qreal(0x1000000);
}

namespace
{
qreal gainFor(qreal length)
{
    // Long lines wobble less, as a steady hand would
    if (length < 200) return 1;
    if (length > 500) return 0.4;
    return -0.0016668 * length + 1.233334;
}

void onePass(QPainterPath &out, QPointF a, QPointF b, qreal offset, qreal amp, Rng &rng, bool overlay)
{
    const qreal length = std::hypot(b.x() - a.x(), b.y() - a.y());
    const qreal gain = gainFor(length);
    if (offset * offset * 100 > length * length) offset = length / 10;
    const qreal half = offset / 2;
    const qreal diverge = 0.2 + rng.next() * 0.2;
    // The bow: the middle of the line sags a little to one side
    qreal midX = amp * (b.y() - a.y()) / 200;
    qreal midY = amp * (a.x() - b.x()) / 200;
    midX = rng.jitter(midX) * gain;
    midY = rng.jitter(midY) * gain;
    const qreal o = overlay ? half : offset;
    auto j = [&](qreal v) { return rng.jitter(v) * gain; };
    out.moveTo(a.x() + j(o), a.y() + j(o));
    out.cubicTo(midX + a.x() + (b.x() - a.x()) * diverge + j(o), midY + a.y() + (b.y() - a.y()) * diverge + j(o),
                midX + a.x() + 2 * (b.x() - a.x()) * diverge + j(o), midY + a.y() + 2 * (b.y() - a.y()) * diverge + j(o),
                b.x() + j(o), b.y() + j(o));
}
}

void line(QPainterPath &out, QPointF a, QPointF b, qreal amp, Rng &rng, bool twice)
{
    onePass(out, a, b, amp, amp, rng, false);
    if (twice) onePass(out, a, b, amp, amp, rng, true);
}

void polygon(QPainterPath &out, const QPolygonF &c, qreal amp, Rng &rng)
{
    for (int i = 0; i < c.size(); ++i) line(out, c[i], c[(i + 1) % c.size()], amp, rng);
}

namespace
{
void ellipsePass(QPainterPath &out, const QRectF &r, qreal amp, Rng &rng, bool second)
{
    const qreal rx = r.width() / 2, ry = r.height() / 2;
    const QPointF c = r.center();
    const qreal perimeter = 2 * M_PI * std::sqrt((rx * rx + ry * ry) / 2);
    // (at most 2,000 points: a shape far past any board's size, from a file,
    // asked for millions, or a number no int holds; 0.9.8)
    const qreal want = 9 / std::sqrt(200.0) * std::sqrt(perimeter);
    const int steps = std::isfinite(want) ? int(std::ceil(std::clamp<qreal>(want, 9.0, 2000.0))) : 9;
    const qreal inc = 2 * M_PI / steps;
    const qreal fit = 1 - std::clamp(amp / std::max<qreal>(1, std::min(rx, ry)) * 0.5, 0.0, 0.2);
    const qreal erx = rx * (1 + rng.jitter(1 - fit) * 0.5), ery = ry * (1 + rng.jitter(1 - fit) * 0.5);
    const qreal start = rng.jitter(0.5) - M_PI / 2;
    const qreal wobble = amp * 0.5 * (second ? 1.2 : 1);
    QList<QPointF> pts;
    // A little past the full turn, so the ends overlap like a pen stroke
    const qreal overlap = inc * rng.range(0.1, second ? 0.9 : 0.5);
    for (qreal a = start; a < start + 2 * M_PI + overlap; a += inc)
        pts << QPointF(c.x() + erx * std::cos(a) + rng.jitter(wobble), c.y() + ery * std::sin(a) + rng.jitter(wobble));
    out.addPath(throughPoints(pts, false));
}
}

void ellipse(QPainterPath &out, const QRectF &r, qreal amp, Rng &rng)
{
    ellipsePass(out, r, amp, rng, false);
    ellipsePass(out, r, amp, rng, true);
}

void curve(QPainterPath &out, const QList<QPointF> &points, qreal amp, Rng &rng, bool twice)
{
    if (points.size() < 2) return;
    for (int pass = 0; pass < (twice ? 2 : 1); ++pass) {
        QList<QPointF> pts;
        const qreal w = amp * (pass ? 0.5 : 0.8);
        for (const QPointF &p : points) pts << QPointF(p.x() + rng.jitter(w), p.y() + rng.jitter(w));
        out.addPath(throughPoints(pts, false));
    }
}

QList<QLineF> hachure(const QPolygonF &poly, qreal gap, qreal angle)
{
    QList<QLineF> lines;
    if (poly.size() < 3 || gap <= 0.5) return lines;
    QTransform toFlat;
    toFlat.rotate(-angle);
    const QTransform back = toFlat.inverted();
    const QPolygonF flat = toFlat.map(poly);
    const QRectF b = flat.boundingRect();
    if (b.height() / gap > 4000) gap = b.height() / 4000;   // a sane number of lines on huge shapes
    for (qreal y = b.top() + gap / 2; y < b.bottom(); y += gap) {
        QList<qreal> xs;
        for (int i = 0; i < flat.size(); ++i) {
            const QPointF p = flat[i], q = flat[(i + 1) % flat.size()];
            if ((p.y() <= y && q.y() > y) || (q.y() <= y && p.y() > y))
                xs << p.x() + (y - p.y()) * (q.x() - p.x()) / (q.y() - p.y());
        }
        std::sort(xs.begin(), xs.end());
        for (int i = 0; i + 1 < xs.size(); i += 2)
            lines << QLineF(back.map(QPointF(xs[i], y)), back.map(QPointF(xs[i + 1], y)));
    }
    return lines;
}

QPolygonF ellipsePolygon(const QRectF &r, int steps)
{
    QPolygonF p;
    for (int i = 0; i < steps; ++i) {
        const qreal a = 2 * M_PI * i / steps;
        p << QPointF(r.center().x() + r.width() / 2 * std::cos(a), r.center().y() + r.height() / 2 * std::sin(a));
    }
    return p;
}

QPolygonF roundedRectPolygon(const QRectF &r, qreal radius)
{
    QPainterPath path;
    path.addRoundedRect(r, radius, radius);
    return path.toFillPolygon();
}

QPainterPath smoothPath(const QList<QPointF> &pts)
{
    QPainterPath path;
    if (pts.isEmpty()) return path;
    path.moveTo(pts[0]);
    if (pts.size() == 1) {
        path.lineTo(pts[0] + QPointF(0.01, 0));   // a dot still draws with round caps
        return path;
    }
    if (pts.size() == 2) {
        path.lineTo(pts[1]);
        return path;
    }
    for (int i = 1; i < pts.size() - 1; ++i)
        path.quadTo(pts[i], (pts[i] + pts[i + 1]) / 2);
    path.lineTo(pts.last());
    return path;
}

QPainterPath throughPoints(const QList<QPointF> &p, bool closed)
{
    QPainterPath path;
    const int n = p.size();
    if (n == 0) return path;
    path.moveTo(p[0]);
    if (n < 3) {
        if (n == 2) path.lineTo(p[1]);
        return path;
    }
    auto at = [&](int i) {
        if (closed) return p[(i % n + n) % n];
        return p[std::clamp(i, 0, n - 1)];
    };
    const int segments = closed ? n : n - 1;
    for (int i = 0; i < segments; ++i) {
        const QPointF p0 = at(i - 1), p1 = at(i), p2 = at(i + 1), p3 = at(i + 2);
        path.cubicTo(p1 + (p2 - p0) / 6, p2 - (p3 - p1) / 6, p2);
    }
    if (closed) path.closeSubpath();
    return path;
}
}
