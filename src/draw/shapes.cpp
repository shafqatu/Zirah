#include "shapes.h"

#include <QPolygonF>
#include <QTransform>
#include <cmath>

namespace ZirahDraw::Shapes
{
namespace
{
qreal dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

qreal segmentDistance(QPointF p, QPointF a, QPointF b)
{
    const QPointF ab = b - a;
    const qreal len2 = ab.x() * ab.x() + ab.y() * ab.y();
    if (len2 < 1e-9) return dist(p, a);
    const qreal t = std::clamp(((p.x() - a.x()) * ab.x() + (p.y() - a.y()) * ab.y()) / len2, 0.0, 1.0);
    return dist(p, a + t * ab);
}

// Mean distance from the points to a closed polygon's edges
qreal polygonError(const QList<QPointF> &pts, const QList<QPointF> &poly)
{
    if (poly.size() < 2 || pts.isEmpty()) return 1e9;
    qreal sum = 0;
    for (const QPointF &p : pts) {
        qreal best = 1e18;
        for (int i = 0; i < poly.size(); ++i) best = std::min(best, segmentDistance(p, poly[i], poly[(i + 1) % poly.size()]));
        sum += best;
    }
    return sum / pts.size();
}

qreal angleAt(QPointF prev, QPointF at, QPointF next)
{
    const QPointF a = prev - at, b = next - at;
    const qreal la = std::hypot(a.x(), a.y()), lb = std::hypot(b.x(), b.y());
    if (la < 1e-9 || lb < 1e-9) return 180;
    return std::acos(std::clamp((a.x() * b.x() + a.y() * b.y()) / (la * lb), -1.0, 1.0)) * 180 / M_PI;
}

qreal cross(QPointF a, QPointF b) { return a.x() * b.y() - a.y() * b.x(); }
qreal dotOf(QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); }

// Distance from the endless line through a and b
qreal lineDistance(QPointF p, QPointF a, QPointF b)
{
    const QPointF ab = b - a;
    const qreal l = std::hypot(ab.x(), ab.y());
    return l < 1e-9 ? dist(p, a) : std::abs(cross(ab, p - a)) / l;
}

// The stroke without the little hooks a pen makes as it lands and lifts: a short
// tail at either end that leaves the way the rest of the stroke goes
QList<QPointF> unhooked(const QList<QPointF> &pts)
{
    const int n = int(pts.size());
    if (n < 12) return pts;
    const QPointF a = pts[n / 6], b = pts[n - 1 - n / 6];
    const qreal span = dist(a, b);
    if (span < 1e-6) return pts;
    const qreal tol = std::max<qreal>(3, 0.015 * span);
    const qreal most = std::min<qreal>(0.08 * pathLength(pts), 40);   // a hook is short
    const qreal on = std::max<qreal>(2.5, 0.01 * span);       // back on the line (a hand's wobble)
    auto trim = [&](int start, int step) {
        // Only when the very end is off the line: the stroke proper begins where,
        // within a hook's reach, it is back on the line
        if (lineDistance(pts[start], a, b) <= tol) return start;
        qreal walked = 0;
        for (int i = start + step; i >= 0 && i < n; i += step) {
            walked += dist(pts[i - step], pts[i]);
            if (walked > most) break;
            if (lineDistance(pts[i], a, b) <= on) return i;
        }
        return start;
    };
    const int from = trim(0, 1), to = trim(n - 1, -1);
    if (to - from < n / 2) return pts;
    return pts.mid(from, to - from + 1);
}

// Straight enough to be a line: the wobble allowed grows with length, more slowly
// than the length (a short line may wander more for its size than a long one),
// and the stroke never doubles back far
bool straight(const QList<QPointF> &pts)
{
    const QPointF first = pts.first(), last = pts.last();
    const qreal chord = dist(first, last);
    if (chord < 10) return false;
    const QPointF u = (last - first) / chord;
    qreal worst = 0, reach = 0, back = 0;
    for (const QPointF &p : pts) {
        worst = std::max(worst, segmentDistance(p, first, last));
        const qreal t = dotOf(p - first, u);
        if (t < reach) back = std::max(back, reach - t);
        else reach = t;
    }
    return worst < 3 + 0.06 * chord && back < 0.1 * chord;
}

QPointF centroid(const QList<QPointF> &pts)
{
    QPointF c;
    for (const QPointF &p : pts) c += p;
    return pts.isEmpty() ? c : c / pts.size();
}

// The direction the points spread most along (degrees), from their covariance
qreal principalAngle(const QList<QPointF> &pts, QPointF c)
{
    qreal sxx = 0, syy = 0, sxy = 0;
    for (const QPointF &p : pts) {
        const QPointF d = p - c;
        sxx += d.x() * d.x();
        syy += d.y() * d.y();
        sxy += d.x() * d.y();
    }
    return 0.5 * std::atan2(2 * sxy, sxx - syy) * 180 / M_PI;
}

// Rotation snapped to straight when it's close; in (-45, 45]
qreal tidyAngle(qreal deg, qreal snap)
{
    while (deg > 45) deg -= 90;
    while (deg <= -45) deg += 90;
    return std::abs(deg) < snap ? 0 : deg;
}

QPointF rotateAround(QPointF p, QPointF c, qreal deg)
{
    QTransform t;
    t.translate(c.x(), c.y());
    t.rotate(deg);
    t.translate(-c.x(), -c.y());
    return t.map(p);
}

Result fitEllipse(const QList<QPointF> &pts, qreal *error)
{
    Result r;
    const QPointF c0 = centroid(pts);
    qreal angle = principalAngle(pts, c0);
    // In the shape's own frame: half the extent along each axis
    auto measure = [&](qreal deg, QPointF *centre, qreal *rx, qreal *ry) {
        QPolygonF local;
        for (const QPointF &p : pts) local << rotateAround(p, c0, -deg);
        const QRectF b = local.boundingRect();
        *centre = rotateAround(b.center(), c0, deg);
        *rx = b.width() / 2;
        *ry = b.height() / 2;
        qreal e = 0;
        for (const QPointF &p : local) {
            const qreal dx = (p.x() - b.center().x()) / std::max<qreal>(1e-6, *rx);
            const qreal dy = (p.y() - b.center().y()) / std::max<qreal>(1e-6, *ry);
            e += std::abs(std::sqrt(dx * dx + dy * dy) - 1);
        }
        return e / std::max<qsizetype>(1, local.size());
    };
    QPointF c;
    qreal rx, ry;
    qreal e = measure(angle, &c, &rx, &ry);
    const qreal tidy = tidyAngle(angle, 14);
    if (tidy == 0) {
        angle = 0;
        e = measure(0, &c, &rx, &ry);
    } else {
        angle = tidy;
        e = measure(angle, &c, &rx, &ry);
    }
    *error = e;
    r.kind = Kind::Ellipse;
    if (rx > 0 && ry > 0 && std::max(rx, ry) / std::min(rx, ry) < 1.22) {
        const qreal rr = (rx + ry) / 2;
        rx = ry = rr;
        angle = 0;
        r.name = QStringLiteral("circle");
    } else {
        r.name = QStringLiteral("ellipse");
    }
    r.points = {c - QPointF(rx, ry), c + QPointF(rx, ry)};
    r.rotation = angle;
    r.recognized = true;
    return r;
}

// An arrow drawn shaft first: the shaft, then the head at its far end
Result arrowShaftFirst(const QList<QPointF> &pts, qreal length, qreal diag)
{
    Result none;
    const QPointF first = pts.first();
    // The tip is the first sharp turn back past the stroke's middle (the
    // shaft ends and a wing begins); failing that, the point farthest
    // from the start
    int tip = 0;
    {
        const QList<QPointF> bends = simplify(pts, std::max<qreal>(1.5, 0.025 * diag));
        const qreal total = pathLength(bends);
        qreal walked = 0;
        for (int v = 1; v + 1 < bends.size(); ++v) {
            walked += dist(bends[v - 1], bends[v]);
            if (walked >= 0.45 * total && angleAt(bends[v - 1], bends[v], bends[v + 1]) < 75) {
                qreal best = 1e18;
                for (int i = 0; i < pts.size(); ++i)
                    if (dist(pts[i], bends[v]) < best) { best = dist(pts[i], bends[v]); tip = i; }
                break;
            }
        }
    }
    if (tip == 0) {
        qreal farthest = 0;
        for (int i = 0; i < pts.size(); ++i) {
            const qreal d = dist(first, pts[i]);
            if (d > farthest + 1e-6) { farthest = d; tip = i; }
        }
    }
    const QList<QPointF> shaft = pts.mid(0, tip + 1);
    const QList<QPointF> head = pts.mid(tip);
    const qreal shaftLen = pathLength(shaft), headLen = pathLength(head);
    if (tip > 4 && head.size() >= 3 && headLen > 0.08 * length && headLen < 1.2 * shaftLen) {
        const QPointF tipPt = pts[tip];
        qreal reach = 0;
        for (const QPointF &p : head) reach = std::max(reach, dist(p, tipPt));
        const QList<QPointF> corners = simplify(head, std::max<qreal>(2, reach * 0.18));
        // The wings are judged against the end of the shaft (a curved shaft
        // arrives from a different direction than its start)
        QPointF behind = first;
        for (int i = tip, walked = 0; i > 0; --i) {
            walked += dist(pts[i], pts[i - 1]);
            if (walked >= std::max(reach * 1.2, shaftLen * 0.12)) { behind = pts[i - 1]; break; }
        }
        const QPointF back = behind - tipPt;
        int left = 0, right = 0;
        for (int i = 1; i < corners.size(); ++i) {
            const QPointF wing = corners[i] - tipPt;
            const qreal wl = std::hypot(wing.x(), wing.y());
            if (wl < reach * 0.35) continue;      // (back at the tip between the wings)
            const qreal ang = angleAt(corners[i], tipPt, behind);
            if (ang < 8) continue;                // (back along the shaft)
            if (ang > 85) { left = right = -100; break; }
            if (cross(back, wing) > 0) ++left; else ++right;
        }
        const bool wingsOk = left >= 0 && right >= 0 && (left + right) >= 1 && left <= 2 && right <= 2
                          && reach < 0.6 * dist(first, tipPt);
        if (wingsOk) {
            Result r;
            r.recognized = true;
            r.kind = Kind::Arrow;
            r.name = QStringLiteral("arrow");
            r.points = {first, tipPt};
            // A bent shaft becomes a curved arrow through the shaft's middle
            qreal bend = 0;
            for (const QPointF &p : shaft) bend = std::max(bend, segmentDistance(p, first, tipPt));
            if (bend > 0.08 * dist(first, tipPt)) {
                const QList<QPointF> even = resample(shaft, 33);
                r.points << even[16];
            }
            return r;
        }
    }
    return none;
}

// A right-angle connector drawn as an L (one corner) or a Z (two, the ends
// leaving the same way): its corners, start and end included
Result elbow(const QList<QPointF> &pts, qreal diag)
{
    Result none;
    QList<QPointF> c = simplify(pts, std::max<qreal>(3, 0.07 * diag));
    // Corners on a straight run, or too close together, aren't corners
    for (int i = 1; i + 1 < c.size();) {
        if (angleAt(c[i - 1], c[i], c[i + 1]) > 155 || dist(c[i - 1], c[i]) < 0.08 * diag) c.removeAt(i);
        else ++i;
    }
    if (c.size() != 3 && c.size() != 4) return none;
    // Every run level or upright, each turn square
    QList<bool> level;
    for (int i = 1; i < c.size(); ++i) {
        const QPointF d = c[i] - c[i - 1];
        const qreal a = std::abs(std::atan2(d.y(), d.x()) * 180 / M_PI);
        const bool h = a < 20 || a > 160, v = std::abs(a - 90) < 20;
        if (!h && !v) return none;
        level << h;
        if (std::hypot(d.x(), d.y()) < 0.12 * diag) return none;
    }
    for (int i = 1; i + 1 < c.size(); ++i)
        if (std::abs(angleAt(c[i - 1], c[i], c[i + 1]) - 90) > 28) return none;
    for (int i = 1; i < level.size(); ++i)
        if (level[i] == level[i - 1]) return none;
    if (c.size() == 4) {
        // A Z or an S step: the first and last runs go the same way (a U is something else)
        const QPointF d0 = c[1] - c[0], d2 = c[3] - c[2];
        if (dotOf(d0, d2) <= 0) return none;
    }
    // The fit: the stroke keeps close to the runs
    qreal err = 0;
    for (const QPointF &p : pts) {
        qreal best = 1e18;
        for (int i = 1; i < c.size(); ++i) best = std::min(best, segmentDistance(p, c[i - 1], c[i]));
        err += best;
    }
    if (err / pts.size() > 3 + 0.03 * diag) return none;
    // Square it up: each corner shares its runs' level and upright lines
    for (int i = 1; i < c.size(); ++i) {
        if (level[i - 1]) c[i].setY(c[i - 1].y());
        else c[i].setX(c[i - 1].x());
    }
    Result r;
    r.recognized = true;
    r.kind = Kind::Line;
    r.name = QStringLiteral("elbow");
    r.points = c;
    return r;
}

// One smooth bow, no corners, bending one way: start, end and the point midway along
Result curve(const QList<QPointF> &pts)
{
    Result none;
    const QPointF a = pts.first(), b = pts.last();
    const qreal chord = dist(a, b);
    if (chord < 24) return none;
    qreal bow = 0;
    int left = 0, right = 0;
    for (const QPointF &p : pts) {
        bow = std::max(bow, lineDistance(p, a, b));
        const qreal side = cross(b - a, p - a);
        if (side > chord * 0.5) ++left;
        else if (side < -chord * 0.5) ++right;
    }
    if (bow < 0.05 * chord || bow > 0.6 * chord) return none;
    if (std::min(left, right) > pts.size() / 12) return none;      // an S
    const QList<QPointF> corners = simplify(pts, std::max<qreal>(2, 0.04 * chord));
    for (int i = 1; i + 1 < corners.size(); ++i)
        if (angleAt(corners[i - 1], corners[i], corners[i + 1]) < 120) return none;
    // As the whiteboard draws one: a curve through the start, the end and the middle
    const QList<QPointF> even = resample(pts, 33);
    const QPointF mid = even[16];
    const QPointF c = 2 * mid - (a + b) / 2;
    qreal err = 0;
    for (const QPointF &p : pts) {
        qreal best = 1e18;
        QPointF prev = a;
        for (int i = 1; i <= 24; ++i) {
            const qreal t = i / 24.0, u = 1 - t;
            const QPointF q = u * u * a + 2 * u * t * c + t * t * b;
            best = std::min(best, segmentDistance(p, prev, q));
            prev = q;
        }
        err += best;
    }
    if (err / pts.size() > 2 + 0.025 * chord) return none;
    Result r;
    r.recognized = true;
    r.kind = Kind::Line;
    r.name = QStringLiteral("curve");
    r.points = {a, b, mid};
    return r;
}
}

