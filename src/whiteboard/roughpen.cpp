#include "roughpen.h"

#include "sketch.h"   // Zirah.Draw: Catmull-Rom through points

#include <QHash>
#include <algorithm>
#include <cmath>

namespace Wb::Rough
{
using ZirahDraw::Sketch::throughPoints;

qreal Rng::operator()()
{
    m_a += 0x6D2B79F5u;
    quint32 t = m_a;
    t = (t ^ (t >> 15)) * (t | 1u);
    t ^= t + (t ^ (t >> 7)) * (t | 61u);
    return qreal(t ^ (t >> 14)) / 4294967296.0;
}

void line(QPainterPath &out, QPointF a, QPointF b, quint32 seed, qreal rough, int passes)
{
    if (rough <= 0) {
        out.moveTo(a);
        out.lineTo(b);
        return;
    }
    Rng r(seed);
    qreal len = std::hypot(b.x() - a.x(), b.y() - a.y());
    if (len < 1e-9) len = 1;
    const qreal ux = (b.x() - a.x()) / len, uy = (b.y() - a.y()) / len, nx = -uy, ny = ux;
    const qreal off = std::min(1.4 * rough, len * 0.05 + 0.4);
    for (int p = 0; p < passes; ++p) {
        const qreal o1 = (r() * 4 - 1) * rough, o2 = (r() * 4 - 1) * rough;
        const qreal sx = a.x() - ux * o1 + nx * (r() - 0.5) * 2 * off;
        const qreal sy = a.y() - uy * o1 + ny * (r() - 0.5) * 2 * off;
        const qreal ex = b.x() + ux * o2 + nx * (r() - 0.5) * 2 * off;
        const qreal ey = b.y() + uy * o2 + ny * (r() - 0.5) * 2 * off;
        const qreal bow = (r() - 0.5) * std::min(len * 0.03, 4.0) * rough;
        const qreal t = 0.4 + r() * 0.2;
        const qreal mx = sx + (ex - sx) * t + nx * bow, my = sy + (ey - sy) * t + ny * bow;
        out.moveTo(sx, sy);
        out.quadTo(mx, my, ex, ey);
    }
}

void poly(QPainterPath &out, const QPolygonF &pts, quint32 seed, qreal rough, bool closed)
{
    if (pts.size() < 2) return;
    if (rough <= 0) {
        out.moveTo(pts[0]);
        for (int i = 1; i < pts.size(); ++i) out.lineTo(pts[i]);
        if (closed) out.closeSubpath();
        return;
    }
    const int m = closed ? pts.size() : pts.size() - 1;
    for (int i = 0; i < m; ++i) line(out, pts[i], pts[(i + 1) % pts.size()], seed + i * 7, rough);
}

namespace
{
qreal dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

// Each corner's radius, kept to half of its shorter edge
QList<qreal> cornerRadii(const QPolygonF &p, qreal radius)
{
    QList<qreal> r;
    const int n = p.size();
    for (int i = 0; i < n; ++i) {
        const qreal a = dist(p[(i - 1 + n) % n], p[i]), b = dist(p[i], p[(i + 1) % n]);
        r << std::max<qreal>(0, std::min({radius, a * 0.45, b * 0.45}));
    }
    return r;
}

QPointF towards(QPointF from, QPointF to, qreal d)
{
    const qreal l = dist(from, to);
    return l < 1e-9 ? from : from + (to - from) * (d / l);
}

QList<QPointF> quadPoints(QPointF a, QPointF c, QPointF b, int steps)
{
    QList<QPointF> pts;
    for (int i = 0; i <= steps; ++i) {
        const qreal t = qreal(i) / steps, u = 1 - t;
        pts << u * u * a + 2 * u * t * c + t * t * b;
    }
    return pts;
}
}

void roundPoly(QPainterPath &out, const QPolygonF &p, qreal radius, quint32 seed, qreal rough)
{
    const int n = p.size();
    if (n < 3) return;
    const QList<qreal> r = cornerRadii(p, radius);
    if (rough <= 0) {
        out.moveTo(towards(p[0], p[1], r[0]));
        for (int i = 0; i < n; ++i) {
            const QPointF b = p[(i + 1) % n], c = p[(i + 2) % n];
            out.lineTo(towards(b, p[i], r[(i + 1) % n]));
            out.quadTo(b, towards(b, c, r[(i + 1) % n]));
        }
        out.closeSubpath();
        return;
    }
    Rng jr(seed + 101);
    for (int i = 0; i < n; ++i) {
        const QPointF a = p[i], b = p[(i + 1) % n], c = p[(i + 2) % n];
        line(out, towards(a, b, r[i]), towards(b, a, r[(i + 1) % n]), seed + i * 7, rough);
        // The corner: a short loose curve through the corner's arc, twice
        const QList<QPointF> arc = quadPoints(towards(b, a, r[(i + 1) % n]), b, towards(b, c, r[(i + 1) % n]), 4);
        for (int pass = 0; pass < 2; ++pass) {
            QList<QPointF> j;
            for (int k = 0; k < arc.size(); ++k) {
                const qreal amp = (k == 0 || k == arc.size() - 1 ? 0.6 : 1.2) * rough;
                j << arc[k] + QPointF((jr() - 0.5) * amp, (jr() - 0.5) * amp);
            }
            out.addPath(throughPoints(j, false));
        }
    }
}

QPolygonF roundPolyOutline(const QPolygonF &p, qreal radius)
{
    const int n = p.size();
    if (n < 3 || radius <= 0) return p;
    const QList<qreal> r = cornerRadii(p, radius);
    QPolygonF out;
    for (int i = 0; i < n; ++i) {
        const QPointF a = p[(i - 1 + n) % n], b = p[i], c = p[(i + 1) % n];
        for (const QPointF &q : quadPoints(towards(b, a, r[i]), b, towards(b, c, r[i]), 6)) out << q;
    }
    return out;
}

void ellipse(QPainterPath &out, const QRectF &box, quint32 seed, qreal rough)
{
    if (rough <= 0) {
        out.addEllipse(box);
        return;
    }
    const qreal cx = box.center().x(), cy = box.center().y(), rx = box.width() / 2, ry = box.height() / 2;
    Rng r(seed);
    for (int p = 0; p < 2; ++p) {
        const qreal start = r() * M_PI * 2, span = M_PI * 2 + 0.25 + r() * 0.35;
        const int k = 16;
        QList<QPointF> pts;
        for (int i = 0; i <= k; ++i) {
            const qreal a = start + span * i / k, j = 1 + (r() - 0.5) * 0.05 * rough;
            pts << QPointF(cx + std::cos(a) * rx * j, cy + std::sin(a) * ry * j);
        }
        out.addPath(throughPoints(pts, false));
    }
}

void hatch(QPainterPath &out, const QPolygonF &pts, qreal gap, quint32 seed, qreal rough)
{
    if (pts.size() < 3 || gap < 1) return;
    qreal lo = 1e18, hi = -1e18;
    for (const QPointF &p : pts) {
        lo = std::min(lo, p.x() + p.y());
        hi = std::max(hi, p.x() + p.y());
    }
    if (!std::isfinite(lo) || !std::isfinite(hi)) return;
    if ((hi - lo) / gap > 3000) gap = (hi - lo) / 3000;   // a sane number of lines on huge shapes
    quint32 s = seed;
    // Counted, not stepped: far out (x = 1e20, from a file) adding the gap
    // no longer changes c, and the loop would never end
    const int lines = int(std::min<qreal>(3000, std::floor((hi - lo) / gap)));
    for (int k = 1; k <= lines; ++k) {
        const qreal c = lo + k * gap;
        if (c >= hi) break;
        QList<qreal> xs;
        for (int i = 0; i < pts.size(); ++i) {
            const QPointF a = pts[i], b = pts[(i + 1) % pts.size()];
            const qreal den = (b.x() - a.x()) + (b.y() - a.y());
            if (std::abs(den) < 1e-9) continue;
            const qreal t = (c - (a.x() + a.y())) / den;
            if (t >= 0 && t < 1) xs << a.x() + (b.x() - a.x()) * t;
        }
        std::sort(xs.begin(), xs.end());
        for (int i = 0; i + 1 < xs.size(); i += 2) {
            const qreal x1 = xs[i] + 2.5, x2 = xs[i + 1] - 2.5;
            if (x2 - x1 < 4) continue;
            line(out, QPointF(x1, c - x1), QPointF(x2, c - x2), s++, rough > 0 ? rough * 0.6 : 0, 1);
        }
    }
}

QPainterPath blob(const QPolygonF &pts, quint32 seed, qreal rough)
{
    QPainterPath path;
    if (pts.size() < 3) return path;
    if (rough <= 0) {
        path.addPolygon(pts);
        path.closeSubpath();
        return path;
    }
    Rng r(seed);
    QPolygonF j;
    for (const QPointF &p : pts) {
        const qreal x = p.x() + (r() - 0.5) * 6 * rough;
        const qreal y = p.y() + (r() - 0.5) * 6 * rough;
        j << QPointF(x, y);
    }
    path.addPolygon(j);
    path.closeSubpath();
    return path;
}

QPainterPath blobRound(const QPolygonF &pts, quint32 seed, qreal rough)
{
    if (rough <= 0) {
        QPainterPath path;
        path.addPolygon(pts);
        path.closeSubpath();
        return path;
    }
    Rng r(seed);
    QList<QPointF> j;
    for (const QPointF &p : pts) {
        const qreal x = p.x() + (r() - 0.5) * 5 * rough;
        const qreal y = p.y() + (r() - 0.5) * 5 * rough;
        j << QPointF(x, y);
    }
    return throughPoints(j, true);
}

QPainterPath wobble(const QList<QPointF> &pts, quint32 seed, qreal amp, bool closed)
{
    Rng r(seed);
    QList<QPointF> j;
    for (const QPointF &p : pts) {
        const qreal x = p.x() + (r() - 0.5) * amp;
        const qreal y = p.y() + (r() - 0.5) * amp;
        j << QPointF(x, y);
    }
    return throughPoints(j, closed);
}

void curve(QPainterPath &out, const QList<QPointF> &pts, quint32 seed, qreal rough)
{
    if (pts.size() < 2) return;
    if (pts.size() == 2) {
        line(out, pts[0], pts[1], seed, rough);
        return;
    }
    if (rough <= 0) {
        out.addPath(throughPoints(pts, false));
        return;
    }
    Rng r(seed);
    for (int p = 0; p < 2; ++p) {
        QList<QPointF> j;
        for (int i = 0; i < pts.size(); ++i) {
            const qreal k = (i && i < pts.size() - 1 ? 1 : 0.5) * 1.6 * rough;
            const qreal x = pts[i].x() + (r() - 0.5) * k;
            const qreal y = pts[i].y() + (r() - 0.5) * k;
            j << QPointF(x, y);
        }
        out.addPath(throughPoints(j, false));
    }
}

void arrowHead(QPainterPath &out, QPointF from, QPointF tip, qreal length, quint32 seed, qreal rough)
{
    const qreal ang = std::atan2(tip.y() - from.y(), tip.x() - from.x());
    const QPointF h1(tip.x() - length * std::cos(ang - 0.45), tip.y() - length * std::sin(ang - 0.45));
    const QPointF h2(tip.x() - length * std::cos(ang + 0.45), tip.y() - length * std::sin(ang + 0.45));
    if (rough <= 0) {
        out.moveTo(h1);
        out.lineTo(tip);
        out.lineTo(h2);
        return;
    }
    line(out, h1, tip, seed + 3, rough);
    line(out, tip, h2, seed + 5, rough);
}

QPainterPath ink(const QList<QPointF> &pts, const QList<qreal> &widths)
{
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    const int L = pts.size();
    if (L == 0) return path;
    auto w = [&](int i) { return (i < widths.size() ? widths[i] : widths.isEmpty() ? 2.0 : widths.last()) / 2; };
    if (L == 1) {
        path.addEllipse(pts[0], w(0), w(0));
        return path;
    }
    QList<QPointF> left, right;
    for (int i = 0; i < L; ++i) {
        const QPointF a = pts[std::max(0, i - 1)], b = pts[std::min(L - 1, i + 1)];
        const qreal dx = b.x() - a.x(), dy = b.y() - a.y();
        qreal len = std::hypot(dx, dy);
        if (len < 1e-9) len = 1;
        left << QPointF(pts[i].x() - dy / len * w(i), pts[i].y() + dx / len * w(i));
        right << QPointF(pts[i].x() + dy / len * w(i), pts[i].y() - dx / len * w(i));
    }
    std::reverse(right.begin(), right.end());
    path.addPath(throughPoints(left + right, true));
    // Round ends, as a pen leaves them
    path.addEllipse(pts.first(), w(0), w(0));
    path.addEllipse(pts.last(), w(L - 1), w(L - 1));
    return path;
}

QList<QPointF> bendPoints(QPointF a, QPointF b, int steps)
{
    const qreal mx = (a.x() + b.x()) / 2;
    QList<QPointF> pts;
    for (int i = 0; i <= steps; ++i) {
        const qreal t = qreal(i) / steps, u = 1 - t;
        const qreal ka = u * u * u, kb = 3 * u * u * t, kc = 3 * u * t * t, ke = t * t * t;
        pts << QPointF(ka * a.x() + kb * mx + kc * mx + ke * b.x(), ka * a.y() + kb * a.y() + kc * b.y() + ke * b.y());
    }
    return pts;
}

void bend(QPainterPath &out, QPointF a, QPointF b, quint32 seed, qreal rough)
{
    const qreal mx = (a.x() + b.x()) / 2;
    if (rough <= 0) {
        out.moveTo(a);
        out.cubicTo(mx, a.y(), mx, b.y(), b.x(), b.y());
        return;
    }
    Rng r(seed);
    const QList<QPointF> base = bendPoints(a, b, 10);
    for (int p = 0; p < 2; ++p) {
        QList<QPointF> j;
        for (int i = 0; i < base.size(); ++i) {
            const qreal k = (i && i < 10 ? 1.4 : 0.6) * rough;
            const qreal x = base[i].x() + (r() - 0.5) * k;
            const qreal y = base[i].y() + (r() - 0.5) * k;
            j << QPointF(x, y);
        }
        out.addPath(throughPoints(j, false));
    }
}

QPolygonF rectPts(const QRectF &r)
{
    return QPolygonF({r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()});
}

QPolygonF ellipsePts(const QRectF &r, int steps)
{
    QPolygonF out;
    for (int i = 0; i < steps; ++i) {
        const qreal a = qreal(i) / steps * M_PI * 2;
        out << QPointF(r.center().x() + std::cos(a) * r.width() / 2, r.center().y() + std::sin(a) * r.height() / 2);
    }
    return out;
}

// ---- Shape library symbols --------------------------------------------------

namespace
{
using Pts = std::initializer_list<std::pair<qreal, qreal>>;

struct Box {
    QRectF r;
    QPointF at(qreal a, qreal b) const { return {r.x() + a * r.width(), r.y() + b * r.height()}; }
    QPolygonF poly(Pts pts) const
    {
        QPolygonF out;
        for (const auto &p : pts) out << at(p.first, p.second);
        return out;
    }
};

QPolygonF cloudPts(const Box &b)
{
    QPolygonF pts;
    for (int i = 0; i < 24; ++i) {
        const qreal a = i / 24.0 * M_PI * 2, k = 0.82 + 0.18 * std::abs(std::sin(a * 3));
        pts << b.at(0.5 + std::cos(a) * 0.46 * k, 0.55 + std::sin(a) * 0.38 * k);
    }
    return pts;
}
}

QStringList symbolIds()
{
    return {"process", "decision", "terminal", "data", "document", "database",
            "laptop", "desktop", "server", "router", "phone", "cloud",
            "blockArrow", "doubleArrow", "curvedArrow", "speech", "callout", "note"};
}

void symbol(QPainterPath &out, const QString &id, const QRectF &rect, quint32 seed, qreal rough)
{
    const Box b{rect};
    const qreal w = rect.width(), h = rect.height();
    auto L = [&](qreal x1, qreal y1, qreal x2, qreal y2, quint32 s) { line(out, b.at(x1, y1), b.at(x2, y2), seed + s, rough); };
    auto G = [&](Pts pts, quint32 s) { poly(out, b.poly(pts), seed + s, rough); };
    auto E = [&](qreal cx, qreal cy, qreal rx, qreal ry, quint32 s) {
        const QPointF c = b.at(cx, cy);
        ellipse(out, QRectF(c.x() - rx * w, c.y() - ry * h, 2 * rx * w, 2 * ry * h), seed + s, rough);
    };
    if (id == "process") G({{0.05, 0.15}, {0.95, 0.15}, {0.95, 0.85}, {0.05, 0.85}}, 1);
    else if (id == "decision") G({{0.5, 0.04}, {0.96, 0.5}, {0.5, 0.96}, {0.04, 0.5}}, 1);
    else if (id == "terminal") E(0.5, 0.5, 0.46, 0.3, 1);
    else if (id == "data") G({{0.22, 0.15}, {0.96, 0.15}, {0.78, 0.85}, {0.04, 0.85}}, 1);
    else if (id == "document") {
        L(0.08, 0.12, 0.92, 0.12, 1);
        L(0.92, 0.12, 0.92, 0.78, 2);
        L(0.08, 0.12, 0.08, 0.84, 3);
        out.addPath(throughPoints({b.at(0.08, 0.84), b.at(0.3, 0.94), b.at(0.58, 0.78), b.at(0.92, 0.78)}, false));
    } else if (id == "database") {
        E(0.5, 0.2, 0.4, 0.12, 1);
        L(0.1, 0.2, 0.1, 0.8, 2);
        L(0.9, 0.2, 0.9, 0.8, 3);
        out.moveTo(b.at(0.1, 0.8));
        out.quadTo(b.at(0.5, 1.04), b.at(0.9, 0.8));
    } else if (id == "laptop") {
        G({{0.18, 0.1}, {0.82, 0.1}, {0.82, 0.64}, {0.18, 0.64}}, 1);
        G({{0.15, 0.68}, {0.85, 0.68}, {0.96, 0.88}, {0.04, 0.88}}, 2);
    } else if (id == "desktop") {
        G({{0.1, 0.08}, {0.9, 0.08}, {0.9, 0.66}, {0.1, 0.66}}, 1);
        L(0.5, 0.66, 0.5, 0.84, 2);
        L(0.3, 0.88, 0.7, 0.88, 3);
    } else if (id == "server") {
        G({{0.2, 0.06}, {0.8, 0.06}, {0.8, 0.34}, {0.2, 0.34}}, 1);
        G({{0.2, 0.36}, {0.8, 0.36}, {0.8, 0.64}, {0.2, 0.64}}, 2);
        G({{0.2, 0.66}, {0.8, 0.66}, {0.8, 0.94}, {0.2, 0.94}}, 3);
        L(0.3, 0.2, 0.42, 0.2, 4);
        L(0.3, 0.5, 0.42, 0.5, 5);
        L(0.3, 0.8, 0.42, 0.8, 6);
    } else if (id == "router") {
        G({{0.08, 0.5}, {0.92, 0.5}, {0.92, 0.86}, {0.08, 0.86}}, 1);
        L(0.3, 0.5, 0.2, 0.12, 2);
        L(0.7, 0.5, 0.8, 0.12, 3);
        L(0.24, 0.68, 0.36, 0.68, 4);
    } else if (id == "phone") {
        G({{0.32, 0.05}, {0.68, 0.05}, {0.68, 0.95}, {0.32, 0.95}}, 1);
        L(0.45, 0.85, 0.55, 0.85, 2);
    } else if (id == "cloud") {
        const QPolygonF pts = cloudPts(b);
        out.addPath(rough > 0 ? wobble(pts.toList(), seed, 1.2 * rough, true) : throughPoints(pts.toList(), true));
    } else if (id == "blockArrow") G({{0.04, 0.35}, {0.6, 0.35}, {0.6, 0.12}, {0.96, 0.5}, {0.6, 0.88}, {0.6, 0.65}, {0.04, 0.65}}, 1);
    else if (id == "doubleArrow")
        G({{0.04, 0.5}, {0.3, 0.15}, {0.3, 0.35}, {0.7, 0.35}, {0.7, 0.15}, {0.96, 0.5}, {0.7, 0.85}, {0.7, 0.65}, {0.3, 0.65}, {0.3, 0.85}}, 1);
    else if (id == "curvedArrow") {
        const QPointF a = b.at(0.1, 0.82), c = b.at(0.25, 0.1), e = b.at(0.9, 0.36);
        QList<QPointF> pts;
        for (int i = 0; i <= 8; ++i) {
            const qreal t = i / 8.0, u = 1 - t;
            pts << u * u * a + 2 * u * t * c + t * t * e;
        }
        curve(out, pts, seed, rough);
        arrowHead(out, c, e, std::min<qreal>(13, 0.22 * std::min(w, h)), seed, rough);
    } else if (id == "speech") {
        E(0.5, 0.42, 0.45, 0.32, 1);
        L(0.32, 0.68, 0.18, 0.96, 2);
        L(0.18, 0.96, 0.46, 0.73, 3);
    } else if (id == "callout") G({{0.05, 0.1}, {0.95, 0.1}, {0.95, 0.65}, {0.45, 0.65}, {0.24, 0.93}, {0.3, 0.65}, {0.05, 0.65}}, 1);
    else if (id == "note") {
        G({{0.15, 0.08}, {0.85, 0.08}, {0.85, 0.72}, {0.65, 0.92}, {0.15, 0.92}}, 1);
        L(0.85, 0.72, 0.65, 0.72, 2);
        L(0.65, 0.72, 0.65, 0.92, 3);
    }
}

QPolygonF symbolOutline(const QString &id, const QRectF &rect)
{
    const Box b{rect};
    if (id == "process") return b.poly({{0.05, 0.15}, {0.95, 0.15}, {0.95, 0.85}, {0.05, 0.85}});
    if (id == "decision") return b.poly({{0.5, 0.04}, {0.96, 0.5}, {0.5, 0.96}, {0.04, 0.5}});
    if (id == "terminal") return ellipsePts(QRectF(b.at(0.04, 0.2), b.at(0.96, 0.8)));
    if (id == "data") return b.poly({{0.22, 0.15}, {0.96, 0.15}, {0.78, 0.85}, {0.04, 0.85}});
    if (id == "document") return b.poly({{0.08, 0.12}, {0.92, 0.12}, {0.92, 0.78}, {0.58, 0.78}, {0.3, 0.92}, {0.08, 0.84}});
    if (id == "database") return b.poly({{0.1, 0.2}, {0.3, 0.09}, {0.7, 0.09}, {0.9, 0.2}, {0.9, 0.8}, {0.7, 0.9}, {0.3, 0.9}, {0.1, 0.8}});
    if (id == "laptop") return b.poly({{0.18, 0.1}, {0.82, 0.1}, {0.82, 0.64}, {0.18, 0.64}});
    if (id == "desktop") return b.poly({{0.1, 0.08}, {0.9, 0.08}, {0.9, 0.66}, {0.1, 0.66}});
    if (id == "server") return b.poly({{0.2, 0.06}, {0.8, 0.06}, {0.8, 0.94}, {0.2, 0.94}});
    if (id == "router") return b.poly({{0.08, 0.5}, {0.92, 0.5}, {0.92, 0.86}, {0.08, 0.86}});
    if (id == "phone") return b.poly({{0.32, 0.05}, {0.68, 0.05}, {0.68, 0.95}, {0.32, 0.95}});
    if (id == "cloud") return cloudPts(b);
    if (id == "blockArrow") return b.poly({{0.04, 0.35}, {0.6, 0.35}, {0.6, 0.12}, {0.96, 0.5}, {0.6, 0.88}, {0.6, 0.65}, {0.04, 0.65}});
    if (id == "doubleArrow")
        return b.poly({{0.04, 0.5}, {0.3, 0.15}, {0.3, 0.35}, {0.7, 0.35}, {0.7, 0.15}, {0.96, 0.5}, {0.7, 0.85}, {0.7, 0.65}, {0.3, 0.65}, {0.3, 0.85}});
    if (id == "speech") return ellipsePts(QRectF(b.at(0.05, 0.1), b.at(0.95, 0.74)));
    if (id == "callout") return b.poly({{0.05, 0.1}, {0.95, 0.1}, {0.95, 0.65}, {0.45, 0.65}, {0.24, 0.93}, {0.3, 0.65}, {0.05, 0.65}});
    if (id == "note") return b.poly({{0.15, 0.08}, {0.85, 0.08}, {0.85, 0.72}, {0.65, 0.92}, {0.15, 0.92}});
    return {};
}
}