qreal pathLength(const QList<QPointF> &pts)
{
    qreal l = 0;
    for (int i = 1; i < pts.size(); ++i) l += dist(pts[i - 1], pts[i]);
    return l;
}

QList<QPointF> resample(const QList<QPointF> &pts, int count)
{
    QList<QPointF> out;
    if (pts.size() < 2 || count < 2) return pts;
    const qreal step = pathLength(pts) / (count - 1);
    if (step <= 0) return pts;
    out << pts[0];
    qreal carried = 0;
    QPointF prev = pts[0];
    for (int i = 1; i < pts.size(); ++i) {
        QPointF cur = pts[i];
        qreal d = dist(prev, cur);
        while (carried + d >= step && out.size() < count) {
            const qreal t = (step - carried) / d;
            const QPointF q = prev + t * (cur - prev);
            out << q;
            prev = q;
            d = dist(prev, cur);
            carried = 0;
        }
        carried += d;
        prev = cur;
    }
    while (out.size() < count) out << pts.last();
    return out;
}

QList<QPointF> simplify(const QList<QPointF> &pts, qreal tol)
{
    if (pts.size() < 3) return pts;
    QList<bool> keep(pts.size(), false);
    keep[0] = keep[pts.size() - 1] = true;
    QList<QPair<int, int>> stack{{0, int(pts.size()) - 1}};
    while (!stack.isEmpty()) {
        const auto [a, b] = stack.takeLast();
        qreal far = -1;
        int at = -1;
        for (int i = a + 1; i < b; ++i) {
            const qreal d = segmentDistance(pts[i], pts[a], pts[b]);
            if (d > far) { far = d; at = i; }
        }
        if (at >= 0 && far > tol) {
            keep[at] = true;
            stack.append({a, at});
            stack.append({at, b});
        }
    }
    QList<QPointF> out;
    for (int i = 0; i < pts.size(); ++i)
        if (keep[i]) out << pts[i];
    return out;
}

int headAt(const QList<QPointF> &stroke, QPointF tip, QPointF from, qreal near, int *side)
{
    if (stroke.size() < 2 || pathLength(stroke) < 6) return 0;
    const QPointF back = from - tip;
    const qreal backLen = std::hypot(back.x(), back.y());
    if (backLen < 1e-6) return 0;
    const QPointF u = back / backLen;       // from the tip back along the line
    const QRectF box = QPolygonF(stroke).boundingRect();
    const qreal size = std::hypot(box.width(), box.height());
    if (size > 0.9 * backLen + near) return 0;      // bigger than a head for this line
    const QList<QPointF> pts = resample(stroke, 48);
    QList<QPointF> c = simplify(pts, std::max<qreal>(1.5, 0.12 * size));
    // A wing: out from the tip, back along the line at a slant, to one side
    auto wing = [&](QPointF at, QPointF end) -> int {
        const QPointF w = end - at;
        const qreal wl = std::hypot(w.x(), w.y());
        if (wl < 5 || wl > 0.7 * backLen) return 0;
        const qreal ang = std::acos(std::clamp(dotOf(w, u) / wl, -1.0, 1.0)) * 180 / M_PI;
        if (ang < 10 || ang > 80) return 0;
        return cross(u, w) > 0 ? 1 : -1;
    };
    // Both wings: a V or a "<", its point (the sharpest corner) at the tip
    if (c.size() >= 3) {
        int apex = -1;
        qreal sharpest = 180;
        for (int i = 1; i + 1 < c.size(); ++i) {
            const qreal a = angleAt(c[i - 1], c[i], c[i + 1]);
            if (a < sharpest) { sharpest = a; apex = i; }
        }
        if (apex > 0 && sharpest < 125 && dist(c[apex], tip) < near) {
            const int s0 = wing(c[apex], c.first()), s1 = wing(c[apex], c.last());
            const qreal l0 = dist(c[apex], c.first()), l1 = dist(c[apex], c.last());
            if (s0 && s1 && s0 != s1 && std::max(l0, l1) < 3 * std::min(l0, l1)) return 2;
        }
        return 0;
    }
    // One wing: a short stroke from the tip (either way round)
    const QPointF a = c.first(), z = c.last();
    const bool fromTip = dist(a, tip) <= dist(z, tip);
    const QPointF at = fromTip ? a : z, end = fromTip ? z : a;
    if (dist(at, tip) >= near) return 0;
    const int s = wing(at, end);
    if (!s) return 0;
    if (side) *side = s;
    return 1;
}

Result recognize(const QList<QPointF> &stroke, const Options &options)
{
    Result none;
    if (stroke.size() < 3) return none;
    const qreal length = pathLength(stroke);
    const QRectF box = QPolygonF(stroke).boundingRect();
    const qreal diag = std::hypot(box.width(), box.height());
    if (length < 16 || diag < 12) return none;
    const QList<QPointF> pts = resample(stroke, 96);
    const QPointF first = pts.first(), last = pts.last();
    const qreal gap = dist(first, last);

    // ---- open strokes: a line, or an arrow drawn shaft first or head first ----
    const bool closed = gap < 0.25 * diag && length > 1.8 * diag;
    if (!closed) {
        if (Result r = arrowShaftFirst(pts, length, diag); r.recognized) return r;
        // Head first: the same, read backwards (the head is still where it was drawn)
        {
            QList<QPointF> backwards(pts.rbegin(), pts.rend());
            if (Result r = arrowShaftFirst(backwards, length, diag); r.recognized) return r;
        }
        const QList<QPointF> line = unhooked(pts);
        if (straight(line)) {
            Result r;
            r.recognized = true;
            r.kind = Kind::Line;
            r.name = QStringLiteral("line");
            // The line that fits the whole stroke best, from end to end of it
            const QPointF mid = centroid(line);
            QPointF u = line.last() - line.first();
            {
                const qreal t = principalAngle(line, mid) * M_PI / 180;
                QPointF fit(std::cos(t), std::sin(t));
                if (dotOf(fit, u) < 0) fit = -fit;
                u = fit;
            }
            const QPointF a = mid + u * dotOf(line.first() - mid, u);
            QPointF end = mid + u * dotOf(line.last() - mid, u);
            const qreal chord = dist(a, end);
            const qreal ang = std::atan2(end.y() - a.y(), end.x() - a.x()) * 180 / M_PI;
            // Nearly level or upright lines come out exactly so
            for (int k = -4; k <= 4; ++k) {
                if (std::abs(ang - k * 45) < 4 && k % 2 == 0) {
                    const qreal t = k * 45 * M_PI / 180;
                    end = a + chord * QPointF(std::cos(t), std::sin(t));
                }
            }
            r.points = {a, end};
            return r;
        }
        // (hooks are trimmed against a straight line: these take the stroke whole)
        if (options.elbows) {
            if (Result r = elbow(pts, diag); r.recognized) return r;
        }
        if (options.curves) {
            if (Result r = curve(pts); r.recognized) return r;
        }
        return none;
    }

    // ---- closed strokes ----
    QList<QPointF> loop = pts;
    loop.removeLast();
    const QPointF c = centroid(loop);
    // Start the corner search at the point farthest from the middle: a corner, if there is one
    int startAt = 0;
    qreal far = 0;
    for (int i = 0; i < loop.size(); ++i)
        if (dist(loop[i], c) > far) { far = dist(loop[i], c); startAt = i; }
    QList<QPointF> ring = loop.mid(startAt) + loop.mid(0, startAt);
    ring << ring.first();
    QList<QPointF> corners = simplify(ring, 0.06 * diag);
    corners.removeLast();
    // Drop corners that are really part of a straight side, or too close together
    bool changed = true;
    while (changed && corners.size() > 2) {
        changed = false;
        for (int i = 0; i < corners.size(); ++i) {
            const QPointF prev = corners[(i - 1 + corners.size()) % corners.size()], next = corners[(i + 1) % corners.size()];
            if (angleAt(prev, corners[i], next) > 150 || dist(prev, corners[i]) < 0.1 * diag) {
                corners.removeAt(i);
                changed = true;
                break;
            }
        }
    }
    const qreal polyErr = polygonError(loop, corners) / diag;
    qreal ellipseErr = 1;
    Result ellipse = fitEllipse(loop, &ellipseErr);

    if (corners.size() == 3 && polyErr < 0.035 && ellipseErr > 0.06) {
        Result r;
        r.recognized = true;
        r.kind = Kind::Triangle;
        r.name = QStringLiteral("triangle");
        r.points = corners;
        return r;
    }
    if (corners.size() == 4 && polyErr < 0.035 && ellipseErr > 0.05) {
        bool square = true;
        for (int i = 0; i < 4; ++i)
            if (std::abs(angleAt(corners[(i + 3) % 4], corners[i], corners[(i + 1) % 4]) - 90) > 22) square = false;
        // The longest side gives the turn
        int longest = 0;
        for (int i = 1; i < 4; ++i)
            if (dist(corners[i], corners[(i + 1) % 4]) > dist(corners[longest], corners[(longest + 1) % 4])) longest = i;
        const QPointF edge = corners[(longest + 1) % 4] - corners[longest];
        const qreal turn = tidyAngle(std::atan2(edge.y(), edge.x()) * 180 / M_PI, 12);
        const qreal sideA = dist(corners[0], corners[1]), sideB = dist(corners[1], corners[2]);
        // A square standing on a corner is what people mean by a diamond
        const bool onCorner = std::abs(std::abs(turn) - 45) < 12 && std::abs(sideA - sideB) < 0.25 * std::max(sideA, sideB);
        if (square && !onCorner) {
            const qreal angle = turn;
            const QPointF mid = centroid(corners);
            QPolygonF local;
            for (const QPointF &p : corners) local << rotateAround(p, mid, -angle);
            const QRectF b = local.boundingRect();
            // The rectangle through the corners' averaged sides
            const qreal w = (dist(local[0], local[1]) + dist(local[2], local[3])) / 2;
            const qreal h = (dist(local[1], local[2]) + dist(local[3], local[0])) / 2;
            const bool wide = b.width() >= b.height();
            const qreal rw = wide ? std::max(w, h) : std::min(w, h), rh = wide ? std::min(w, h) : std::max(w, h);
            const QPointF centre = rotateAround(b.center(), mid, angle);
            Result r;
            r.recognized = true;
            r.kind = Kind::Rect;
            r.name = std::abs(rw - rh) < 0.1 * std::max(rw, rh) ? QStringLiteral("square") : QStringLiteral("rectangle");
            r.points = {centre - QPointF(rw / 2, rh / 2), centre + QPointF(rw / 2, rh / 2)};
            r.rotation = angle;
            return r;
        }
        // A diamond has its corners at the middles of its box's sides
        const QRectF b = QPolygonF(corners).boundingRect();
        const QList<QPointF> mids = {QPointF(b.center().x(), b.top()), QPointF(b.right(), b.center().y()),
                                     QPointF(b.center().x(), b.bottom()), QPointF(b.left(), b.center().y())};
        int matched = 0;
        for (const QPointF &m : mids) {
            qreal best = 1e18;
            for (const QPointF &p : corners) best = std::min(best, dist(m, p));
            if (best < 0.18 * std::min(b.width(), b.height()) + 0.04 * diag) ++matched;
        }
        if (matched == 4) {
            Result r;
            r.recognized = true;
            r.kind = Kind::Diamond;
            r.name = QStringLiteral("diamond");
            r.points = mids;
            return r;
        }
    }
    if (ellipseErr < 0.1 && corners.size() != 3) return ellipse;
    if (ellipseErr < 0.065) return ellipse;
    return none;
}
}
