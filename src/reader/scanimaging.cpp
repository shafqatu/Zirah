#include "scanimaging.h"

#include <QDebug>
#include <QPainter>
#include <QTransform>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <numeric>
#include <vector>

namespace
{
constexpr double kPi = 3.14159265358979323846;
double radians(double degrees) { return degrees * kPi / 180; }
double degreesOf(double r) { return r * 180 / kPi; }

// ZIRAH_SCAN_TRACE=1 prints what each analysis measured and decided, for
// working out why a page came out the way it did.
bool tracing()
{
    static const bool on = qEnvironmentVariableIsSet("ZIRAH_SCAN_TRACE");
    return on;
}

double median(std::vector<double> v)
{
    if (v.empty()) return 0;
    const size_t mid = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + qsizetype(mid), v.end());
    return v[mid];
}

double percentile(std::vector<double> v, double fraction)
{
    if (v.empty()) return 0;
    const size_t k = std::min(v.size() - 1, size_t(fraction * double(v.size() - 1) + 0.5));
    std::nth_element(v.begin(), v.begin() + qsizetype(k), v.end());
    return v[k];
}

double dot(QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); }
double length(QPointF a) { return std::hypot(a.x(), a.y()); }
double cross(QPointF o, QPointF a, QPointF b)
{
    return (a.x() - o.x()) * (b.y() - o.y()) - (a.y() - o.y()) * (b.x() - o.x());
}

// Solves a x = b (n x n, row by row) by elimination with partial pivoting;
// empty when it is singular.
std::vector<double> solveLinear(std::vector<double> a, std::vector<double> b)
{
    const int n = int(b.size());
    for (int col = 0; col < n; ++col) {
        int pivot = col;
        for (int r = col + 1; r < n; ++r)
            if (std::abs(a[size_t(r * n + col)]) > std::abs(a[size_t(pivot * n + col)])) pivot = r;
        if (std::abs(a[size_t(pivot * n + col)]) < 1e-12) return {};
        if (pivot != col) {
            for (int k = 0; k < n; ++k) std::swap(a[size_t(col * n + k)], a[size_t(pivot * n + k)]);
            std::swap(b[size_t(col)], b[size_t(pivot)]);
        }
        for (int r = 0; r < n; ++r) {
            if (r == col) continue;
            const double f = a[size_t(r * n + col)] / a[size_t(col * n + col)];
            if (f == 0) continue;
            for (int k = col; k < n; ++k) a[size_t(r * n + k)] -= f * a[size_t(col * n + k)];
            b[size_t(r)] -= f * b[size_t(col)];
        }
    }
    std::vector<double> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) x[size_t(i)] = b[size_t(i)] / a[size_t(i * n + i)];
    return x;
}

// ------------------------------------------------------------------ pictures

// One channel as floats, row after row.
struct Plane
{
    int w = 0, h = 0;
    std::vector<float> v;
    Plane() = default;
    Plane(int width, int height, float fill = 0) : w(width), h(height), v(size_t(width) * size_t(height), fill) {}
    float &at(int x, int y) { return v[size_t(y) * size_t(w) + size_t(x)]; }
    float at(int x, int y) const { return v[size_t(y) * size_t(w) + size_t(x)]; }
    float clampedAt(int x, int y) const { return at(std::clamp(x, 0, w - 1), std::clamp(y, 0, h - 1)); }
    // Bilinear, with pixel centres at whole numbers; beyond the edge, the edge.
    float sample(double x, double y) const
    {
        const double fx = std::floor(x), fy = std::floor(y);
        const int x0 = int(fx), y0 = int(fy);
        const float ax = float(x - fx), ay = float(y - fy);
        const float a = clampedAt(x0, y0), b = clampedAt(x0 + 1, y0);
        const float c = clampedAt(x0, y0 + 1), d = clampedAt(x0 + 1, y0 + 1);
        return (a * (1 - ax) + b * ax) * (1 - ay) + (c * (1 - ax) + d * ax) * ay;
    }
};

// Yes (1) or no (0) per pixel.
struct Mask
{
    int w = 0, h = 0;
    std::vector<uint8_t> v;
    Mask() = default;
    Mask(int width, int height, uint8_t fill = 0) : w(width), h(height), v(size_t(width) * size_t(height), fill) {}
    uint8_t &at(int x, int y) { return v[size_t(y) * size_t(w) + size_t(x)]; }
    uint8_t at(int x, int y) const { return v[size_t(y) * size_t(w) + size_t(x)]; }
};

struct Rgb
{
    Plane r, g, b;
    int w() const { return r.w; }
    int h() const { return r.h; }
};

struct Colour3
{
    double r = 0, g = 0, b = 0;
};
double distance(const Colour3 &a, const Colour3 &b)
{
    return std::sqrt((a.r - b.r) * (a.r - b.r) + (a.g - b.g) * (a.g - b.g) + (a.b - b.b) * (a.b - b.b));
}
double lumaOf(double r, double g, double b) { return 0.299 * r + 0.587 * g + 0.114 * b; }

// The colour at a point in picture coordinates (a pixel covers [x, x+1)).
Colour3 colourAt(const Rgb &p, QPointF at)
{
    const double x = at.x() - 0.5, y = at.y() - 0.5;
    return {p.r.sample(x, y), p.g.sample(x, y), p.b.sample(x, y)};
}

// A copy no longer than `longSide` on its long side, as RGB32, and the scale
// from the original to it on each axis. Qt's smooth scaling averages the
// pixels it drops, which is what the analyses want: a 600 dpi page's ink
// becomes a grey at 1000 pixels, not a scatter of lucky samples.
struct Reduced
{
    QImage image;
    double sx = 1, sy = 1;
};

Reduced reducedCopy(const QImage &picture, int longSide)
{
    Reduced r;
    const int longest = std::max(picture.width(), picture.height());
    if (longest > longSide) {
        const double s = double(longSide) / longest;
        const int w = std::max(1, int(std::lround(picture.width() * s)));
        const int h = std::max(1, int(std::lround(picture.height() * s)));
        r.image = picture.scaled(w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    } else {
        r.image = picture;
    }
    if (r.image.format() != QImage::Format_RGB32) r.image = r.image.convertToFormat(QImage::Format_RGB32);
    r.sx = double(r.image.width()) / picture.width();
    r.sy = double(r.image.height()) / picture.height();
    return r;
}

// The picture as RGB32 (or premultiplied ARGB32, which reads the same where
// it is opaque), converted only when it is something else.
QImage asRgb32(const QImage &picture)
{
    if (picture.format() == QImage::Format_RGB32 || picture.format() == QImage::Format_ARGB32_Premultiplied
        || picture.format() == QImage::Format_ARGB32)
        return picture;
    return picture.convertToFormat(QImage::Format_RGB32);
}

Rgb planesOf(const QImage &rgb32)
{
    const int w = rgb32.width(), h = rgb32.height();
    Rgb p{Plane(w, h), Plane(w, h), Plane(w, h)};
    for (int y = 0; y < h; ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(rgb32.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            p.r.at(x, y) = float(qRed(line[x]));
            p.g.at(x, y) = float(qGreen(line[x]));
            p.b.at(x, y) = float(qBlue(line[x]));
        }
    }
    return p;
}

Plane lumaPlane(const Rgb &p)
{
    Plane l(p.w(), p.h());
    for (size_t i = 0; i < l.v.size(); ++i) l.v[i] = float(lumaOf(p.r.v[i], p.g.v[i], p.b.v[i]));
    return l;
}

// --------------------------------------------------------------- filtering

// The mean over a (2r+1)-square, the edges repeated: running sums along the
// rows and then down the columns, so the cost does not grow with the radius.
Plane boxBlur(const Plane &p, int r)
{
    if (r <= 0 || p.w == 0 || p.h == 0) return p;
    const int w = p.w, h = p.h;
    const double n = 2 * r + 1;
    Plane across(w, h), out(w, h);
    for (int y = 0; y < h; ++y) {
        const float *in = &p.v[size_t(y) * size_t(w)];
        float *o = &across.v[size_t(y) * size_t(w)];
        double sum = 0;
        for (int i = -r; i <= r; ++i) sum += in[std::clamp(i, 0, w - 1)];
        for (int x = 0; x < w; ++x) {
            o[x] = float(sum / n);
            sum += in[std::min(x + r + 1, w - 1)] - in[std::max(x - r, 0)];
        }
    }
    std::vector<double> sums(static_cast<size_t>(w), 0.0);
    for (int i = -r; i <= r; ++i) {
        const float *row = &across.v[size_t(std::clamp(i, 0, h - 1)) * size_t(w)];
        for (int x = 0; x < w; ++x) sums[size_t(x)] += row[x];
    }
    for (int y = 0; y < h; ++y) {
        float *o = &out.v[size_t(y) * size_t(w)];
        const float *add = &across.v[size_t(std::min(y + r + 1, h - 1)) * size_t(w)];
        const float *drop = &across.v[size_t(std::max(y - r, 0)) * size_t(w)];
        for (int x = 0; x < w; ++x) {
            o[x] = float(sums[size_t(x)] / n);
            sums[size_t(x)] += add[x] - drop[x];
        }
    }
    return out;
}

// Grows (dilates) or shrinks (erodes) the yes-pixels by a square of radius r,
// counting along the rows and then down the columns. Beyond the picture
// counts as no for growing and yes for shrinking, so a region touching the
// edge of the glass is not eaten from that side.
Mask morph(const Mask &m, int r, bool grow)
{
    if (r <= 0 || m.w == 0 || m.h == 0) return m;
    const int w = m.w, h = m.h;
    Mask across(w, h), out(w, h);
    for (int y = 0; y < h; ++y) {
        const uint8_t *in = &m.v[size_t(y) * size_t(w)];
        uint8_t *o = &across.v[size_t(y) * size_t(w)];
        int count = 0, inside = 0;
        for (int i = 0; i <= std::min(r, w - 1); ++i) {
            ++inside;
            count += in[i];
        }
        for (int x = 0; x < w; ++x) {
            o[x] = grow ? count > 0 : count == inside;
            const int leave = x - r, enter = x + r + 1;
            if (leave >= 0) {
                --inside;
                count -= in[leave];
            }
            if (enter < w) {
                ++inside;
                count += in[enter];
            }
        }
    }
    std::vector<int> count(static_cast<size_t>(w), 0);
    int inside = 0;
    for (int i = 0; i <= std::min(r, h - 1); ++i) {
        ++inside;
        const uint8_t *row = &across.v[size_t(i) * size_t(w)];
        for (int x = 0; x < w; ++x) count[size_t(x)] += row[x];
    }
    for (int y = 0; y < h; ++y) {
        uint8_t *o = &out.v[size_t(y) * size_t(w)];
        for (int x = 0; x < w; ++x) o[x] = grow ? count[size_t(x)] > 0 : count[size_t(x)] == inside;
        const int leave = y - r, enter = y + r + 1;
        if (leave >= 0) {
            --inside;
            const uint8_t *row = &across.v[size_t(leave) * size_t(w)];
            for (int x = 0; x < w; ++x) count[size_t(x)] -= row[x];
        }
        if (enter < h) {
            ++inside;
            const uint8_t *row = &across.v[size_t(enter) * size_t(w)];
            for (int x = 0; x < w; ++x) count[size_t(x)] += row[x];
        }
    }
    return out;
}
Mask closed(const Mask &m, int r) { return morph(morph(m, r, true), r, false); }
Mask opened(const Mask &m, int r) { return morph(morph(m, r, false), r, true); }

// Everything that can't be reached from the picture's edge through no-pixels
// becomes yes: the print on a sheet, the dark parts of a photo, a white sky
// inside a photo's outline.
Mask filledHoles(const Mask &m)
{
    const int w = m.w, h = m.h;
    Mask outside(w, h, 0);
    std::vector<int> stack;
    auto push = [&](int x, int y) {
        const size_t i = size_t(y) * size_t(w) + size_t(x);
        if (!m.v[i] && !outside.v[i]) {
            outside.v[i] = 1;
            stack.push_back(int(i));
        }
    };
    for (int x = 0; x < w; ++x) {
        push(x, 0);
        push(x, h - 1);
    }
    for (int y = 0; y < h; ++y) {
        push(0, y);
        push(w - 1, y);
    }
    while (!stack.empty()) {
        const int i = stack.back();
        stack.pop_back();
        const int x = i % w, y = i / w;
        if (x > 0) push(x - 1, y);
        if (x + 1 < w) push(x + 1, y);
        if (y > 0) push(x, y - 1);
        if (y + 1 < h) push(x, y + 1);
    }
    Mask out(w, h);
    for (size_t i = 0; i < out.v.size(); ++i) out.v[i] = outside.v[i] ? 0 : 1;
    return out;
}

struct Component
{
    int area = 0;
    int x0 = 0, y0 = 0, x1 = -1, y1 = -1;  // inclusive
    int width() const { return x1 - x0 + 1; }
    int height() const { return y1 - y0 + 1; }
};

// The 8-connected regions of yes-pixels; `labels` gets each pixel's region,
// -1 for none.
std::vector<Component> componentsOf(const Mask &m, std::vector<int> &labels)
{
    const int w = m.w, h = m.h;
    labels.assign(size_t(w) * size_t(h), -1);
    std::vector<Component> out;
    std::vector<int> stack;
    for (int start = 0; start < w * h; ++start) {
        if (!m.v[size_t(start)] || labels[size_t(start)] >= 0) continue;
        const int id = int(out.size());
        Component c;
        c.x0 = w;
        c.y0 = h;
        labels[size_t(start)] = id;
        stack.push_back(start);
        while (!stack.empty()) {
            const int i = stack.back();
            stack.pop_back();
            const int x = i % w, y = i / w;
            ++c.area;
            c.x0 = std::min(c.x0, x);
            c.x1 = std::max(c.x1, x);
            c.y0 = std::min(c.y0, y);
            c.y1 = std::max(c.y1, y);
            for (int dy = -1; dy <= 1; ++dy) {
                const int ny = y + dy;
                if (ny < 0 || ny >= h) continue;
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = x + dx;
                    if (nx < 0 || nx >= w || (dx == 0 && dy == 0)) continue;
                    const int j = ny * w + nx;
                    if (m.v[size_t(j)] && labels[size_t(j)] < 0) {
                        labels[size_t(j)] = id;
                        stack.push_back(j);
                    }
                }
            }
        }
        out.push_back(c);
    }
    return out;
}

// A region's edge as points: for each row, the outer edge of its leftmost and
// rightmost pixel; for each column, its top and bottom. Every corner of the
// region's convex hull is among them, and they lie along its sides, which is
// what the line fits want.
std::vector<QPointF> outlineOf(const std::vector<int> &labels, int w, int id, const Component &c)
{
    std::vector<QPointF> pts;
    for (int y = c.y0; y <= c.y1; ++y) {
        const int *row = &labels[size_t(y) * size_t(w)];
        int left = -1, right = -1;
        for (int x = c.x0; x <= c.x1; ++x)
            if (row[x] == id) {
                left = x;
                break;
            }
        if (left < 0) continue;
        for (int x = c.x1; x >= left; --x)
            if (row[x] == id) {
                right = x;
                break;
            }
        pts.emplace_back(left, y + 0.5);
        pts.emplace_back(right + 1, y + 0.5);
    }
    for (int x = c.x0; x <= c.x1; ++x) {
        int top = -1, bottom = -1;
        for (int y = c.y0; y <= c.y1; ++y)
            if (labels[size_t(y) * size_t(w) + size_t(x)] == id) {
                top = y;
                break;
            }
        if (top < 0) continue;
        for (int y = c.y1; y >= top; --y)
            if (labels[size_t(y) * size_t(w) + size_t(x)] == id) {
                bottom = y;
                break;
            }
        pts.emplace_back(x + 0.5, top);
        pts.emplace_back(x + 0.5, bottom + 1);
    }
    return pts;
}

// ----------------------------------------------------------------- geometry

// Andrew's monotone chain. The hull goes round with positive cross products
// (mathematically anticlockwise, clockwise as seen with y down).
std::vector<QPointF> convexHull(std::vector<QPointF> pts)
{
    std::sort(pts.begin(), pts.end(),
              [](QPointF a, QPointF b) { return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y()); });
    pts.erase(std::unique(pts.begin(), pts.end(),
                          [](QPointF a, QPointF b) { return a.x() == b.x() && a.y() == b.y(); }),
              pts.end());
    if (pts.size() < 3) return pts;
    std::vector<QPointF> hull(2 * pts.size());
    size_t k = 0;
    for (size_t i = 0; i < pts.size(); ++i) {
        while (k >= 2 && cross(hull[k - 2], hull[k - 1], pts[i]) <= 0) --k;
        hull[k++] = pts[i];
    }
    for (size_t i = pts.size() - 1, t = k + 1; i > 0; --i) {
        while (k >= t && cross(hull[k - 2], hull[k - 1], pts[i - 1]) <= 0) --k;
        hull[k++] = pts[i - 1];
    }
    hull.resize(k - 1);
    return hull;
}

// A rectangle at an angle: `angle` (radians) is the direction of its w side
// in picture coordinates, so with y down it is clockwise as seen.
struct Box
{
    QPointF centre;
    double w = 0, h = 0;
    double angle = 0;
    double area() const { return w * h; }
    QPointF axisU() const { return {std::cos(angle), std::sin(angle)}; }
    QPointF axisV() const { return {-std::sin(angle), std::cos(angle)}; }
    // Top-left, top-right, bottom-right, bottom-left in its own frame: what
    // they are once the box is turned back by `angle`.
    std::array<QPointF, 4> corners() const
    {
        const QPointF u = axisU() * (w / 2), v = axisV() * (h / 2);
        return {centre - u - v, centre + u - v, centre + u + v, centre - u + v};
    }
    std::vector<QPointF> polygon() const
    {
        const auto c = corners();
        return {c[0], c[1], c[2], c[3]};
    }
};

// The same rectangle described with its angle in (-45, 45] degrees: an item
// on the glass is straightened by the smallest turn that squares it up.
Box normalised(Box b)
{
    while (b.angle > kPi / 4 + 1e-9) {
        b.angle -= kPi / 2;
        std::swap(b.w, b.h);
    }
    while (b.angle <= -kPi / 4 + 1e-9) {
        b.angle += kPi / 2;
        std::swap(b.w, b.h);
    }
    return b;
}

// The smallest rectangle around a convex hull, by rotating calipers: the
// smallest has a side along one of the hull's edges, so each edge is tried in
// turn, and the three other points that touch the rectangle (furthest along
// the edge, furthest back, furthest away from it) only ever move on round the
// hull as the edge does, so the whole walk is linear.
Box minAreaBox(const std::vector<QPointF> &hull)
{
    Box best;
    const int n = int(hull.size());
    if (n == 0) return best;
    if (n < 3) {
        const QPointF a = hull.front(), b = hull.back();
        best.centre = (a + b) / 2;
        best.w = std::max(1e-6, length(b - a));
        best.h = 1e-6;
        best.angle = std::atan2(b.y() - a.y(), b.x() - a.x());
        return best;
    }
    double bestArea = std::numeric_limits<double>::max();
    int far = 0, top = 0, near = 0;
    bool started = false;
    for (int i = 0; i < n; ++i) {
        const QPointF a = hull[size_t(i)], b = hull[size_t((i + 1) % n)];
        const double len = length(b - a);
        if (len < 1e-9) continue;
        const QPointF e = (b - a) / len, normal(-e.y(), e.x());  // the hull's inside is on the normal's side
        auto at = [&](int k) { return hull[size_t(k % n)]; };
        if (!started) {
            for (int k = 0; k < n; ++k) {
                if (dot(at(k), e) > dot(at(far), e)) far = k;
                if (dot(at(k), normal) > dot(at(top), normal)) top = k;
                if (dot(at(k), e) < dot(at(near), e)) near = k;
            }
            started = true;
        } else {
            for (int g = 0; g < n && dot(at(far + 1), e) > dot(at(far), e) + 1e-9; ++g) far = (far + 1) % n;
            for (int g = 0; g < n && dot(at(top + 1), normal) > dot(at(top), normal) + 1e-9; ++g) top = (top + 1) % n;
            for (int g = 0; g < n && dot(at(near + 1), e) < dot(at(near), e) - 1e-9; ++g) near = (near + 1) % n;
        }
        const double lo = dot(at(near), e), hi = dot(at(far), e);
        const double base = dot(a, normal), height = dot(at(top), normal) - base;
        const double area = (hi - lo) * height;
        if (area < bestArea) {
            bestArea = area;
            best.w = hi - lo;
            best.h = height;
            best.angle = std::atan2(e.y(), e.x());
            best.centre = e * ((lo + hi) / 2) + normal * (base + height / 2);
        }
    }
    return best;
}

// A straight line: a point on it and its direction (unit length).
struct Line2
{
    QPointF p, d;
};

std::optional<QPointF> intersection(const Line2 &a, const Line2 &b)
{
    const double c = a.d.x() * b.d.y() - a.d.y() * b.d.x();
    if (std::abs(c) < 1e-9) return std::nullopt;
    const QPointF q = b.p - a.p;
    const double t = (q.x() * b.d.y() - q.y() * b.d.x()) / c;
    return a.p + a.d * t;
}

double distanceTo(const Line2 &l, QPointF p)
{
    const QPointF v = p - l.p;
    return std::abs(v.x() * l.d.y() - v.y() * l.d.x());
}

// The line closest to the points, distances measured square to it (total
// least squares), so a steep side fits as well as a level one.
std::optional<Line2> fitLine(const std::vector<QPointF> &pts)
{
    if (pts.size() < 2) return std::nullopt;
    double mx = 0, my = 0;
    for (const QPointF &p : pts) {
        mx += p.x();
        my += p.y();
    }
    mx /= double(pts.size());
    my /= double(pts.size());
    double sxx = 0, sxy = 0, syy = 0;
    for (const QPointF &p : pts) {
        const double dx = p.x() - mx, dy = p.y() - my;
        sxx += dx * dx;
        sxy += dx * dy;
        syy += dy * dy;
    }
    if (sxx + syy < 1e-12) return std::nullopt;
    const double a = 0.5 * std::atan2(2 * sxy, sxx - syy);
    return Line2{QPointF(mx, my), QPointF(std::cos(a), std::sin(a))};
}

// The line again without the points further than `tolerance` from it, a few
// times over: a finger over an edge, a fleck, a word near the edge are not
// the edge. Nothing when fewer than `minimum` points agree.
std::optional<Line2> robustLine(std::vector<QPointF> pts, double tolerance, size_t minimum)
{
    if (pts.size() < minimum) return std::nullopt;
    auto line = fitLine(pts);
    for (int round = 0; round < 4 && line; ++round) {
        std::vector<double> residuals;
        for (const QPointF &p : pts) residuals.push_back(distanceTo(*line, p));
        const double limit = std::max(tolerance, 2.5 * median(residuals));
        std::vector<QPointF> kept;
        for (const QPointF &p : pts)
            if (distanceTo(*line, p) <= limit) kept.push_back(p);
        if (kept.size() < minimum) return std::nullopt;
        if (kept.size() == pts.size()) break;
        pts = std::move(kept);
        line = fitLine(pts);
    }
    return line;
}

// The box again, square to its sides as the outline shows them: a line is
// fitted to the outline along each side, away from the corners, and the box
// is turned to the sides' mean. The smallest box rests on one edge of the
// hull, a step between whole pixels; a bent corner or a speck beside an edge
// can tilt it, and four sides together are steadier than any one edge.
Box refinedBox(const Box &box, const std::vector<QPointF> &outline, const std::vector<QPointF> &hull)
{
    if (box.w < 8 || box.h < 8 || outline.size() < 16 || hull.size() < 3) return box;
    const QPointF u = box.axisU(), v = box.axisV();
    const double tolerance = std::max(1.5, 0.02 * std::min(box.w, box.h));
    std::array<std::vector<QPointF>, 4> sides;  // in the box's frame: top, right, bottom, left
    for (const QPointF &p : outline) {
        const QPointF d = p - box.centre;
        const double s = dot(d, u), t = dot(d, v);
        if (std::abs(t + box.h / 2) <= tolerance && std::abs(s) <= 0.4 * box.w) sides[0].emplace_back(s, t);
        else if (std::abs(s - box.w / 2) <= tolerance && std::abs(t) <= 0.4 * box.h) sides[1].emplace_back(s, t);
        else if (std::abs(t - box.h / 2) <= tolerance && std::abs(s) <= 0.4 * box.w) sides[2].emplace_back(s, t);
        else if (std::abs(s + box.w / 2) <= tolerance && std::abs(t) <= 0.4 * box.h) sides[3].emplace_back(s, t);
    }
    double sum = 0, weight = 0;
    for (int k = 0; k < 4; ++k) {
        if (sides[size_t(k)].size() < 8) continue;
        const auto line = fitLine(sides[size_t(k)]);
        if (!line) continue;
        double a = std::atan2(line->d.y(), line->d.x());
        if (k % 2) a -= kPi / 2;  // the left and right sides run down
        while (a > kPi / 2) a -= kPi;  // a line has no direction
        while (a <= -kPi / 2) a += kPi;
        if (std::abs(a) > radians(4)) continue;  // not a side of this box
        sum += a * double(sides[size_t(k)].size());
        weight += double(sides[size_t(k)].size());
    }
    if (weight <= 0) return box;
    Box out;
    out.angle = box.angle + sum / weight;
    const QPointF nu = out.axisU(), nv = out.axisV();
    double lo = 1e300, hi = -1e300, lo2 = 1e300, hi2 = -1e300;
    for (const QPointF &p : hull) {
        lo = std::min(lo, dot(p, nu));
        hi = std::max(hi, dot(p, nu));
        lo2 = std::min(lo2, dot(p, nv));
        hi2 = std::max(hi2, dot(p, nv));
    }
    out.w = hi - lo;
    out.h = hi2 - lo2;
    out.centre = nu * ((lo + hi) / 2) + nv * ((lo2 + hi2) / 2);
    return out;
}

double polygonArea(const std::vector<QPointF> &p)
{
    double twice = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        const QPointF a = p[i], b = p[(i + 1) % p.size()];
        twice += a.x() * b.y() - b.x() * a.y();
    }
    return std::abs(twice) / 2;
}

// The part of convex `subject` inside convex `clip` (Sutherland-Hodgman);
// both go round with positive cross products, as boxes' corners do.
std::vector<QPointF> clipped(std::vector<QPointF> subject, const std::vector<QPointF> &clip)
{
    for (size_t i = 0; i < clip.size() && !subject.empty(); ++i) {
        const QPointF a = clip[i], b = clip[(i + 1) % clip.size()];
        std::vector<QPointF> out;
        for (size_t j = 0; j < subject.size(); ++j) {
            const QPointF p = subject[j], q = subject[(j + 1) % subject.size()];
            const double cp = cross(a, b, p), cq = cross(a, b, q);
            if (cp >= 0) out.push_back(p);
            if ((cp >= 0) != (cq >= 0)) out.push_back(p + (q - p) * (cp / (cp - cq)));
        }
        subject = std::move(out);
    }
    return subject;
}

double segmentDistance(QPointF p, QPointF a, QPointF b)
{
    const QPointF ab = b - a;
    const double l2 = dot(ab, ab);
    const double t = l2 > 0 ? std::clamp(dot(p - a, ab) / l2, 0.0, 1.0) : 0.0;
    return length(p - (a + ab * t));
}

// How far apart two convex polygons are (0 when they overlap).
double gapBetween(const std::vector<QPointF> &a, const std::vector<QPointF> &b)
{
    if (polygonArea(clipped(a, b)) > 0) return 0;
    double best = 1e300;
    for (size_t i = 0; i < a.size(); ++i)
        for (size_t j = 0; j < b.size(); ++j) {
            best = std::min(best, segmentDistance(a[i], b[j], b[(j + 1) % b.size()]));
            best = std::min(best, segmentDistance(b[j], a[i], a[(i + 1) % a.size()]));
        }
    return best;
}

// The difference between two angles of a rectangle's sides, folded into
// [0, 45] degrees: a rectangle looks the same turned a quarter.
double sideAngleDifference(double a, double b)
{
    double d = std::fmod(std::abs(a - b), kPi / 2);
    return degreesOf(std::min(d, kPi / 2 - d));
}

// -------------------------------------------------------------------- light

// The paper's colour across a page, block by block: what a scanner's lamp
// would have made white there. See lightOf().
struct Light
{
    int cols = 1, rows = 1;
    double blockW = 1, blockH = 1;  // a block's size, in the measured page's pixels
    std::vector<float> r{1.f}, g{1.f}, b{1.f};  // 0..1

    // The paper's colour at (x, y), bilinear between the blocks' middles.
    void at(double x, double y, float &R, float &G, float &B) const
    {
        const double fx = std::clamp(x / blockW - 0.5, 0.0, double(cols - 1));
        const double fy = std::clamp(y / blockH - 0.5, 0.0, double(rows - 1));
        const int x0 = int(fx), y0 = int(fy), x1 = std::min(x0 + 1, cols - 1), y1 = std::min(y0 + 1, rows - 1);
        const float ax = float(fx - x0), ay = float(fy - y0);
        auto mix = [&](const std::vector<float> &c) {
            const float top = c[size_t(y0 * cols + x0)] * (1 - ax) + c[size_t(y0 * cols + x1)] * ax;
            const float bottom = c[size_t(y1 * cols + x0)] * (1 - ax) + c[size_t(y1 * cols + x1)] * ax;
            return top * (1 - ay) + bottom * ay;
        };
        R = mix(r);
        G = mix(g);
        B = mix(b);
    }
};

// Each block's value from its neighbours (and itself): the largest, the
// smallest or the mean of those that have one. Missing values are negative.
std::vector<double> neighbourhood(const std::vector<double> &grid, int cols, int rows, int mode)
{
    std::vector<double> out(grid.size(), -1);
    for (int cy = 0; cy < rows; ++cy)
        for (int cx = 0; cx < cols; ++cx) {
            double acc = mode == 0 ? -1e300 : mode == 1 ? 1e300 : 0;
            int n = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int x = cx + dx, y = cy + dy;
                    if (x < 0 || y < 0 || x >= cols || y >= rows) continue;
                    const double v = grid[size_t(y * cols + x)];
                    if (v < 0) continue;
                    acc = mode == 0 ? std::max(acc, v) : mode == 1 ? std::min(acc, v) : acc + v;
                    ++n;
                }
            if (n) out[size_t(cy * cols + cx)] = mode == 2 ? acc / n : acc;
        }
    return out;
}

// The light across a page, measured: PDFMason's evenedOut. How the light is
// measured matters more than anything else in a cleaned-up scan. Blurring a
// max-filtered copy takes every large dark thing for dark paper and bleaches
// it (a photo on the page, a shaded table cell); one smooth surface over the
// page removes a gradient but can't follow a phone's shadow, which is local.
// So: the page is cut into blocks of about 1/32 of its long side; each
// block's brightest tenth is the paper there (print covers less than that of
// any block); a block far darker than paper gets under a shadow, or not the
// paper's colour, is something printed and left out; and a block counts only
// when it can be reached from the brightest paper by GRADUAL steps, because
// light changes gradually even at a shadow's edge while print changes at
// once (a neutral grey panel stays grey instead of being whitened). A closing
// over the neighbours takes out whatever is printed smaller than the window,
// the gaps are filled from their neighbours and the map is smoothed. The
// paper's colour is kept block by block, which takes out the warm cast of
// indoor light where it falls. The honest limit: a large neutral grey area
// several blocks across both ways is taken for shadowed paper and lightened.
Light lightOf(const QImage &page)
{
    Light light;
    light.blockW = std::max(1, page.width());
    light.blockH = std::max(1, page.height());
    const Reduced small = reducedCopy(page, 384);
    const int w = small.image.width(), h = small.image.height();
    if (w < 8 || h < 8) return light;
    const int side = std::max(4, std::max(w, h) / 32);
    const int cols = (w + side - 1) / side, rows = (h + side - 1) / side, count = cols * rows;
    std::vector<double> L(static_cast<size_t>(count)), R(static_cast<size_t>(count)), G(static_cast<size_t>(count)), B(static_cast<size_t>(count));
    std::vector<std::array<int, 4>> values;
    for (int by = 0; by < rows; ++by)
        for (int bx = 0; bx < cols; ++bx) {
            values.clear();
            for (int y = by * side; y < std::min(h, (by + 1) * side); ++y) {
                const auto *line = reinterpret_cast<const QRgb *>(small.image.constScanLine(y));
                for (int x = bx * side; x < std::min(w, (bx + 1) * side); ++x) {
                    const int r = qRed(line[x]), g = qGreen(line[x]), b = qBlue(line[x]);
                    values.push_back({(r * 3 + g * 6 + b) / 10, r, g, b});
                }
            }
            const size_t top = std::max<size_t>(1, values.size() / 10);
            std::nth_element(values.begin(), values.begin() + qsizetype(top - 1), values.end(),
                             [](const auto &a, const auto &b) { return a[0] > b[0]; });
            double l = 0, r = 0, g = 0, b = 0;
            for (size_t i = 0; i < top; ++i) {
                l += values[i][0];
                r += values[i][1];
                g += values[i][2];
                b += values[i][3];
            }
            const size_t i = size_t(by * cols + bx);
            L[i] = l / double(top) / 255;
            R[i] = r / double(top) / 255;
            G[i] = g / double(top) / 255;
            B[i] = b / double(top) / 255;
        }
    const double reference = percentile(L, 0.9);
    if (reference < 0.05) return light;  // nothing like paper: leave the page as it is

    // The paper's tint, from the brighter blocks.
    double tr = 0, tg = 0, tb = 0;
    int n = 0;
    for (int i = 0; i < count; ++i)
        if (L[size_t(i)] >= 0.8 * reference && L[size_t(i)] > 0) {
            tr += R[size_t(i)] / L[size_t(i)];
            tg += G[size_t(i)] / L[size_t(i)];
            tb += B[size_t(i)] / L[size_t(i)];
            ++n;
        }
    if (n == 0) return light;
    tr /= n;
    tg /= n;
    tb /= n;

    // Paper: not far darker than paper ever gets under a shadow, and the
    // paper's colour. A dark photograph, a coloured panel: left out.
    std::vector<double> candidate(static_cast<size_t>(count), -1);
    for (int i = 0; i < count; ++i) {
        const double l = L[size_t(i)];
        if (l < 0.3 * reference || l <= 0) continue;
        const double off = std::max({std::abs(R[size_t(i)] / l - tr), std::abs(G[size_t(i)] / l - tg),
                                     std::abs(B[size_t(i)] / l - tb)});
        if (off <= 0.12) candidate[size_t(i)] = l;
    }
    // ...and reached from the brightest paper by gradual steps.
    std::vector<double> level(static_cast<size_t>(count), -1);
    std::deque<int> queue;
    for (int i = 0; i < count; ++i)
        if (candidate[size_t(i)] >= 0.8 * reference) {
            level[size_t(i)] = candidate[size_t(i)];
            queue.push_back(i);
        }
    while (!queue.empty()) {
        const int i = queue.front();
        queue.pop_front();
        const int cx = i % cols, cy = i / cols;
        const int next[4][2] = {{cx - 1, cy}, {cx + 1, cy}, {cx, cy - 1}, {cx, cy + 1}};
        for (const auto &p : next) {
            if (p[0] < 0 || p[1] < 0 || p[0] >= cols || p[1] >= rows) continue;
            const size_t j = size_t(p[1] * cols + p[0]);
            const double here = level[size_t(i)], there = candidate[j];
            if (level[j] >= 0 || there < 0 || std::abs(there - here) > 0.25 * std::max(here, there)) continue;
            level[j] = there;
            queue.push_back(int(j));
        }
    }
    const std::vector<double> found = level;
    // The closing: print smaller than the window out of the light.
    level = neighbourhood(level, cols, rows, 0);
    level = neighbourhood(level, cols, rows, 1);
    for (int round = 0; round < cols + rows; ++round) {
        if (std::none_of(level.begin(), level.end(), [](double v) { return v < 0; })) break;
        const auto filled = neighbourhood(level, cols, rows, 2);
        for (size_t i = 0; i < level.size(); ++i)
            if (level[i] < 0) level[i] = filled[i];
    }
    if (std::any_of(level.begin(), level.end(), [](double v) { return v < 0; })) return light;
    level = neighbourhood(level, cols, rows, 2);

    // The paper's colour block by block, where it is paper; filled and smoothed as the light is.
    std::array<std::vector<double>, 3> tint;
    for (int c = 0; c < 3; ++c) {
        const std::vector<double> &channel = c == 0 ? R : c == 1 ? G : B;
        const double fallback = c == 0 ? tr : c == 1 ? tg : tb;
        auto &t = tint[size_t(c)];
        t.assign(size_t(count), -1);
        for (int i = 0; i < count; ++i)
            if (found[size_t(i)] >= 0) t[size_t(i)] = channel[size_t(i)] / L[size_t(i)];
        for (int round = 0; round < cols + rows; ++round) {
            if (std::none_of(t.begin(), t.end(), [](double v) { return v < 0; })) break;
            const auto filled = neighbourhood(t, cols, rows, 2);
            for (size_t i = 0; i < t.size(); ++i)
                if (t[i] < 0) t[i] = filled[i];
        }
        t = neighbourhood(t, cols, rows, 2);
        for (double &v : t)
            if (v < 0) v = fallback;
    }
    const double brightest = *std::max_element(level.begin(), level.end());
    light.cols = cols;
    light.rows = rows;
    light.blockW = side / small.sx;
    light.blockH = side / small.sy;
    light.r.assign(size_t(count), 1);
    light.g.assign(size_t(count), 1);
    light.b.assign(size_t(count), 1);
    for (int i = 0; i < count; ++i) {
        const double l = std::max(level[size_t(i)], 0.3 * brightest);
        light.r[size_t(i)] = float(std::clamp(l * tint[0][size_t(i)], 1.0 / 255, 1.0));
        light.g[size_t(i)] = float(std::clamp(l * tint[1][size_t(i)], 1.0 / 255, 1.0));
        light.b[size_t(i)] = float(std::clamp(l * tint[2][size_t(i)], 1.0 / 255, 1.0));
    }
    return light;
}

// How dark each pixel is against the paper around it, 0 for paper and 255
// for black, with the light divided out first: a shadow or a lamp's fall-off
// is not ink. For the analyses, on a reduced copy.
Plane darknessOf(const QImage &rgb32)
{
    const Light light = lightOf(rgb32);
    const int w = rgb32.width(), h = rgb32.height();
    Plane d(w, h);
    for (int y = 0; y < h; ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(rgb32.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            float R, G, B;
            light.at(x + 0.5, y + 0.5, R, G, B);
            const float paper = std::max(1.f, (3 * R + 6 * G + B) / 10 * 255);
            const float l = (3 * qRed(line[x]) + 6 * qGreen(line[x]) + qBlue(line[x])) / 10.f;
            d.at(x, y) = 255 * std::max(0.f, 1 - l / paper);
        }
    }
    return d;
}

// The page with its light divided out, each pixel's ratio to the paper there
// (1 for paper) put through `curve` (indexed by the ratio x 1024): RGB32, or
// grey from the evened colour.
QImage evenedPage(const QImage &page, const Light &light, const std::vector<uint8_t> &curve, bool grey)
{
    const QImage src = asRgb32(page);
    const int w = src.width(), h = src.height();
    QImage out(w, h, grey ? QImage::Format_Grayscale8 : QImage::Format_RGB32);
    out.setDotsPerMeterX(page.dotsPerMeterX());
    out.setDotsPerMeterY(page.dotsPerMeterY());
    // The field inverted, block by block; interpolated down each column of
    // blocks once per row, and across per pixel.
    const int cols = light.cols, rows = light.rows;
    std::vector<float> ir(static_cast<size_t>(cols * rows)), ig(ir.size()), ib(ir.size());
    for (size_t i = 0; i < ir.size(); ++i) {
        ir[i] = 1.f / light.r[i];
        ig[i] = 1.f / light.g[i];
        ib[i] = 1.f / light.b[i];
    }
    std::vector<int> x0(static_cast<size_t>(w)), x1(static_cast<size_t>(w));
    std::vector<float> ax(static_cast<size_t>(w));
    for (int x = 0; x < w; ++x) {
        const double fx = std::clamp((x + 0.5) / light.blockW - 0.5, 0.0, double(cols - 1));
        x0[size_t(x)] = int(fx);
        x1[size_t(x)] = std::min(int(fx) + 1, cols - 1);
        ax[size_t(x)] = float(fx - int(fx));
    }
    std::vector<float> cr(static_cast<size_t>(cols)), cg(static_cast<size_t>(cols)), cb(static_cast<size_t>(cols));
    const int top = int(curve.size()) - 1;
    for (int y = 0; y < h; ++y) {
        const double fy = std::clamp((y + 0.5) / light.blockH - 0.5, 0.0, double(rows - 1));
        const int y0 = int(fy), y1 = std::min(y0 + 1, rows - 1);
        const float ay = float(fy - y0);
        for (int c = 0; c < cols; ++c) {
            cr[size_t(c)] = ir[size_t(y0 * cols + c)] * (1 - ay) + ir[size_t(y1 * cols + c)] * ay;
            cg[size_t(c)] = ig[size_t(y0 * cols + c)] * (1 - ay) + ig[size_t(y1 * cols + c)] * ay;
            cb[size_t(c)] = ib[size_t(y0 * cols + c)] * (1 - ay) + ib[size_t(y1 * cols + c)] * ay;
        }
        const auto *in = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        uchar *o = out.scanLine(y);
        for (int x = 0; x < w; ++x) {
            const size_t a = size_t(x0[size_t(x)]), b = size_t(x1[size_t(x)]);
            const float t = ax[size_t(x)];
            const float fr = cr[a] + (cr[b] - cr[a]) * t, fg = cg[a] + (cg[b] - cg[a]) * t,
                        fb = cb[a] + (cb[b] - cb[a]) * t;
            const float qr = qRed(in[x]) * fr * (1024.f / 255), qg = qGreen(in[x]) * fg * (1024.f / 255),
                        qb = qBlue(in[x]) * fb * (1024.f / 255);
            if (grey) {
                const int q = int(0.299f * qr + 0.587f * qg + 0.114f * qb);
                o[x] = curve[size_t(std::min(q, top))];
            } else {
                reinterpret_cast<QRgb *>(o)[x] = qRgb(curve[size_t(std::min(int(qr), top))],
                                                      curve[size_t(std::min(int(qg), top))],
                                                      curve[size_t(std::min(int(qb), top))]);
            }
        }
    }
    return out;
}

// Paper white and ink deep: a white point a little under the evened paper (so
// its grain goes to white rather than to a grey speckle) and a gamma that
// darkens the middle tones, where printed ink sits. PDFMason's 0.88 white and
// 1.25 gamma were in linear light; these are their equivalents on sRGB values.
std::vector<uint8_t> inkCurve()
{
    std::vector<uint8_t> c(1201);
    for (size_t i = 0; i < c.size(); ++i) {
        const double t = std::min(1.0, double(i) / 1024 / 0.93);
        c[i] = uint8_t(std::lround(255 * std::pow(t, 1.2)));
    }
    return c;
}

std::vector<uint8_t> linearCurve()
{
    std::vector<uint8_t> c(1201);
    for (size_t i = 0; i < c.size(); ++i) c[i] = uint8_t(std::min<long>(255, std::lround(double(i) * 255 / 1024)));
    return c;
}

// ------------------------------------------------------------------- deskew

// The ink that can line up: dark pixels of regions no thicker than a heavy
// line of print. A photograph or a dark panel on a page is one thick region,
// and left in, its mass swamps the comb the lines of text make.
struct InkPoint
{
    float x, y, weight;
};

std::vector<InkPoint> lineInk(const Plane &dark)
{
    Mask ink(dark.w, dark.h);
    for (size_t i = 0; i < ink.v.size(); ++i) ink.v[i] = dark.v[i] > 60;
    std::vector<int> labels;
    const auto comps = componentsOf(ink, labels);
    const double thickest = std::max(4.0, 0.025 * std::min(dark.w, dark.h));
    std::vector<uint8_t> keep(comps.size());
    for (size_t k = 0; k < comps.size(); ++k) {
        const Component &c = comps[k];
        keep[k] = c.area >= 2 && double(c.area) / std::max(c.width(), c.height()) <= thickest;
    }
    std::vector<InkPoint> pts;
    for (int y = 0; y < dark.h; ++y)
        for (int x = 0; x < dark.w; ++x) {
            const int l = labels[size_t(y) * size_t(dark.w) + size_t(x)];
            if (l >= 0 && keep[size_t(l)]) pts.push_back({float(x) + 0.5f, float(y) + 0.5f, dark.at(x, y) / 255});
        }
    return pts;
}

// The projection profile's sharpness at one angle: the ink turned by
// `degrees` (anticlockwise as seen) and summed per row, each point shared
// between the two rows it falls between so the score changes smoothly with
// the angle; the sum of squares is largest when the rows line up with the
// lines (a comb of peaks and gaps).
double profileScore(const std::vector<InkPoint> &pts, double degrees, double cx, double cy,
                    std::vector<double> &profile)
{
    const double a = radians(degrees), c = std::cos(a), s = std::sin(a);
    const double offset = double(profile.size()) / 2;
    std::fill(profile.begin(), profile.end(), 0.0);
    const int last = int(profile.size()) - 1;
    for (const InkPoint &p : pts) {
        const double y = (p.y - cy) * c - (p.x - cx) * s + offset;
        const int b = int(y);
        if (b < 0 || b >= last) continue;
        const double f = y - b;
        profile[size_t(b)] += p.weight * (1 - f);
        profile[size_t(b + 1)] += p.weight * f;
    }
    double sum = 0;
    for (double v : profile) sum += v * v;
    return sum;
}
} // namespace

std::optional<double> ScanImaging::deskewDegrees(const QImage &page)
{
    if (page.isNull() || page.width() < 16 || page.height() < 16) return std::nullopt;
    const Reduced small = reducedCopy(page, 1000);
    const Plane dark = darknessOf(small.image);
    const auto pts = lineInk(dark);
    // A nearly blank page, or a photo with no text, has nothing to line up:
    // leave it alone rather than turn it on noise.
    if (double(pts.size()) < double(dark.w) * dark.h / 800) {
        if (tracing()) qDebug() << "deskew: too little ink" << pts.size();
        return std::nullopt;
    }
    const double cx = dark.w / 2.0, cy = dark.h / 2.0;
    std::vector<double> profile(static_cast<size_t>(std::hypot(dark.w, dark.h)) + 8);
    constexpr double limit = 15;

    // A coarse sweep for the neighbourhood, then a fine one for precision:
    // far cheaper than fine steps across the whole range.
    std::vector<double> coarse;
    double bestAngle = 0, bestScore = -1;
    for (double a = -limit; a <= limit + 1e-9; a += 0.5) {
        const double s = profileScore(pts, a, cx, cy, profile);
        coarse.push_back(s);
        if (s > bestScore) {
            bestScore = s;
            bestAngle = a;
        }
    }
    const double coarseBest = bestAngle;
    std::array<double, 11> fine{};
    for (int i = 0; i < 11; ++i) {
        fine[size_t(i)] = profileScore(pts, coarseBest - 0.5 + 0.1 * i, cx, cy, profile);
        if (fine[size_t(i)] > bestScore) {
            bestScore = fine[size_t(i)];
            bestAngle = coarseBest - 0.5 + 0.1 * i;
        }
    }
    // Between the fine steps: the top of the parabola through the best and its neighbours.
    const int k = int(std::lround((bestAngle - (coarseBest - 0.5)) / 0.1));
    if (k > 0 && k < 10) {
        const double a = fine[size_t(k - 1)], b = fine[size_t(k)], c = fine[size_t(k + 1)];
        const double denominator = a - 2 * b + c;
        if (denominator < 0) bestAngle += 0.1 * std::clamp(0.5 * (a - c) / denominator, -0.5, 0.5);
    }
    // Lines, or not: with text, the best angle stands far above the typical
    // one; with a photo's texture or scattered marks every angle scores much
    // the same.
    const double typical = median(coarse);
    const double contrast = typical > 0 ? bestScore / typical : 0;
    // Text that runs DOWN the page lines up near 90 degrees, and the sweep
    // above then finds some angle where a column of its lines happens to
    // stack (PDFMason measured a sideways page turned 10 degrees wrong). A
    // page on its side is not this function's to straighten.
    double sideways = 0;
    for (double a = 90 - limit; a <= 90 + limit + 1e-9; a += 1)
        sideways = std::max(sideways, profileScore(pts, a, cx, cy, profile));
    if (tracing())
        qDebug() << "deskew: best" << bestAngle << "contrast" << contrast << "sideways" << sideways / bestScore
                 << "ink" << pts.size();
    if (contrast < 1.25 || sideways > bestScore) return std::nullopt;
    // At the edge of the search the detector has run out of range rather than found an angle.
    if (std::abs(bestAngle) >= limit - 0.5) return std::nullopt;
    if (std::abs(bestAngle) < 0.3) return 0.0;
    return std::round(bestAngle * 100) / 100;
}

double ScanImaging::coverScale(QSizeF size, double degrees)
{
    if (size.width() <= 0 || size.height() <= 0) return 1;
    const double a = radians(std::abs(degrees)), c = std::cos(a), s = std::sin(a);
    return std::max((size.width() * c + size.height() * s) / size.width(),
                    (size.width() * s + size.height() * c) / size.height());
}

QImage ScanImaging::turned(const QImage &img, double degrees, bool fillCorners, QColor paper)
{
    if (img.isNull()) return img;
    const bool grey = img.format() == QImage::Format_Grayscale8;
    QImage out(img.size(), QImage::Format_RGB32);
    out.setDotsPerMeterX(img.dotsPerMeterX());
    out.setDotsPerMeterY(img.dotsPerMeterY());
    out.fill(paper);
    {
        QPainter p(&out);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.setRenderHint(QPainter::Antialiasing);
        const double w = img.width(), h = img.height();
        const double k = fillCorners ? coverScale(img.size(), degrees) : 1;
        // QPainter turns clockwise as seen; the reader's angles go the other way.
        p.translate(w / 2, h / 2);
        p.rotate(-degrees);
        p.scale(k, k);
        p.translate(-w / 2, -h / 2);
        p.drawImage(QPointF(0, 0), grey ? img.convertToFormat(QImage::Format_RGB32) : img);
    }
    return grey ? out.convertToFormat(QImage::Format_Grayscale8) : out;
}

// ------------------------------------------------------------------- glass

namespace
{
// A quadratic in the glass's coordinates scaled to -1..1.
struct Quadratic
{
    std::array<double, 6> c{};
    static std::array<double, 6> terms(double u, double v) { return {1, u, v, u * u, u * v, v * v}; }
    double at(double u, double v) const
    {
        return c[0] + c[1] * u + c[2] * v + c[3] * u * u + c[4] * u * v + c[5] * v * v;
    }
};

// A region lying on the glass.
struct Piece
{
    Box box;  // normalised: angle in (-45, 45] degrees
    std::vector<QPointF> outline;
    std::vector<QPointF> hull;
    double area = 0;  // pixels of the region itself
    QRectF bounds;
};

// The glass, read: its own colour, what lies on it and the regions that make.
struct Glass
{
    int w = 0, h = 0;
    Rgb raw;                          // as scanned
    Rgb colour;                       // lightly smoothed
    std::array<Quadratic, 3> model;   // the glass's colour, a smooth surface per channel
    double threshold = 20;            // how far from it a colour must be to be something lying there
    Mask mask;
    std::vector<Piece> pieces;        // the glass's edge and the smallest specks left out

    Colour3 backgroundAt(double x, double y) const
    {
        const double u = 2 * x / w - 1, v = 2 * y / h - 1;
        return {model[0].at(u, v), model[1].at(u, v), model[2].at(u, v)};
    }
};

// The glass's own edge: scanners show a strip along one or two sides (the
// frame, the lid's rim, a shadow). It touches the border, is thin, and runs
// along much of it. It is taken out before anything is joined, so that a
// photo laid near it isn't joined to it; a photo touching the border reaches
// further in and is left alone, and so is the tip of a turned photo's corner
// (too short a stretch).
void clearEdgeStrips(Mask &m, double fraction)
{
    for (int side = 0; side < 4; ++side) {
        const bool across = side % 2 == 0;  // top and bottom run along x
        const int along = across ? m.w : m.h, depth = across ? m.h : m.w;
        const int maxRun = std::max(3, int(fraction * depth));
        auto pixel = [&](int i, int r) -> uint8_t & {
            switch (side) {
            case 0: return m.at(i, r);
            case 1: return m.at(m.w - 1 - r, i);
            case 2: return m.at(i, m.h - 1 - r);
            default: return m.at(r, i);
            }
        };
        std::vector<int> run(static_cast<size_t>(along), 0);
        for (int i = 0; i < along; ++i) {
            int r = 0;
            while (r < depth && pixel(i, r)) ++r;
            run[size_t(i)] = r > 0 && r <= maxRun && r < depth ? r : 0;
        }
        int start = -1;
        for (int i = 0; i <= along; ++i) {
            if (i < along && run[size_t(i)] > 0) {
                if (start < 0) start = i;
                continue;
            }
            if (start >= 0 && i - start >= 0.15 * along)
                for (int j = start; j < i; ++j)
                    for (int r = 0; r < run[size_t(j)]; ++r) pixel(j, r) = 0;
            start = -1;
        }
    }
}

Piece pieceOf(std::vector<QPointF> outline)
{
    Piece p;
    p.hull = convexHull(outline);
    p.box = normalised(refinedBox(minAreaBox(p.hull), outline, p.hull));
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const QPointF &q : p.hull) {
        x0 = std::min(x0, q.x());
        y0 = std::min(y0, q.y());
        x1 = std::max(x1, q.x());
        y1 = std::max(y1, q.y());
    }
    p.bounds = QRectF(QPointF(x0, y0), QPointF(x1, y1));
    p.outline = std::move(outline);
    return p;
}

// Items laid touching come out as one region: two rectangles joined at a
// corner or along a stretch of edge, far from filling the rectangle round
// them both. Shrinking the region a step at a time parts them where they
// touch (a corner or a narrow neck goes first), and each part then takes back
// the pixels nearest it. The parting is kept only when every part is a solid
// rectangle of its own and they lie at different angles: one photo with a
// corner the lid's shade is an L of two solid rectangles too, at one angle.
std::vector<Piece> partedPieces(const std::vector<int> &labels, int w, int id, const Component &c, double frame,
                                int shortSide)
{
    const int bw = c.width() + 2, bh = c.height() + 2;
    Mask region(bw, bh);
    for (int y = c.y0; y <= c.y1; ++y)
        for (int x = c.x0; x <= c.x1; ++x)
            region.at(x - c.x0 + 1, y - c.y0 + 1) = labels[size_t(y) * size_t(w) + size_t(x)] == id;
    for (int r = 2; r <= std::max(2, int(0.04 * shortSide)); r = r * 3 / 2 + 1) {
        const Mask core = morph(region, r, false);
        std::vector<int> coreLabels;
        const auto cores = componentsOf(core, coreLabels);
        std::vector<int> big;
        for (size_t k = 0; k < cores.size(); ++k)
            if (cores[k].area >= 0.0008 * frame) big.push_back(int(k));
        if (big.empty()) break;
        if (big.size() < 2) continue;
        // Each pixel of the region to the part it is nearest, growing them back together.
        std::vector<int> owner(size_t(bw) * size_t(bh), -1);
        std::deque<int> queue;
        for (size_t i = 0; i < owner.size(); ++i) {
            const auto at = std::find(big.begin(), big.end(), coreLabels[i]);
            if (at != big.end()) {
                owner[i] = int(at - big.begin());
                queue.push_back(int(i));
            }
        }
        while (!queue.empty()) {
            const int i = queue.front();
            queue.pop_front();
            const int x = i % bw, y = i / bw;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= bw || ny >= bh) continue;
                    const size_t j = size_t(ny) * size_t(bw) + size_t(nx);
                    if (owner[j] >= 0 || !region.v[j]) continue;
                    owner[j] = owner[size_t(i)];
                    queue.push_back(int(j));
                }
        }
        std::vector<Piece> parts;
        for (size_t k = 0; k < big.size(); ++k) {
            Component part;
            part.x0 = bw;
            part.y0 = bh;
            for (int y = 0; y < bh; ++y)
                for (int x = 0; x < bw; ++x)
                    if (owner[size_t(y) * size_t(bw) + size_t(x)] == int(k)) {
                        ++part.area;
                        part.x0 = std::min(part.x0, x);
                        part.x1 = std::max(part.x1, x);
                        part.y0 = std::min(part.y0, y);
                        part.y1 = std::max(part.y1, y);
                    }
            std::vector<QPointF> outline = outlineOf(owner, bw, int(k), part);
            for (QPointF &q : outline) q += QPointF(c.x0 - 1, c.y0 - 1);
            Piece piece = pieceOf(std::move(outline));
            piece.area = part.area;
            if (piece.box.area() <= 0 || piece.area / piece.box.area() < 0.85) return {};
            parts.push_back(std::move(piece));
        }
        double widest = 0;
        for (size_t i = 0; i < parts.size(); ++i)
            for (size_t j = i + 1; j < parts.size(); ++j)
                widest = std::max(widest, sideAngleDifference(parts[i].box.angle, parts[j].box.angle));
        if (tracing()) qDebug() << "glass: a region parts in" << parts.size() << "at radius" << r << "angles apart" << widest;
        return widest > 3 ? parts : std::vector<Piece>{};
    }
    return {};
}

// The glass read from its preview: what is the glass, what lies on it, and
// the regions.
//
// The glass's colour is learned from a ring just inside the borders (items
// rarely cover most of it) and then fitted as a smooth surface: a scanner's
// lid is lit unevenly, brighter under the middle of the lamp and falling off
// towards the hinge, and one flat colour would take the fall-off for
// something lying there. The surface is refitted as it learns which pixels
// are glass, and the threshold is set from how far glass pixels stray from
// it. A white receipt on a white lid differs by little more than that, so
// edges count too: a sheet's edge casts a thin shadow line on a lid scan, and
// a closed outline is filled in.
Glass glassOf(const QImage &small)
{
    Glass g;
    g.w = small.width();
    g.h = small.height();
    const int w = g.w, h = g.h;
    const int longSide = std::max(w, h), shortSide = std::min(w, h);
    g.raw = planesOf(small);
    const Rgb &raw = g.raw;
    g.colour = Rgb{boxBlur(raw.r, 1), boxBlur(raw.g, 1), boxBlur(raw.b, 1)};
    auto colourAtPixel = [&](int x, int y) {
        const size_t i = size_t(y) * size_t(w) + size_t(x);
        return Colour3{g.colour.r.v[i], g.colour.g.v[i], g.colour.b.v[i]};
    };

    // The glass's colour from its four corners, just inside the frame: a
    // sheet pushed into a corner of the glass (where people put it) covers
    // one corner and much of two sides, so a ring round the whole border can
    // be half paper, but three corners are still glass. The corner that
    // agrees with the most others is the glass.
    const int in0 = std::max(1, int(0.01 * shortSide)), in1 = std::max(in0 + 4, int(0.05 * shortSide));
    std::array<std::vector<Colour3>, 4> patches;
    for (int corner = 0; corner < 4; ++corner)
        for (int dy = in0; dy <= in1; dy += 2)
            for (int dx = in0; dx <= in1; dx += 2) {
                const int x = corner % 2 ? w - 1 - dx : dx, y = corner / 2 ? h - 1 - dy : dy;
                if (x >= 0 && y >= 0 && x < w && y < h) patches[size_t(corner)].push_back(colourAtPixel(x, y));
            }
    auto medianOf = [](const std::vector<Colour3> &c) {
        std::vector<double> r, gg, b;
        for (const Colour3 &q : c) {
            r.push_back(q.r);
            gg.push_back(q.g);
            b.push_back(q.b);
        }
        return Colour3{median(r), median(gg), median(b)};
    };
    std::array<Colour3, 4> cornerColour;
    for (size_t i = 0; i < 4; ++i) cornerColour[i] = medianOf(patches[i]);
    size_t best = 0;
    int bestVotes = -1;
    for (size_t i = 0; i < 4; ++i) {
        int votes = 0;
        for (size_t j = 0; j < 4; ++j) votes += distance(cornerColour[i], cornerColour[j]) <= 24;
        if (votes > bestVotes) {
            bestVotes = votes;
            best = i;
        }
    }
    // Gathered closely round the winner: a white sheet in one corner can be
    // as near a lid corner as the lid's far corner is.
    std::vector<Colour3> glassSamples;
    for (size_t i = 0; i < 4; ++i)
        if (distance(cornerColour[i], cornerColour[best]) <= 14)
            glassSamples.insert(glassSamples.end(), patches[i].begin(), patches[i].end());
    const Colour3 ring = medianOf(glassSamples);
    std::vector<double> spread;
    for (const Colour3 &c : glassSamples) spread.push_back(distance(c, ring));
    double threshold = std::clamp(3 * median(spread), 14.0, 80.0);
    g.model[0].c = {ring.r, 0, 0, 0, 0, 0};
    g.model[1].c = {ring.g, 0, 0, 0, 0, 0};
    g.model[2].c = {ring.b, 0, 0, 0, 0, 0};

    // The surface, refitted to the pixels near it.
    for (int round = 0; round < 4; ++round) {
        std::vector<double> a(36, 0.0);
        std::array<std::vector<double>, 3> b{std::vector<double>(6, 0.0), std::vector<double>(6, 0.0),
                                             std::vector<double>(6, 0.0)};
        int used = 0;
        for (int y = 1; y < h; y += 3)
            for (int x = 1; x < w; x += 3) {
                const Colour3 c = colourAtPixel(x, y);
                if (distance(c, g.backgroundAt(x + 0.5, y + 0.5)) > threshold) continue;
                const auto t = Quadratic::terms(2 * (x + 0.5) / w - 1, 2 * (y + 0.5) / h - 1);
                for (int i = 0; i < 6; ++i) {
                    for (int j = 0; j < 6; ++j) a[size_t(i * 6 + j)] += t[size_t(i)] * t[size_t(j)];
                    b[0][size_t(i)] += t[size_t(i)] * c.r;
                    b[1][size_t(i)] += t[size_t(i)] * c.g;
                    b[2][size_t(i)] += t[size_t(i)] * c.b;
                }
                ++used;
            }
        if (used < 60) break;
        for (int ch = 0; ch < 3; ++ch) {
            const auto solved = solveLinear(a, b[size_t(ch)]);
            if (solved.size() == 6) std::copy(solved.begin(), solved.end(), g.model[size_t(ch)].c.begin());
        }
        std::vector<double> residual;
        for (int y = 1; y < h; y += 3)
            for (int x = 1; x < w; x += 3) {
                const double d = distance(colourAtPixel(x, y), g.backgroundAt(x + 0.5, y + 0.5));
                if (d <= threshold) residual.push_back(d);
            }
        threshold = std::clamp(3.5 * median(residual), 12.0, 80.0);
    }
    g.threshold = threshold;

    // What differs from the glass, by colour or by a step in brightness (on
    // the unsmoothed picture, where a one-pixel shadow line is still sharp).
    const Plane luma = lumaPlane(raw);
    Plane gradient(w, h);
    for (int y = 1; y + 1 < h; ++y)
        for (int x = 1; x + 1 < w; ++x) {
            const float gx = (luma.at(x + 1, y - 1) + 2 * luma.at(x + 1, y) + luma.at(x + 1, y + 1) -
                              luma.at(x - 1, y - 1) - 2 * luma.at(x - 1, y) - luma.at(x - 1, y + 1)) / 8;
            const float gy = (luma.at(x - 1, y + 1) + 2 * luma.at(x, y + 1) + luma.at(x + 1, y + 1) -
                              luma.at(x - 1, y - 1) - 2 * luma.at(x, y - 1) - luma.at(x + 1, y - 1)) / 8;
            gradient.at(x, y) = std::sqrt(gx * gx + gy * gy);
        }
    Mask fg(w, h);
    std::vector<double> glassGradient;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const bool differs = distance(colourAtPixel(x, y), g.backgroundAt(x + 0.5, y + 0.5)) > threshold;
            fg.at(x, y) = differs;
            if (!differs && (x % 3 == 0) && (y % 3 == 0)) glassGradient.push_back(gradient.at(x, y));
        }
    const double edgeLimit = std::max(10.0, 6 * median(glassGradient));
    for (size_t i = 0; i < fg.v.size(); ++i)
        if (gradient.v[i] > edgeLimit) fg.v[i] = 1;

    clearEdgeStrips(fg, 0.025);
    const int joinRadius = std::max(2, int(std::lround(0.004 * longSide)));
    const int speckRadius = std::max(1, int(std::lround(0.003 * longSide)));
    fg = opened(filledHoles(closed(fg, joinRadius)), speckRadius);
    g.mask = fg;

    std::vector<int> labels;
    const auto comps = componentsOf(fg, labels);
    const double frame = double(w) * h;
    for (size_t k = 0; k < comps.size(); ++k) {
        const Component &c = comps[k];
        if (c.area < 0.0002 * frame) continue;
        Piece p = pieceOf(outlineOf(labels, w, int(k), c));
        p.area = c.area;
        if (c.area >= 0.003 * frame && p.area / std::max(1.0, p.box.area()) < 0.85) {
            auto parts = partedPieces(labels, w, int(k), c, frame, shortSide);
            if (!parts.empty()) {
                for (Piece &q : parts) g.pieces.push_back(std::move(q));
                continue;
            }
        }
        const bool touches = c.x0 <= 1 || c.y0 <= 1 || c.x1 >= w - 2 || c.y1 >= h - 2;
        // What is left of the glass's edge: thin and along the border.
        if (touches && std::min(p.box.w, p.box.h) < 0.03 * shortSide) continue;
        // The glass itself, misread (a lid open on a lit room).
        if (p.box.area() > 0.97 * frame && double(c.area) < 0.5 * frame) continue;
        g.pieces.push_back(std::move(p));
    }
    if (tracing())
        qDebug() << "glass:" << w << "x" << h << "background" << ring.r << ring.g << ring.b << "threshold"
                 << threshold << "edges over" << edgeLimit << "pieces" << g.pieces.size();
    return g;
}

bool nearBorder(QPointF a, QPointF b, int w, int h, double margin)
{
    return (a.x() <= margin && b.x() <= margin) || (a.y() <= margin && b.y() <= margin) ||
           (a.x() >= w - margin && b.x() >= w - margin) || (a.y() >= h - margin && b.y() >= h - margin);
}

// Whether two regions are pieces of one item: a photo with a white sky or a
// dark sea on a lid of the same shade comes apart where the picture matches
// the glass.
//  - their rectangles overlap substantially;
//  - or they nearly touch, lie at the same angle, and together still make a
//    rectangle;
//  - or they share two sides exactly (same angle, same width, edges in line)
//    and lie one beyond the other, not far apart: the sky's top and the
//    ground's bottom of one photo. Not when those sides are the glass's own
//    border, which lines up separate photos pushed against it.
bool belongTogether(const Piece &a, const Piece &b, int w, int h)
{
    const auto pa = a.box.polygon(), pb = b.box.polygon();
    const double smaller = std::min(a.box.area(), b.box.area());
    if (smaller <= 0) return false;
    if (polygonArea(clipped(pa, pb)) > 0.2 * smaller) return true;
    const double longSide = std::max(w, h);
    const double gap = gapBetween(pa, pb);
    const double turn = sideAngleDifference(a.box.angle, b.box.angle);
    if (gap <= 0.008 * longSide && turn <= 3) {
        std::vector<QPointF> both = a.hull;
        both.insert(both.end(), b.hull.begin(), b.hull.end());
        const Box joined = minAreaBox(convexHull(both));
        if (joined.area() > 0 && (a.area + b.area) / joined.area() >= 0.75) return true;
    }
    if (turn <= 1 && gap <= 0.06 * longSide) {
        // b in a's frame
        const QPointF u = a.box.axisU(), v = a.box.axisV();
        double s0 = 1e300, s1 = -1e300, t0 = 1e300, t1 = -1e300;
        for (const QPointF &p : pb) {
            s0 = std::min(s0, dot(p - a.box.centre, u));
            s1 = std::max(s1, dot(p - a.box.centre, u));
            t0 = std::min(t0, dot(p - a.box.centre, v));
            t1 = std::max(t1, dot(p - a.box.centre, v));
        }
        const double tol = std::max(1.5, 0.01 * std::max(a.box.w, a.box.h));
        const auto ca = a.box.corners();
        const double margin = std::max(2.0, 0.006 * longSide);
        // Stacked along v: same left and right sides.
        if (std::abs(s0 + a.box.w / 2) <= tol && std::abs(s1 - a.box.w / 2) <= tol &&
            (t0 >= a.box.h / 2 - tol || t1 <= -a.box.h / 2 + tol) &&
            !nearBorder(ca[0], ca[3], w, h, margin) && !nearBorder(ca[1], ca[2], w, h, margin))
            return true;
        // Side by side along u: same top and bottom.
        if (std::abs(t0 + a.box.h / 2) <= tol && std::abs(t1 - a.box.h / 2) <= tol &&
            (s0 >= a.box.w / 2 - tol || s1 <= -a.box.w / 2 + tol) &&
            !nearBorder(ca[0], ca[1], w, h, margin) && !nearBorder(ca[3], ca[2], w, h, margin))
            return true;
    }
    return false;
}

// The regions with the pieces of one item joined, as long as anything joins.
// Specks take part only by lying inside an item's rectangle.
std::vector<Piece> joinedPieces(std::vector<Piece> pieces, int w, int h)
{
    const double frame = double(w) * h;
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t i = 0; i < pieces.size() && !changed; ++i)
            for (size_t j = i + 1; j < pieces.size() && !changed; ++j) {
                const Piece &a = pieces[i], &b = pieces[j];
                const bool tiny = std::min(a.area, b.area) < 0.0015 * frame;
                bool join = false;
                if (tiny) {
                    const auto pa = a.box.polygon(), pb = b.box.polygon();
                    const double smaller = std::min(a.box.area(), b.box.area());
                    join = smaller > 0 && polygonArea(clipped(pa, pb)) > 0.5 * smaller;
                } else {
                    join = belongTogether(a, b, w, h);
                }
                if (!join) continue;
                std::vector<QPointF> outline = a.outline;
                outline.insert(outline.end(), b.outline.begin(), b.outline.end());
                Piece m = pieceOf(std::move(outline));
                m.area = a.area + b.area;
                pieces[i] = std::move(m);
                pieces.erase(pieces.begin() + qsizetype(j));
                changed = true;
            }
    }
    return pieces;
}

// The box's sides moved onto the item's edge as the preview shows it. The
// region is a pixel or two wider than the item (the edge test marks both sides
// of a step, and the colours were softened), and a hair or a speck touching it
// pushes its rectangle out. At 40 places along each side the preview is
// searched across the side for the step from the item to the glass (what lies
// outside must look like glass); the outermost step that is an edge at all is
// the item's, placed between pixels by the parabola through its peak. A line is fitted through
// those places, letting go of the ones that disagree (the hair), and the box
// is rebuilt from the four lines. A side that shows no clear edge (a white
// receipt's unshadowed side on a white lid) keeps where it was.
Box refinedOnGlass(const Glass &g, const Box &box)
{
    if (box.w < 12 || box.h < 12) return box;
    const double reach = std::max(6.0, 0.025 * std::min(g.w, g.h));
    const auto c = box.corners();
    std::array<Line2, 4> lines;
    for (size_t k = 0; k < 4; ++k) {
        const QPointF a = c[k], b = c[(k + 1) % 4];
        const QPointF t = (b - a) / std::max(1e-9, length(b - a));
        QPointF n(t.y(), -t.x());
        if (dot(n, (a + b) / 2 - box.centre) < 0) n = -n;
        lines[k] = Line2{a, t};
        std::vector<QPointF> edge;
        std::vector<double> steps;
        for (int s = 0; s < 40; ++s) {
            const QPointF p = a + (b - a) * (0.1 + 0.8 * s / 39.0);
            steps.assign(size_t(2 * reach + 1), 0.0);
            double strongest = 0;
            for (size_t i = 0; i < steps.size(); ++i) {
                const double o = -reach + double(i);
                const QPointF far = p + n * (o + 2);
                if (far.x() < 0 || far.y() < 0 || far.x() >= g.w || far.y() >= g.h) continue;
                const Colour3 i1 = colourAt(g.raw, p + n * (o - 1)), i2 = colourAt(g.raw, p + n * (o - 2));
                const Colour3 o1 = colourAt(g.raw, p + n * (o + 1)), o2 = colourAt(g.raw, far);
                const Colour3 in{(i1.r + i2.r) / 2, (i1.g + i2.g) / 2, (i1.b + i2.b) / 2};
                const Colour3 out{(o1.r + o2.r) / 2, (o1.g + o2.g) / 2, (o1.b + o2.b) / 2};
                const QPointF outAt = p + n * (o + 1.5);
                if (distance(out, g.backgroundAt(outAt.x(), outAt.y())) > g.threshold) continue;
                steps[i] = distance(in, out);
                strongest = std::max(strongest, steps[i]);
            }
            // The outermost step that is an edge at all, however much stronger
            // one further in is: a print's white border on a white lid steps
            // a little, the picture inside it a lot.
            const double enough = std::max(10.0, g.threshold);
            if (strongest < enough) continue;
            size_t at = steps.size();
            for (size_t i = 0; i < steps.size(); ++i)
                if (steps[i] >= enough) at = i;
            while (at > 0 && steps[at - 1] > steps[at]) --at;
            double o = -reach + double(at);
            if (at > 0 && at + 1 < steps.size()) {
                const double l = steps[at - 1], m = steps[at], r = steps[at + 1];
                const double d = l - 2 * m + r;
                if (d < 0) o += std::clamp(0.5 * (l - r) / d, -0.5, 0.5);
            }
            edge.push_back(p + n * o);
        }
        if (const auto line = robustLine(edge, 1.0, 12)) lines[k] = *line;
    }
    std::array<QPointF, 4> q;
    for (size_t k = 0; k < 4; ++k) {
        const auto p = intersection(lines[(k + 3) % 4], lines[k]);
        if (!p || length(*p - c[k]) > 1.5 * reach) return box;
        q[k] = *p;
    }
    Box out;
    const QPointF across = (q[1] - q[0]) + (q[2] - q[3]);
    out.angle = std::atan2(across.y(), across.x());
    out.centre = (q[0] + q[1] + q[2] + q[3]) / 4;
    out.w = (length(q[1] - q[0]) + length(q[2] - q[3])) / 2;
    out.h = (length(q[3] - q[0]) + length(q[2] - q[1])) / 2;
    return normalised(out);
}

ScanImaging::Item itemOf(const Box &box, double toX, double toY)
{
    ScanImaging::Item item;
    for (const QPointF &p : box.corners()) item.corners << QPointF(p.x() * toX, p.y() * toY);
    item.centre = QPointF(box.centre.x() * toX, box.centre.y() * toY);
    const QPointF across = item.corners[1] - item.corners[0], down = item.corners[3] - item.corners[0];
    item.size = QSizeF(length(across), length(down));
    item.degrees = degreesOf(std::atan2(across.y(), across.x()));
    return item;
}

// How one side of a sheet on the glass looks: whether what is just inside
// (the paper) and just outside (the glass) differ along most of it, and how
// plain the inside is. A text block's edge has print just inside it; a
// sheet's edge has margin.
struct SideLook
{
    double support = 0;
    double insideSpread = 0;
    int samples = 0;
};

SideLook sideLook(const Glass &g, QPointF a, QPointF b, QPointF outward)
{
    SideLook s;
    std::vector<double> insideLuma;
    int supported = 0;
    for (int i = 0; i < 40; ++i) {
        const QPointF p = a + (b - a) * (0.1 + 0.8 * i / 39.0);
        Colour3 in, out;
        bool inside = true;
        // A few pixels off the side either way: clear of the lamp's shadow
        // line and of a pixel or two of error in the box, and still inside
        // any margin a sheet has.
        for (int d = 5; d <= 8; ++d) {
            const QPointF o = p + outward * d;
            if (o.x() < 0 || o.y() < 0 || o.x() >= g.w || o.y() >= g.h) inside = false;
            const Colour3 ci = colourAt(g.colour, p - outward * d), co = colourAt(g.colour, o);
            in.r += ci.r / 4;
            in.g += ci.g / 4;
            in.b += ci.b / 4;
            out.r += co.r / 4;
            out.g += co.g / 4;
            out.b += co.b / 4;
        }
        if (!inside) continue;
        ++s.samples;
        if (distance(in, out) >= std::max(12.0, g.threshold)) ++supported;
        insideLuma.push_back(lumaOf(in.r, in.g, in.b));
    }
    if (s.samples == 0) return s;
    s.support = double(supported) / s.samples;
    const double m = median(insideLuma);
    std::vector<double> deviation;
    for (double v : insideLuma) deviation.push_back(std::abs(v - m));
    s.insideSpread = 1.4826 * median(deviation);
    return s;
}
} // namespace

QList<ScanImaging::Item> ScanImaging::findItems(const QImage &preview)
{
    if (preview.isNull() || preview.width() < 16 || preview.height() < 16) return {};
    const Reduced small = reducedCopy(preview, 1000);
    const Glass glass = glassOf(small.image);
    const int w = glass.w, h = glass.h;
    const double frame = double(w) * h, longSide = std::max(w, h);
    std::vector<Piece> pieces = joinedPieces(glass.pieces, w, h);
    for (Piece &p : pieces) p.box = refinedOnGlass(glass, p.box);
    // Specks, and anything smaller than about a square centimetre on an A4 glass.
    pieces.erase(std::remove_if(pieces.begin(), pieces.end(),
                                [&](const Piece &p) {
                                    return p.area < 0.0015 * frame || std::min(p.box.w, p.box.h) < 0.012 * longSide;
                                }),
                 pieces.end());

    // Reading order: rows top to bottom (an item joins a row when it sits
    // level with the row's first item), each row left to right.
    std::sort(pieces.begin(), pieces.end(),
              [](const Piece &a, const Piece &b) { return a.box.centre.y() < b.box.centre.y(); });
    std::vector<std::vector<const Piece *>> rows;
    for (const Piece &p : pieces) {
        if (!rows.empty()) {
            const Piece &first = *rows.back().front();
            if (p.bounds.top() < first.box.centre.y() && p.box.centre.y() < first.bounds.bottom()) {
                rows.back().push_back(&p);
                continue;
            }
        }
        rows.push_back({&p});
    }
    QList<Item> items;
    for (auto &row : rows) {
        std::sort(row.begin(), row.end(),
                  [](const Piece *a, const Piece *b) { return a->box.centre.x() < b->box.centre.x(); });
        for (const Piece *p : row) items << itemOf(p->box, 1 / small.sx, 1 / small.sy);
    }
    if (tracing())
        for (const Item &i : items) qDebug() << "item at" << i.centre << "size" << i.size << "turn" << i.degrees;
    return items;
}

QImage ScanImaging::cutOut(const QImage &fullScan, const Item &item, double scale)
{
    if (fullScan.isNull() || item.size.isEmpty() || scale <= 0) return {};
    const int w = std::max(1, int(std::lround(item.size.width() * scale)));
    const int h = std::max(1, int(std::lround(item.size.height() * scale)));
    QImage out(w, h, QImage::Format_RGB32);
    out.setDotsPerMeterX(fullScan.dotsPerMeterX());
    out.setDotsPerMeterY(fullScan.dotsPerMeterY());
    out.fill(Qt::white);
    QPainter p(&out);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    // The item's centre to the middle of the cut, turned back by its angle:
    // only the cut's own pixels are drawn, however big the scan.
    p.translate(w / 2.0, h / 2.0);
    p.rotate(-item.degrees);
    p.translate(-item.centre.x() * scale, -item.centre.y() * scale);
    p.drawImage(QPointF(0, 0), fullScan);
    p.end();
    return out;
}

std::optional<ScanImaging::Item> ScanImaging::findPaper(const QImage &preview)
{
    if (preview.isNull() || preview.width() < 16 || preview.height() < 16) return std::nullopt;
    const Reduced small = reducedCopy(preview, 1000);
    const Glass glass = glassOf(small.image);
    const int w = glass.w, h = glass.h;
    const double frame = double(w) * h, longSide = std::max(w, h);
    const std::vector<Piece> pieces = joinedPieces(glass.pieces, w, h);
    if (pieces.empty()) return std::nullopt;
    const auto biggest = std::max_element(pieces.begin(), pieces.end(),
                                          [](const Piece &a, const Piece &b) { return a.area < b.area; });
    const Box box = refinedOnGlass(glass, biggest->box);
    auto refuse = [&](const char *why) {
        if (tracing()) {
            const auto c = box.corners();
            qDebug() << "paper: none," << why << "- the largest region's box" << c[0] << c[1] << c[2] << c[3];
        }
        return std::nullopt;
    };
    // Filling the glass: nothing to crop. A speck: not a sheet.
    if (box.area() > 0.97 * frame) return refuse("it fills the glass");
    if (box.area() < 0.08 * frame) return refuse("too small for a sheet");
    // A sheet is solid once its print is filled in; a text block on a white
    // lid, or several things, is not.
    if (biggest->area / box.area() < 0.9) return refuse("not solid");
    // Everything else on the glass inside it: cropping must not lose anything
    // (ScanAutoCrop's containment rule).
    Box grown = box;
    grown.w += 0.03 * longSide;
    grown.h += 0.03 * longSide;
    const auto allowed = grown.polygon();
    for (const Piece &p : pieces) {
        if (&p == &*biggest) continue;
        for (const QPointF &q : p.hull)
            if (cross(allowed[0], allowed[1], q) < 0 || cross(allowed[1], allowed[2], q) < 0 ||
                cross(allowed[2], allowed[3], q) < 0 || cross(allowed[3], allowed[0], q) < 0)
                return refuse("something lies outside it");
    }
    // Each side that isn't the glass's own border must be a real edge: glass
    // beyond, plain paper within.
    const auto c = box.corners();
    const double margin = std::max(2.0, 0.012 * std::min(w, h));
    for (int k = 0; k < 4; ++k) {
        const QPointF a = c[size_t(k)], b = c[size_t((k + 1) % 4)];
        if (nearBorder(a, b, w, h, margin)) continue;
        const QPointF along = (b - a) / std::max(1e-9, length(b - a));
        QPointF outward(along.y(), -along.x());
        if (dot(outward, (a + b) / 2 - box.centre) < 0) outward = -outward;
        const SideLook s = sideLook(glass, a, b, outward);
        if (tracing()) qDebug() << "paper side" << k << "support" << s.support << "inside spread" << s.insideSpread;
        if (s.samples < 10 || s.support < 0.7 || s.insideSpread > 14) return refuse("an edge isn't clear");
    }
    return itemOf(box, 1 / small.sx, 1 / small.sy);
}

// ------------------------------------------------------------ phone photos

namespace
{
using Quad = std::array<QPointF, 4>;

// What the page's paper looks like in the photo: its colour, and a test for
// "paper-like" that allows for shadow (darker, same hue).
struct PaperLook
{
    double r = 255, g = 255, b = 255, l = 255;
    bool like(const Colour3 &c, double minLevel, double chroma) const
    {
        const double L = (c.r + c.g + c.b) / 3;
        if (L < minLevel * l || L <= 0) return false;
        return std::max({std::abs(c.r / L - r / l), std::abs(c.g / L - g / l), std::abs(c.b / L - b / l)}) <= chroma;
    }
};

// A closed polygon with the corners that add little left out (Douglas-Peucker).
void simplifyRun(const std::vector<QPointF> &p, size_t a, size_t b, double tolerance, std::vector<char> &keep)
{
    if (b <= a + 1) return;
    double worst = -1;
    size_t at = a;
    for (size_t i = a + 1; i < b; ++i) {
        const double d = segmentDistance(p[i], p[a], p[b]);
        if (d > worst) {
            worst = d;
            at = i;
        }
    }
    if (worst > tolerance) {
        keep[at] = 1;
        simplifyRun(p, a, at, tolerance, keep);
        simplifyRun(p, at, b, tolerance, keep);
    }
}

std::vector<QPointF> simplified(const std::vector<QPointF> &ring, double tolerance)
{
    const size_t n = ring.size();
    if (n < 5) return ring;
    size_t far = 0;
    double best = -1;
    for (size_t i = 1; i < n; ++i)
        if (length(ring[i] - ring[0]) > best) {
            best = length(ring[i] - ring[0]);
            far = i;
        }
    std::vector<QPointF> loop(ring);
    loop.push_back(ring[0]);
    std::vector<char> keep(loop.size(), 0);
    keep[0] = keep[far] = keep[n] = 1;
    simplifyRun(loop, 0, far, tolerance, keep);
    simplifyRun(loop, far, n, tolerance, keep);
    std::vector<QPointF> out;
    for (size_t i = 0; i < n; ++i)
        if (keep[i]) out.push_back(loop[i]);
    return out;
}

// The four corners of a convex polygon that enclose the most area, as
// indices round it in order.
std::array<size_t, 4> largestQuad(const std::vector<QPointF> &p)
{
    const size_t n = p.size();
    std::array<size_t, 4> best{0, 1, 2, 3};
    double bestArea = -1;
    auto tri = [&](size_t a, size_t b, size_t c) { return std::abs(cross(p[a], p[b], p[c])) / 2; };
    for (size_t i = 0; i < n; ++i)
        for (size_t k = i + 2; k < n; ++k) {
            if (i == 0 && k == n - 1) continue;
            size_t bj = i + 1, bl = k + 1;
            double aj = -1, al = -1;
            for (size_t j = i + 1; j < k; ++j)
                if (tri(i, j, k) > aj) {
                    aj = tri(i, j, k);
                    bj = j;
                }
            for (size_t l = k + 1; l < n + i; ++l)
                if (tri(k, l % n, i) > al) {
                    al = tri(k, l % n, i);
                    bl = l % n;
                }
            if (aj < 0 || al < 0) continue;
            if (aj + al > bestArea) {
                bestArea = aj + al;
                best = {i, bj, k, bl};
            }
        }
    return best;
}

// Points every `step` along a closed polygon from corner `from` round to
// corner `to`, leaving out `trim` of the way at each end (where a rounded
// or covered corner bends away from the side).
std::vector<QPointF> alongRun(const std::vector<QPointF> &poly, size_t from, size_t to, double step, double trim)
{
    std::vector<QPointF> run;
    for (size_t i = from;; i = (i + 1) % poly.size()) {
        run.push_back(poly[i]);
        if (i == to) break;
    }
    double total = 0;
    for (size_t i = 1; i < run.size(); ++i) total += length(run[i] - run[i - 1]);
    std::vector<QPointF> out;
    double walked = 0;
    for (size_t i = 1; i < run.size(); ++i) {
        const double segment = length(run[i] - run[i - 1]);
        for (double s = 0; s < segment; s += step) {
            const double at = walked + s;
            if (at >= trim * total && at <= (1 - trim) * total) out.push_back(run[i - 1] + (run[i] - run[i - 1]) * (s / segment));
        }
        walked += segment;
    }
    return out;
}

bool convex(const Quad &q)
{
    int positive = 0, negative = 0;
    for (size_t k = 0; k < 4; ++k) {
        const double c = cross(q[k], q[(k + 1) % 4], q[(k + 2) % 4]);
        if (c > 1e-6) ++positive;
        else if (c < -1e-6) ++negative;
    }
    return positive == 4 || negative == 4;
}

double quadArea(const Quad &q) { return polygonArea({q[0], q[1], q[2], q[3]}); }

// The region's outline as four sides: the hull, its four corners that hold
// the most area, and a straight line fitted along each side between them,
// the corners being where those lines meet. The hull bridges whatever pushes
// into the paper (a thumb, a shadow on a corner); the lines put back a corner
// the region lost.
std::optional<Quad> quadOfRegion(const Mask &region)
{
    std::vector<int> labels;
    const auto comps = componentsOf(region, labels);
    if (comps.empty()) return std::nullopt;
    size_t biggest = 0;
    for (size_t k = 1; k < comps.size(); ++k)
        if (comps[k].area > comps[biggest].area) biggest = k;
    const auto hull = convexHull(outlineOf(labels, region.w, int(biggest), comps[biggest]));
    if (hull.size() < 4) return std::nullopt;
    std::vector<QPointF> poly = simplified(hull, 1.0);
    for (double t = 2; poly.size() > 64; t *= 1.5) poly = simplified(hull, t);
    if (poly.size() < 4) return std::nullopt;
    const auto corner = largestQuad(poly);
    const double diag = std::hypot(region.w, region.h);
    std::array<Line2, 4> sides;
    for (size_t k = 0; k < 4; ++k) {
        const QPointF a = poly[corner[k]], b = poly[corner[(k + 1) % 4]];
        const auto line = fitLine(alongRun(poly, corner[k], corner[(k + 1) % 4], 2, 0.12));
        const QPointF d = (b - a) / std::max(1e-9, length(b - a));
        sides[k] = line ? *line : Line2{a, d};
    }
    Quad q;
    for (size_t k = 0; k < 4; ++k) {
        const auto p = intersection(sides[(k + 3) % 4], sides[k]);
        q[k] = p && length(*p - poly[corner[k]]) < 0.15 * diag ? *p : poly[corner[k]];
    }
    return q;
}

// The sides moved onto the paper's edge as the picture shows it. At 40
// places along each side the picture is searched across the side for the
// step from paper (inside) to whatever is beyond; the OUTERMOST strong step
// is the edge, since print near the edge steps from paper to ink as well but
// lies inside. A straight line is fitted through those places, letting go of
// the ones that disagree (a finger, a fleck), and the corners are where the
// lines meet.
Quad refinedQuad(const Quad &q, const Rgb &pic, const PaperLook &paper, double diag)
{
    const QPointF centre = (q[0] + q[1] + q[2] + q[3]) / 4;
    const double reach = std::max(4.0, 0.025 * diag);
    const int w = pic.w(), h = pic.h();
    std::array<Line2, 4> lines;
    for (size_t k = 0; k < 4; ++k) {
        const QPointF a = q[k], b = q[(k + 1) % 4];
        const double len = length(b - a);
        if (len < 8) return q;
        const QPointF t = (b - a) / len;
        QPointF n(-t.y(), t.x());
        if (dot(n, (a + b) / 2 - centre) < 0) n = -n;
        std::vector<QPointF> edge;
        std::vector<std::pair<double, double>> steps;
        for (int s = 0; s < 40; ++s) {
            const QPointF p = a + (b - a) * (0.08 + 0.84 * s / 39.0);
            steps.clear();
            double strongest = 0;
            for (double o = -reach; o <= reach; o += 1) {
                const QPointF far = p + n * (o + 3);
                if (far.x() < 0 || far.y() < 0 || far.x() >= w || far.y() >= h) continue;
                const Colour3 i1 = colourAt(pic, p + n * (o - 1.5)), i2 = colourAt(pic, p + n * (o - 3));
                const Colour3 o1 = colourAt(pic, p + n * (o + 1.5)), o2 = colourAt(pic, far);
                const Colour3 in{(i1.r + i2.r) / 2, (i1.g + i2.g) / 2, (i1.b + i2.b) / 2};
                const Colour3 out{(o1.r + o2.r) / 2, (o1.g + o2.g) / 2, (o1.b + o2.b) / 2};
                if (!paper.like(in, 0.45, 0.10)) continue;
                const double step = distance(in, out);
                steps.emplace_back(o, step);
                strongest = std::max(strongest, step);
            }
            if (strongest < 10) continue;
            // The outermost strong step, then up to the top of its peak.
            size_t at = steps.size();
            for (size_t i = 0; i < steps.size(); ++i)
                if (steps[i].second >= 0.6 * strongest) at = i;
            if (at == steps.size()) continue;
            while (at > 0 && steps[at - 1].first == steps[at].first - 1 && steps[at - 1].second > steps[at].second) --at;
            edge.push_back(p + n * steps[at].first);
        }
        const auto line = robustLine(edge, 2.0, 12);
        lines[k] = line ? *line : Line2{a, t};
    }
    Quad out;
    for (size_t k = 0; k < 4; ++k) {
        const auto p = intersection(lines[(k + 3) % 4], lines[k]);
        if (!p || length(*p - q[k]) > 2.5 * reach) return q;
        out[k] = *p;
    }
    return out;
}

// How believable a quad is as the page: a convex, not too slanted shape of a
// reasonable size, whose four sides all show a step between just inside and
// just outside, with paper inside. Its total is the weakest side's contrast,
// weighed by size and by how much of the inside is paper.
struct QuadScore
{
    double total = 0, weakest = 0, paperInside = 0, areaFraction = 0;
};

QuadScore scoreQuad(const Quad &q, const Rgb &pic, const PaperLook &paper)
{
    QuadScore s;
    const int w = pic.w(), h = pic.h();
    if (!convex(q)) return s;
    for (size_t k = 0; k < 4; ++k) {
        const QPointF a = q[(k + 3) % 4] - q[k], b = q[(k + 1) % 4] - q[k];
        const double angle = degreesOf(std::acos(std::clamp(dot(a, b) / (length(a) * length(b)), -1.0, 1.0)));
        if (angle < 35 || angle > 145) return s;
        if (q[k].x() < -0.02 * w || q[k].x() > 1.02 * w || q[k].y() < -0.02 * h || q[k].y() > 1.02 * h) return s;
    }
    s.areaFraction = quadArea(q) / (double(w) * h);
    if (s.areaFraction < 0.06 || s.areaFraction > 0.98) return s;
    const QPointF centre = (q[0] + q[1] + q[2] + q[3]) / 4;
    const double d = std::max(3.0, 0.008 * std::hypot(w, h));
    double weakest = 1e300;
    int paperIn = 0, all = 0;
    for (size_t k = 0; k < 4; ++k) {
        const QPointF a = q[k], b = q[(k + 1) % 4];
        const QPointF t = (b - a) / std::max(1e-9, length(b - a));
        QPointF n(-t.y(), t.x());
        if (dot(n, (a + b) / 2 - centre) < 0) n = -n;
        std::vector<double> contrast;
        for (int i = 0; i < 32; ++i) {
            const QPointF p = a + (b - a) * (0.08 + 0.84 * i / 31.0);
            const QPointF outside = p + n * d;
            if (outside.x() < 0 || outside.y() < 0 || outside.x() >= w || outside.y() >= h) continue;
            const Colour3 in = colourAt(pic, p - n * d);
            contrast.push_back(distance(in, colourAt(pic, outside)));
            ++all;
            if (paper.like(in, 0.45, 0.10)) ++paperIn;
        }
        weakest = std::min(weakest, contrast.size() < 10 ? 0.0 : median(contrast));
    }
    s.weakest = weakest;
    s.paperInside = all ? double(paperIn) / all : 0;
    s.total = weakest < 6 ? 0 : weakest * std::sqrt(s.areaFraction) * s.paperInside;
    return s;
}

// TL, TR, BR, BL: round the middle clockwise as seen, starting from the
// corner nearest the top left.
Quad readingOrder(Quad q)
{
    const QPointF c = (q[0] + q[1] + q[2] + q[3]) / 4;
    std::sort(q.begin(), q.end(), [&](QPointF a, QPointF b) {
        return std::atan2(a.y() - c.y(), a.x() - c.x()) < std::atan2(b.y() - c.y(), b.x() - c.x());
    });
    size_t first = 0;
    for (size_t k = 1; k < 4; ++k)
        if (q[k].x() + q[k].y() < q[first].x() + q[first].y()) first = k;
    std::rotate(q.begin(), q.begin() + qsizetype(first), q.end());
    return q;
}

// The steepness of the picture at each pixel: the largest Sobel magnitude of
// the three channels.
Plane steepness(const Rgb &pic)
{
    const int w = pic.w(), h = pic.h();
    Plane g(w, h);
    for (const Plane *c : {&pic.r, &pic.g, &pic.b})
        for (int y = 1; y + 1 < h; ++y)
            for (int x = 1; x + 1 < w; ++x) {
                const float gx = (c->at(x + 1, y - 1) + 2 * c->at(x + 1, y) + c->at(x + 1, y + 1) - c->at(x - 1, y - 1) -
                                  2 * c->at(x - 1, y) - c->at(x - 1, y + 1)) / 8;
                const float gy = (c->at(x - 1, y + 1) + 2 * c->at(x, y + 1) + c->at(x + 1, y + 1) - c->at(x - 1, y - 1) -
                                  2 * c->at(x, y - 1) - c->at(x + 1, y - 1)) / 8;
                g.at(x, y) = std::max(g.at(x, y), std::sqrt(gx * gx + gy * gy));
            }
    return g;
}

// Grown from the seed through pixels where the picture is no steeper than
// `limit`: gradual changes (a shadow's soft edge, the light falling off
// across the sheet) are crossed, the paper's edge is not. Steepness in two
// dimensions, not the step from one pixel to the next: a path that runs
// nearly along a slanted edge crosses it in steps too small to notice.
Mask grownFrom(const Plane &steep, const Mask &seed, double limit)
{
    const int w = steep.w, h = steep.h;
    Mask out(w, h);
    std::vector<int> stack;
    for (int i = 0; i < w * h; ++i)
        if (seed.v[size_t(i)]) {
            out.v[size_t(i)] = 1;
            stack.push_back(i);
        }
    while (!stack.empty()) {
        const int i = stack.back();
        stack.pop_back();
        const int x = i % w, y = i / w;
        const int next[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
        for (const auto &p : next) {
            if (p[0] < 0 || p[1] < 0 || p[0] >= w || p[1] >= h) continue;
            const size_t j = size_t(p[1]) * size_t(w) + size_t(p[0]);
            if (out.v[j] || steep.v[j] > limit) continue;
            out.v[j] = 1;
            stack.push_back(int(j));
        }
    }
    return out;
}
} // namespace

std::optional<QPolygonF> ScanImaging::findPageCorners(const QImage &photo)
{
    if (photo.isNull() || photo.width() < 32 || photo.height() < 32) return std::nullopt;
    const Reduced small = reducedCopy(photo, 900);
    const int w = small.image.width(), h = small.image.height();
    const Rgb raw = planesOf(small.image);
    // Softened, so print becomes grey patches inside the paper and a table's
    // grain and a bedsheet's weave become even colour.
    const Rgb pic{boxBlur(boxBlur(raw.r, 2), 1), boxBlur(boxBlur(raw.g, 2), 1), boxBlur(boxBlur(raw.b, 2), 1)};
    const double diag = std::hypot(w, h);

    // The paper: the brighter part of the middle of the photo, where a page
    // being photographed is. Not much more than the middle: a bright bedsheet
    // or desk round a page would count as paper too.
    const int wx0 = int(0.35 * w), wx1 = int(0.65 * w), wy0 = int(0.35 * h), wy1 = int(0.65 * h);
    std::vector<double> levels;
    for (int y = wy0; y < wy1; y += 2)
        for (int x = wx0; x < wx1; x += 2) levels.push_back(lumaOf(pic.r.at(x, y), pic.g.at(x, y), pic.b.at(x, y)));
    const double cut = percentile(levels, 0.6);
    std::vector<double> rs, gs, bs;
    for (int y = wy0; y < wy1; y += 2)
        for (int x = wx0; x < wx1; x += 2)
            if (lumaOf(pic.r.at(x, y), pic.g.at(x, y), pic.b.at(x, y)) >= cut) {
                rs.push_back(pic.r.at(x, y));
                gs.push_back(pic.g.at(x, y));
                bs.push_back(pic.b.at(x, y));
            }
    PaperLook paper;
    paper.r = median(rs);
    paper.g = median(gs);
    paper.b = median(bs);
    paper.l = (paper.r + paper.g + paper.b) / 3;
    if (paper.l < 50) {
        if (tracing()) qDebug() << "page: the middle is too dark for paper" << paper.l;
        return std::nullopt;
    }
    Mask seed(w, h);
    int seeds = 0;
    for (int y = wy0; y < wy1; ++y)
        for (int x = wx0; x < wx1; ++x)
            if (paper.like({pic.r.at(x, y), pic.g.at(x, y), pic.b.at(x, y)}, 0.88, 0.05)) {
                seed.at(x, y) = 1;
                ++seeds;
            }
    if (seeds < 0.02 * (wx1 - wx0) * (wy1 - wy0)) return std::nullopt;

    // Several readings of where the paper is, each turned into a quad and
    // judged on the picture: by colour at three strictnesses, and grown from
    // the middle at two.
    std::vector<Mask> regions;
    const std::array<std::pair<double, double>, 3> strictness{{{0.5, 0.10}, {0.65, 0.07}, {0.8, 0.05}}};
    for (const auto &[level, chroma] : strictness) {
        Mask m(w, h);
        for (size_t i = 0; i < m.v.size(); ++i) m.v[i] = paper.like({pic.r.v[i], pic.g.v[i], pic.b.v[i]}, level, chroma);
        regions.push_back(std::move(m));
    }
    const Plane steep = steepness(pic);
    for (double limit : {2.5, 4.5}) regions.push_back(grownFrom(steep, seed, limit));

    QuadScore best;
    Quad bestQuad{};
    for (size_t r = 0; r < regions.size(); ++r) {
        // Thin bridges to look-alike bits of the background cut, then the
        // region holding most of the middle, its print filled in.
        const Mask m = opened(regions[r], 2);
        std::vector<int> labels;
        const auto comps = componentsOf(m, labels);
        if (comps.empty()) continue;
        std::vector<int> votes(comps.size(), 0);
        for (size_t i = 0; i < m.v.size(); ++i)
            if (seed.v[i] && labels[i] >= 0) ++votes[size_t(labels[i])];
        const size_t chosen = size_t(std::max_element(votes.begin(), votes.end()) - votes.begin());
        if (votes[chosen] < seeds / 5) continue;
        Mask region(w, h);
        for (size_t i = 0; i < m.v.size(); ++i) region.v[i] = labels[i] == int(chosen);
        region = closed(filledHoles(region), 3);
        const auto quad = quadOfRegion(region);
        if (!quad) continue;
        const Quad refined = refinedQuad(*quad, pic, paper, diag);
        QuadScore s = scoreQuad(refined, pic, paper);
        Quad pick = refined;
        // The refinement must not make it worse.
        const QuadScore plain = scoreQuad(*quad, pic, paper);
        if (plain.total > s.total * 1.05) {
            s = plain;
            pick = *quad;
        }
        if (tracing())
            qDebug() << "page reading" << r << "score" << s.total << "weakest side" << s.weakest << "paper inside"
                     << s.paperInside << "area" << s.areaFraction;
        if (s.total > best.total) {
            best = s;
            bestQuad = pick;
        }
    }
    if (best.total <= 0 || best.weakest < 12 || best.paperInside < 0.6) {
        if (tracing()) qDebug() << "page: none clear enough";
        return std::nullopt;
    }
    const Quad q = readingOrder(bestQuad);
    QPolygonF out;
    for (const QPointF &p : q) out << QPointF(p.x() / small.sx, p.y() / small.sy);
    return out;
}

namespace
{
// The width-to-height ratio of the rectangle whose picture is the quad, from
// its perspective: the two vanishing directions of a rectangle's sides are
// square to each other in space, and with the lens's focal length that fixes
// the ratio (Zhang and He, "Whiteboard scanning and image enhancement",
// 2004). The focal length is solved from the quad where its perspective
// allows, and otherwise taken as 0.8 of the long side (a phone's wide lens).
// Seen square-on the ratio is the pixels' own, focal length or no.
std::optional<double> projectiveAspect(QPointF tl, QPointF tr, QPointF br, QPointF bl, QPointF centre, double longSide)
{
    struct V
    {
        double x, y, z;
    };
    auto m = [&](QPointF p) { return V{p.x() - centre.x(), p.y() - centre.y(), 1}; };
    auto crossV = [](V a, V b) { return V{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; };
    auto dotV = [](V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    // Zhang and He's numbering: m1 top-left, m2 top-right, m3 bottom-left, m4 bottom-right.
    const V m1 = m(tl), m2 = m(tr), m3 = m(bl), m4 = m(br);
    const double d2 = dotV(crossV(m2, m4), m3), d3 = dotV(crossV(m3, m4), m2);
    if (std::abs(d2) < 1e-9 || std::abs(d3) < 1e-9) return std::nullopt;
    const double k2 = dotV(crossV(m1, m4), m3) / d2, k3 = dotV(crossV(m1, m4), m2) / d3;
    const V n2{k2 * m2.x - m1.x, k2 * m2.y - m1.y, k2 * m2.z - m1.z};
    const V n3{k3 * m3.x - m1.x, k3 * m3.y - m1.y, k3 * m3.z - m1.z};
    double f = 0;
    if (std::abs(n2.z) > 1e-6 && std::abs(n3.z) > 1e-6) {
        const double squared = -(n2.x * n3.x + n2.y * n3.y) / (n2.z * n3.z);
        if (squared > 0) f = std::sqrt(squared);
    }
    if (f < 0.3 * longSide || f > 3 * longSide) f = 0.8 * longSide;
    const double w2 = (n2.x * n2.x + n2.y * n2.y) / (f * f) + n2.z * n2.z;
    const double h2 = (n3.x * n3.x + n3.y * n3.y) / (f * f) + n3.z * n3.z;
    if (w2 <= 0 || h2 <= 0) return std::nullopt;
    const double aspect = std::sqrt(w2 / h2);
    // Between a till receipt and a landscape card; outside that the quad was
    // not a rectangle's picture, and the pixels' ratio is the safer guess.
    if (!std::isfinite(aspect) || aspect < 0.2 || aspect > 5) return std::nullopt;
    return aspect;
}

inline QRgb bilinearAt(const uchar *bits, qsizetype bpl, int w, int h, double x, double y)
{
    x = std::clamp(x, 0.0, double(w - 1));
    y = std::clamp(y, 0.0, double(h - 1));
    const int x0 = int(x), y0 = int(y), x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
    const int fx = int((x - x0) * 256), fy = int((y - y0) * 256);
    const auto *r0 = reinterpret_cast<const QRgb *>(bits + y0 * bpl);
    const auto *r1 = reinterpret_cast<const QRgb *>(bits + y1 * bpl);
    const QRgb a = r0[x0], b = r0[x1], c = r1[x0], d = r1[x1];
    auto mix = [&](int shift) {
        const int ca = (a >> shift) & 0xff, cb = (b >> shift) & 0xff, cc = (c >> shift) & 0xff, cd = (d >> shift) & 0xff;
        const int top = ca * (256 - fx) + cb * fx, bottom = cc * (256 - fx) + cd * fx;
        return (top * (256 - fy) + bottom * fy + 32768) >> 16;
    };
    return qRgb(mix(16), mix(8), mix(0));
}
} // namespace

QSizeF ScanImaging::pageSizeFor(const QPolygonF &corners, QSizeF photoSize)
{
    if (corners.size() != 4) return {};
    const QPointF tl = corners[0], tr = corners[1], br = corners[2], bl = corners[3];
    const double widthPx = (length(tr - tl) + length(br - bl)) / 2;
    const double heightPx = (length(bl - tl) + length(br - tr)) / 2;
    if (widthPx < 1 || heightPx < 1) return {};
    const bool known = photoSize.width() > 0 && photoSize.height() > 0;
    const QPointF centre = known ? QPointF(photoSize.width() / 2, photoSize.height() / 2) : (tl + tr + br + bl) / 4;
    const double longSide = known ? std::max(photoSize.width(), photoSize.height()) : 1.25 * std::max(widthPx, heightPx);
    double aspect = projectiveAspect(tl, tr, br, bl, centre, longSide).value_or(widthPx / heightPx);
    // Paper comes in a few sizes; near one of them, it is that one.
    for (const double paper : {1 / std::sqrt(2.0), 8.5 / 11}) {
        for (const double ratio : {paper, 1 / paper})
            if (std::abs(aspect / ratio - 1) <= 0.03) aspect = ratio;
    }
    // At the photo's resolution: the longer way as long as the photo shows it.
    const double height = std::max(heightPx, widthPx / aspect);
    return {height * aspect, height};
}

QImage ScanImaging::flattened(const QImage &photo, const QPolygonF &corners, QSize out)
{
    if (photo.isNull() || corners.size() != 4 || out.isEmpty()) return {};
    const QImage src = asRgb32(photo);
    QTransform t;
    const QPolygonF rect{QPointF(0, 0), QPointF(out.width(), 0), QPointF(out.width(), out.height()),
                         QPointF(0, out.height())};
    if (!QTransform::quadToQuad(rect, corners, t)) return {};
    QImage result(out, QImage::Format_RGB32);
    const int sw = src.width(), sh = src.height();
    const uchar *bits = src.constBits();
    const qsizetype bpl = src.bytesPerLine();
    for (int y = 0; y < out.height(); ++y) {
        auto *o = reinterpret_cast<QRgb *>(result.scanLine(y));
        const double v = y + 0.5;
        for (int x = 0; x < out.width(); ++x) {
            const double u = x + 0.5;
            const double W = t.m13() * u + t.m23() * v + t.m33();
            const double X = (t.m11() * u + t.m21() * v + t.m31()) / W - 0.5;
            const double Y = (t.m12() * u + t.m22() * v + t.m32()) / W - 0.5;
            o[x] = bilinearAt(bits, bpl, sw, sh, X, Y);
        }
    }
    return result;
}

// ------------------------------------------------------------------- unbend

namespace
{
// One line of text as a curve, y against x, in the measured copy's pixels.
struct TextLine
{
    double a = 0, b = 0, c = 0;
    double from = 0, to = 0;
    double y(double x) const { return (a * x + b) * x + c; }
};

// Least squares y = a x^2 + b x + c, x taken about its mean for a steady solve.
std::optional<TextLine> quadraticFit(const std::vector<QPointF> &pts)
{
    if (pts.size() < 3) return std::nullopt;
    double mean = 0;
    for (const QPointF &p : pts) mean += p.x();
    mean /= double(pts.size());
    std::array<double, 5> s{};
    std::array<double, 3> t{};
    for (const QPointF &p : pts) {
        const double u = p.x() - mean;
        double power = 1;
        for (size_t k = 0; k < 5; ++k) {
            s[k] += power;
            if (k < 3) t[k] += power * p.y();
            power *= u;
        }
    }
    const auto c = solveLinear({s[0], s[1], s[2], s[1], s[2], s[3], s[2], s[3], s[4]}, {t[0], t[1], t[2]});
    if (c.size() != 3) return std::nullopt;
    TextLine line;
    line.a = c[2];
    line.b = c[1] - 2 * c[2] * mean;
    line.c = c[2] * mean * mean - c[1] * mean + c[0];
    line.from = 1e300;
    line.to = -1e300;
    for (const QPointF &p : pts) {
        line.from = std::min(line.from, p.x());
        line.to = std::max(line.to, p.x());
    }
    return line;
}

// The size of the print in pixels: twice the median height of its marks.
// Most letters are lower case, about half the type's size; for a line of
// text that is about its height, which is what "a little out of level" is
// measured in. 0 when there are too few marks to be text.
double printSize(const Plane &dark)
{
    Mask ink(dark.w, dark.h);
    for (size_t i = 0; i < ink.v.size(); ++i) ink.v[i] = dark.v[i] > 100;
    std::vector<int> labels;
    const auto comps = componentsOf(ink, labels);
    std::vector<double> heights;
    for (const Component &c : comps)
        if (c.area >= 4 && c.height() >= 2 && c.height() <= 0.05 * dark.h && c.width() <= 0.2 * dark.w)
            heights.push_back(c.height());
    if (heights.size() < 20) return 0;
    return std::clamp(2 * median(heights), 6.0, 0.06 * dark.h);
}

// The centre of darkness in a strip `half` either side of x and `reach`
// above and below y, leaving out what is RULED: a row inked across most of
// the strip is a rule under or over the text, a column inked down most of the
// window is a table's column rule; either would pull the centre off the
// words. Weighed towards where the line is expected, so a neighbouring
// line's ascenders or descenders at the window's edge count for little.
std::optional<double> inkCentre(const Plane &dark, double x, double y, double half, double reach)
{
    const int x0 = std::max(0, int(x - half)), x1 = std::min(dark.w - 1, int(x + half));
    const int y0 = std::max(0, int(y - reach)), y1 = std::min(dark.h - 1, int(y + reach));
    if (x1 <= x0 + 2 || y1 <= y0 + 2) return std::nullopt;
    float low = 255, high = 0;
    for (int yy = y0; yy <= y1; ++yy)
        for (int xx = x0; xx <= x1; xx += 2) {
            const float v = dark.at(xx, yy);
            low = std::min(low, v);
            high = std::max(high, v);
        }
    if (high - low <= 40) return std::nullopt;  // no ink here: a space
    const float threshold = (low + high) / 2;
    const int cols = x1 - x0 + 1, rows = y1 - y0 + 1;
    std::vector<int> rowInk(static_cast<size_t>(rows), 0), colInk(static_cast<size_t>(cols), 0);
    for (int yy = y0; yy <= y1; ++yy)
        for (int xx = x0; xx <= x1; ++xx)
            if (dark.at(xx, yy) > threshold) {
                ++rowInk[size_t(yy - y0)];
                ++colInk[size_t(xx - x0)];
            }
    // Ruled: inked across most of the window, in a run no thicker than a
    // rule. A thicker run is solid print (a bar, a bold heading) and stays.
    const int thin = std::max(2, int(0.3 * reach));
    auto ruled = [thin](const std::vector<int> &ink, int full) {
        std::vector<char> out(ink.size(), 0);
        for (size_t i = 0; i < ink.size();) {
            if (ink[i] * 10 < full * 7) {
                ++i;
                continue;
            }
            size_t end = i;
            while (end < ink.size() && ink[end] * 10 >= full * 7) ++end;
            if (int(end - i) <= thin) std::fill(out.begin() + qsizetype(i), out.begin() + qsizetype(end), 1);
            i = end;
        }
        return out;
    };
    const auto ruledRow = ruled(rowInk, cols), ruledColumn = ruled(colInk, rows);
    double mass = 0, moment = 0;
    for (int yy = y0; yy <= y1; ++yy) {
        if (ruledRow[size_t(yy - y0)]) continue;
        const double tent = std::max(0.0, 1 - std::abs(yy - y) / (reach + 1));
        for (int xx = x0; xx <= x1; ++xx) {
            if (ruledColumn[size_t(xx - x0)]) continue;
            const float v = dark.at(xx, yy);
            if (v > threshold) {
                const double weight = double(v - threshold) * tent;
                mass += weight;
                moment += weight * (yy + 0.5);
            }
        }
    }
    if (mass <= double(high - threshold) * cols * 0.25) return std::nullopt;
    return moment / mass;
}

// Every line of text on the page as the path its INK takes, long and smooth
// enough to trust. PDFMason had Vision say where the lines were; here they are
// found from the ink: in vertical strips spread across the page, each row's
// darkness is summed and its peaks are lines crossing the strip. From each
// peak (the strongest first) the line is followed strip by strip outward, its
// ink weighed in a window round where the previous strip found it (and where
// its slope so far says it goes), its centre of darkness taken as the line's
// height there, until three strips in a row find nothing. A step bigger than
// paper bends is the window catching the next line, and is not taken.
std::vector<TextLine> fittedLines(const Plane &dark, double size)
{
    std::vector<TextLine> lines;
    if (size <= 0) return lines;
    const int w = dark.w, h = dark.h;
    const double half = std::max(4.0, 0.75 * size), step = 2 * half, reach = 0.5 * size;
    const double jump = std::max(2.0, 0.12 * size) + 0.25 * step;
    struct Seed
    {
        double x, y, strength;
    };
    std::vector<Seed> seeds;
    const int smooth = std::max(1, int(size / 4));
    std::vector<double> profile(static_cast<size_t>(h)), soft(static_cast<size_t>(h));
    for (double sx = half; sx < w - half; sx += 3 * step) {
        const int x0 = std::max(0, int(sx - half)), x1 = std::min(w - 1, int(sx + half));
        for (int y = 0; y < h; ++y) {
            double sum = 0;
            for (int x = x0; x <= x1; ++x) sum += dark.at(x, y);
            profile[size_t(y)] = sum;
        }
        double running = 0;
        for (int y = -smooth; y <= smooth; ++y) running += profile[size_t(std::clamp(y, 0, h - 1))];
        for (int y = 0; y < h; ++y) {
            soft[size_t(y)] = running;
            running += profile[size_t(std::min(y + smooth + 1, h - 1))] - profile[size_t(std::max(y - smooth, 0))];
        }
        const double peak = *std::max_element(soft.begin(), soft.end());
        if (peak <= 0) continue;
        const int apart = std::max(1, int(0.5 * size));
        for (int y = 0; y < h; ++y) {
            if (soft[size_t(y)] < 0.3 * peak) continue;
            bool top = true;
            for (int k = std::max(0, y - apart); k <= std::min(h - 1, y + apart) && top; ++k)
                if (soft[size_t(k)] > soft[size_t(y)] || (soft[size_t(k)] == soft[size_t(y)] && k < y)) top = false;
            if (top) seeds.push_back({sx, y + 0.5, soft[size_t(y)]});
        }
    }
    std::sort(seeds.begin(), seeds.end(), [](const Seed &a, const Seed &b) { return a.strength > b.strength; });

    for (const Seed &seed : seeds) {
        bool claimed = false;
        for (const TextLine &l : lines)
            if (seed.x >= l.from - half && seed.x <= l.to + half && std::abs(l.y(seed.x) - seed.y) < 0.6 * size) {
                claimed = true;
                break;
            }
        if (claimed) continue;
        const auto start = inkCentre(dark, seed.x, seed.y, half, reach);
        if (!start) continue;
        std::vector<QPointF> points{QPointF(seed.x, *start)};
        for (const double direction : {1.0, -1.0}) {
            double lastX = seed.x, lastY = *start, slope = 0;
            int misses = 0, found = 0;
            for (double x = seed.x + direction * step; x >= half * 0.5 && x <= w - half * 0.5; x += direction * step) {
                const double expected = lastY + slope * (x - lastX);
                const auto y = inkCentre(dark, x, expected, half, reach);
                if (y && std::abs(*y - expected) <= jump) {
                    const double now = (*y - lastY) / (x - lastX);
                    slope = found == 0 ? now : 0.6 * slope + 0.4 * now;
                    lastX = x;
                    lastY = *y;
                    points.emplace_back(x, *y);
                    misses = 0;
                    ++found;
                } else if (++misses > 2) {
                    break;
                }
            }
        }
        if (points.size() < 5) continue;
        auto fit = quadraticFit(points);
        if (!fit || fit->to - fit->from < 0.12 * w) continue;
        // Once more without the strips that stand out (a capital, a comma, a
        // word heavy with descenders moves a strip's centre a little).
        std::vector<double> residuals;
        for (const QPointF &p : points) residuals.push_back(std::abs(fit->y(p.x()) - p.y()));
        const double typical = median(residuals);
        std::vector<QPointF> kept;
        for (size_t i = 0; i < points.size(); ++i)
            if (residuals[i] <= std::max(1.0, 3 * typical)) kept.push_back(points[i]);
        if (kept.size() >= 5 && kept.size() < points.size())
            if (auto refit = quadraticFit(kept)) fit = refit;
        double squares = 0;
        for (const QPointF &p : kept) squares += std::pow(fit->y(p.x()) - p.y(), 2);
        const double rms = std::sqrt(squares / double(std::max<size_t>(1, kept.size())));
        // A line's strips scatter by a fraction of its height; much more and it is not one line.
        if (rms > std::max(1.5, 0.2 * size)) continue;
        // And no wilder than a page bends: no more than 4% of the height end to end.
        const double lo = fit->from, hi = fit->to;
        const double sag = std::abs(fit->y(lo) - fit->y(hi)) + std::abs(fit->y((lo + hi) / 2) - (fit->y(lo) + fit->y(hi)) / 2);
        if (sag > 0.04 * h) continue;
        lines.push_back(*fit);
    }
    return lines;
}

// `values` less their least-squares straight line against `xs`.
std::vector<double> detrended(const std::vector<double> &values, const std::vector<double> &xs)
{
    const double n = double(xs.size());
    double mx = 0, my = 0;
    for (size_t i = 0; i < xs.size(); ++i) {
        mx += xs[i];
        my += values[i];
    }
    mx /= n;
    my /= n;
    double sxx = 0, sxy = 0;
    for (size_t i = 0; i < xs.size(); ++i) {
        sxx += (xs[i] - mx) * (xs[i] - mx);
        sxy += (xs[i] - mx) * (values[i] - my);
    }
    const double slope = sxx > 1e-9 ? sxy / sxx : 0;
    std::vector<double> out(values.size());
    for (size_t i = 0; i < xs.size(); ++i) out[i] = values[i] - my - slope * (xs[i] - mx);
    return out;
}

double legendre(int p, double u)
{
    switch (p) {
    case 2: return (3 * u * u - 1) / 2;
    case 3: return (5 * u * u * u - 3 * u) / 2;
    default: {
        const double u2 = u * u;
        return (35 * u2 * u2 - 30 * u2 + 3) / 8;
    }
    }
}

// The page's up-and-down movement as one smooth surface, of the CURVE of
// its lines only: d(x, y) = sum of c P_p(u) v^q over p 2..4 and q 0..2 (0..3
// with a dozen lines or more), P_p the Legendre polynomials and u, v the
// page's coordinates scaled to -1..1. Fitted by least squares to every line
// at once, each line's own height AND slope taken out (of its points and of
// the surface alike): a line's tilt is not a bend. Legendre polynomials of
// degree two and up have no tilt across the page, so the surface bends lines
// straight without turning anything. A surface, not a blend of each line's
// own correction near it: a blend fades away from the text and kinks a rule
// where a line of text stops beside it (PDFMason's folded tax statement); a
// surface can't kink. Beyond the text it goes on along its own slope, and
// above the first line and below the last it holds what it is there.
struct Surface
{
    std::vector<std::pair<int, int>> terms;
    std::vector<double> c;
    double width = 0, height = 0, uLo = 0, uHi = 0, yLo = 0, yHi = 0;
    double explained = 0;  // the share of the lines' curve the surface accounts for
    bool ok = false;

    double value(double u, double v) const
    {
        double sum = 0;
        for (size_t i = 0; i < terms.size(); ++i) sum += c[i] * legendre(terms[i].first, u) * std::pow(v, terms[i].second);
        return sum;
    }
    // The movement at (x, y), pixels.
    double shift(double x, double y) const
    {
        const double v = (std::clamp(y, yLo, yHi) - height / 2) / (height / 2);
        const double u = (x - width / 2) / (width / 2);
        const double edge = std::clamp(u, uLo, uHi);
        if (edge == u) return value(u, v);
        const double d = 0.01;
        const double slope = (value(edge + d, v) - value(edge - d, v)) / (2 * d);
        return value(edge, v) + slope * (u - edge);
    }
};

Surface fitSurface(const std::vector<TextLine> &lines, double width, double height)
{
    Surface s;
    s.width = width;
    s.height = height;
    const int qMax = lines.size() >= 12 ? 3 : 2;
    for (int p = 2; p <= 4; ++p)
        for (int q = 0; q <= qMax; ++q) s.terms.emplace_back(p, q);
    const size_t k = s.terms.size();
    auto U = [&](double x) { return (x - width / 2) / (width / 2); };
    auto V = [&](double y) { return (y - height / 2) / (height / 2); };
    struct Observed
    {
        std::vector<double> x, y;
        double level = 0;
        std::vector<std::vector<double>> columns;
    };
    std::vector<Observed> observed;
    const double spacing = std::max(4.0, width / 120);
    for (const TextLine &line : lines) {
        Observed o;
        for (double x = line.from; x <= line.to; x += spacing) o.x.push_back(x);
        if (o.x.size() < 4) continue;
        o.level = line.y((line.from + line.to) / 2);
        std::vector<double> ys;
        for (double x : o.x) ys.push_back(line.y(x));
        o.y = detrended(ys, o.x);
        for (const auto &[p, q] : s.terms) {
            std::vector<double> column;
            for (double x : o.x) column.push_back(legendre(p, U(x)) * std::pow(V(o.level), q));
            o.columns.push_back(detrended(column, o.x));
        }
        observed.push_back(std::move(o));
    }
    if (observed.size() < 4) return s;
    auto solve = [&](const std::vector<const Observed *> &use) -> std::vector<double> {
        std::vector<double> a(k * k, 0.0), b(k, 0.0);
        for (const Observed *o : use)
            for (size_t index = 0; index < o->y.size(); ++index)
                for (size_t i = 0; i < k; ++i) {
                    b[i] += o->columns[i][index] * o->y[index];
                    for (size_t j = 0; j < k; ++j) a[i * k + j] += o->columns[i][index] * o->columns[j][index];
                }
        double trace = 0;
        for (size_t i = 0; i < k; ++i) trace += a[i * k + i];
        if (trace <= 0) return {};
        for (size_t i = 0; i < k; ++i) a[i * k + i] += 1e-6 * trace / double(k);
        return solveLinear(a, b);
    };
    auto predicted = [&](const Observed &o, const std::vector<double> &c, size_t index) {
        double sum = 0;
        for (size_t i = 0; i < c.size(); ++i) sum += o.columns[i][index] * c[i];
        return sum;
    };
    auto residual = [&](const Observed &o, const std::vector<double> &c) {
        double squares = 0;
        for (size_t index = 0; index < o.y.size(); ++index) squares += std::pow(o.y[index] - predicted(o, c, index), 2);
        return std::sqrt(squares / double(o.y.size()));
    };
    std::vector<const Observed *> all;
    for (const Observed &o : observed) all.push_back(&o);
    std::vector<double> coefficients = solve(all);
    if (coefficients.size() != k) return s;
    // Once more without the lines the surface can't follow (a heading that
    // isn't straight, a line through a picture).
    std::vector<double> residuals;
    for (const Observed &o : observed) residuals.push_back(residual(o, coefficients));
    const double typical = median(residuals);
    std::vector<const Observed *> kept;
    for (size_t i = 0; i < observed.size(); ++i)
        if (residuals[i] <= std::max(1.0, 3 * typical)) kept.push_back(&observed[i]);
    if (kept.size() >= 4 && kept.size() < observed.size()) {
        const auto refit = solve(kept);
        if (refit.size() == k) coefficients = refit;
    }
    s.c = coefficients;
    double total = 0, left = 0;
    for (const Observed *o : kept)
        for (size_t index = 0; index < o->y.size(); ++index) {
            const double p = predicted(*o, coefficients, index);
            total += o->y[index] * o->y[index];
            left += (o->y[index] - p) * (o->y[index] - p);
        }
    s.explained = total > 0 ? std::max(0.0, 1 - left / total) : 0;
    double lo = 1e300, hi = -1e300, top = 1e300, bottom = -1e300;
    for (const Observed &o : observed) {
        lo = std::min(lo, o.x.front());
        hi = std::max(hi, o.x.back());
        top = std::min(top, o.level);
        bottom = std::max(bottom, o.level);
    }
    s.uLo = U(lo);
    s.uHi = U(hi);
    s.yLo = top;
    s.yHi = bottom;
    s.ok = true;
    return s;
}

// How bent a page's lines are, in pixels: for each line, how far it strays
// from the straight line through it (its curve, root mean square, not its
// tilt), averaged over the lines; and the worst line.
struct Bend
{
    int lines = 0;
    double rms = 0, worst = 0;
};

Bend bendOf(const std::vector<TextLine> &lines)
{
    Bend b;
    b.lines = int(lines.size());
    if (lines.empty()) return b;
    double total = 0;
    for (const TextLine &line : lines) {
        std::vector<double> xs, ys;
        for (int i = 0; i <= 20; ++i) {
            xs.push_back(line.from + (line.to - line.from) * i / 20);
            ys.push_back(line.y(xs.back()));
        }
        double squares = 0;
        for (double v : detrended(ys, xs)) squares += v * v;
        const double rms = std::sqrt(squares / 21);
        total += rms;
        b.worst = std::max(b.worst, rms);
    }
    b.rms = total / double(lines.size());
    return b;
}

// The page resampled once: output (x, y) takes the page at (x, y + shift),
// the shift known on a grid every 8 pixels and interpolated between.
QImage resampledAlong(const QImage &page, const Surface &surface, double sx, double sy)
{
    const QImage src = asRgb32(page);
    const int w = src.width(), h = src.height();
    const double cap = 0.04 * h;
    const int cell = 8;
    const int gw = w / cell + 2, gh = h / cell + 2;
    std::vector<float> field(static_cast<size_t>(gw * gh));
    for (int gy = 0; gy < gh; ++gy)
        for (int gx = 0; gx < gw; ++gx)
            field[size_t(gy * gw + gx)] =
                float(std::clamp(surface.shift(gx * cell * sx, gy * cell * sy) / sy, -cap, cap));
    QImage out(w, h, QImage::Format_RGB32);
    out.setDotsPerMeterX(page.dotsPerMeterX());
    out.setDotsPerMeterY(page.dotsPerMeterY());
    std::vector<float> row(static_cast<size_t>(gw));
    for (int y = 0; y < h; ++y) {
        const int gy0 = std::min(gh - 1, y / cell), gy1 = std::min(gh - 1, gy0 + 1);
        const float v = float(y % cell) / cell;
        for (int gx = 0; gx < gw; ++gx)
            row[size_t(gx)] = field[size_t(gy0 * gw + gx)] * (1 - v) + field[size_t(gy1 * gw + gx)] * v;
        auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const int gx0 = x / cell;
            const float u = float(x % cell) / cell;
            const float shift = row[size_t(gx0)] * (1 - u) + row[size_t(gx0 + 1)] * u;
            // Beyond the top or bottom, the page reflected: a repeated edge
            // row shows as streaks, a reflection as more of the same paper.
            float from = float(y) + shift;
            if (from < 0) from = -from;
            if (from > float(h - 1)) from = 2.f * float(h - 1) - from;
            from = std::clamp(from, 0.f, float(h - 1));
            const int y0 = int(from), y1 = std::min(y0 + 1, h - 1);
            const int f = int((from - y0) * 256);
            const QRgb a = reinterpret_cast<const QRgb *>(src.constScanLine(y0))[x];
            const QRgb b = reinterpret_cast<const QRgb *>(src.constScanLine(y1))[x];
            o[x] = qRgb((qRed(a) * (256 - f) + qRed(b) * f + 128) >> 8, (qGreen(a) * (256 - f) + qGreen(b) * f + 128) >> 8,
                        (qBlue(a) * (256 - f) + qBlue(b) * f + 128) >> 8);
        }
    }
    return page.format() == QImage::Format_Grayscale8 ? out.convertToFormat(QImage::Format_Grayscale8) : out;
}
} // namespace

QImage ScanImaging::unbent(const QImage &page, int *linesUsed)
{
    if (linesUsed) *linesUsed = 0;
    if (page.isNull() || page.width() < 64 || page.height() < 64) return page;
    constexpr int analysis = 1400;
    const Reduced small = reducedCopy(page, analysis);
    const Plane dark = darknessOf(small.image);
    const double size = printSize(dark);
    const auto lines = fittedLines(dark, size);
    if (linesUsed) *linesUsed = int(lines.size());
    if (lines.size() < 4) {
        if (tracing()) qDebug() << "unbend: too few lines" << lines.size() << "print size" << size;
        return page;
    }
    // How far out of level the lines are, each against a straight line
    // through it: a bow worth correcting puts some line a sixth of the
    // print's size out.
    double largest = 0;
    for (const TextLine &line : lines) {
        std::vector<double> xs, ys;
        for (int i = 0; i <= 10; ++i) {
            xs.push_back(line.from + (line.to - line.from) * i / 10);
            ys.push_back(line.y(xs.back()));
        }
        for (double v : detrended(ys, xs)) largest = std::max(largest, std::abs(v));
    }
    if (largest <= std::max(1.0, size / 6)) {
        if (tracing()) qDebug() << "unbend: straight enough, largest" << largest << "lines" << lines.size();
        return page;
    }
    // The lines must agree: the surface has to explain most of how they
    // bend. Where they disagree (readings upset by a form's boxes, lines
    // that aren't lines) a correction would straighten nothing.
    const Surface surface = fitSurface(lines, dark.w, dark.h);
    if (!surface.ok || surface.explained < 0.6) {
        if (tracing()) qDebug() << "unbend: the lines disagree, explained" << surface.explained;
        return page;
    }
    QImage out = resampledAlong(page, surface, small.sx, small.sy);
    // And it must do no harm: the result is read the same way, and unless its
    // lines are clearly straighter (a quarter less out of level on average,
    // the worst no worse, hardly a line lost) the page comes back as it was.
    const Reduced again = reducedCopy(out, analysis);
    const auto after = fittedLines(darknessOf(again.image), size);
    const Bend before = bendOf(lines), now = bendOf(after);
    if (tracing())
        qDebug() << "unbend: lines" << before.lines << "->" << now.lines << "bend" << before.rms << "->" << now.rms
                 << "worst" << before.worst << "->" << now.worst << "explained" << surface.explained;
    if (now.rms > 0.75 * before.rms || now.worst > before.worst || now.lines + 2 < before.lines) return page;
    return out;
}

// -------------------------------------------------------------------- looks

namespace
{
// Black and white from the evened grey page: Sauvola's threshold, the mean
// around each pixel lowered by how little it varies (T = m (1 + k (s/128 - 1))),
// so faint pencil on white comes through and a grey panel goes white while
// the text on it stays black. The statistics are taken on a copy no larger
// than 1000 pixels, over about 1.2% of the page, and interpolated; anything
// darker than 100 is ink whatever its surroundings, which keeps the insides
// of bold strokes and dark areas solid (Sauvola alone hollows them out).
QImage twoTone(const QImage &grey)
{
    const int w = grey.width(), h = grey.height();
    const int f = std::max(1, (std::max(w, h) + 999) / 1000);
    const int sw = (w + f - 1) / f, sh = (h + f - 1) / f;
    Plane small(sw, sh), squares(sw, sh);
    std::vector<double> sums(static_cast<size_t>(sw)), counts(static_cast<size_t>(sw));
    for (int by = 0; by < sh; ++by) {
        std::fill(sums.begin(), sums.end(), 0.0);
        std::fill(counts.begin(), counts.end(), 0.0);
        for (int y = by * f; y < std::min(h, (by + 1) * f); ++y) {
            const uchar *line = grey.constScanLine(y);
            for (int x = 0; x < w; ++x) {
                sums[size_t(x / f)] += line[x];
                counts[size_t(x / f)] += 1;
            }
        }
        for (int bx = 0; bx < sw; ++bx) {
            const double m = sums[size_t(bx)] / std::max(1.0, counts[size_t(bx)]);
            small.at(bx, by) = float(m);
            squares.at(bx, by) = float(m * m);
        }
    }
    const int r = std::max(2, int(std::lround(0.012 * std::max(sw, sh))));
    const Plane mean = boxBlur(small, r), meanSquares = boxBlur(squares, r);
    Plane threshold(sw, sh);
    constexpr double k = 0.25;
    for (size_t i = 0; i < threshold.v.size(); ++i) {
        const double m = mean.v[i], s = std::sqrt(std::max(0.0, double(meanSquares.v[i]) - m * m));
        threshold.v[i] = float(m * (1 + k * (s / 128 - 1)));
    }
    QImage out(w, h, QImage::Format_Grayscale8);
    out.setDotsPerMeterX(grey.dotsPerMeterX());
    out.setDotsPerMeterY(grey.dotsPerMeterY());
    for (int y = 0; y < h; ++y) {
        const uchar *in = grey.constScanLine(y);
        uchar *o = out.scanLine(y);
        const double fy = (y + 0.5) / f - 0.5;
        for (int x = 0; x < w; ++x) {
            const float t = threshold.sample((x + 0.5) / f - 0.5, fy);
            const int v = in[x];
            o[x] = (v < 100 || (v < t && v < 215)) ? 0 : 255;
        }
    }
    return out;
}

// A gentle levels stretch: the darkest and lightest half-percent of the
// picture moved towards black and white, by no more than a 1.3x gain, the
// same for all three channels so the colours don't shift.
QImage photoLevels(const QImage &page)
{
    const Reduced small = reducedCopy(page, 600);
    std::vector<double> levels;
    for (int y = 0; y < small.image.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(small.image.constScanLine(y));
        for (int x = 0; x < small.image.width(); ++x) levels.push_back(lumaOf(qRed(line[x]), qGreen(line[x]), qBlue(line[x])));
    }
    double lo = std::min(40.0, percentile(levels, 0.005)), hi = std::max(215.0, percentile(levels, 0.995));
    const double spare = lo + (255 - hi);
    if (spare > 255 - 196) {
        const double keep = (255 - 196) / spare;
        lo *= keep;
        hi = 255 - (255 - hi) * keep;
    }
    QImage out = asRgb32(page).convertToFormat(QImage::Format_RGB32);
    if (lo <= 1 && hi >= 254) return out;
    std::array<uint8_t, 256> curve{};
    for (int v = 0; v < 256; ++v) curve[size_t(v)] = uint8_t(std::clamp(std::lround((v - lo) * 255 / (hi - lo)), 0L, 255L));
    for (int y = 0; y < out.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < out.width(); ++x)
            line[x] = qRgb(curve[size_t(qRed(line[x]))], curve[size_t(qGreen(line[x]))], curve[size_t(qBlue(line[x]))]);
    }
    return out;
}
} // namespace

QImage ScanImaging::withLook(const QImage &page, Look look)
{
    if (page.isNull()) return page;
    switch (look) {
    case Look::Photo:
        return photoLevels(page);
    case Look::Colour:
        return evenedPage(page, lightOf(page), inkCurve(), false);
    case Look::Grey:
        return evenedPage(page, lightOf(page), inkCurve(), true);
    case Look::BlackAndWhite:
        return twoTone(evenedPage(page, lightOf(page), linearCurve(), true));
    }
    return page;
}

bool ScanImaging::isBlank(const QImage &page)
{
    if (page.isNull()) return true;
    const Reduced small = reducedCopy(page, 800);
    const Plane dark = darknessOf(small.image);
    const int w = dark.w, h = dark.h;
    // The page's edge is left out: the feeder's shadow, a dark backing round a
    // page that went in crooked, the edge of the paper itself.
    const int mx = std::max(2, int(0.04 * w)), my = std::max(2, int(0.04 * h));
    Mask ink(w, h);
    for (int y = my; y < h - my; ++y)
        for (int x = mx; x < w - mx; ++x)
            // Print against the evened paper: show-through from the other side
            // is a blurred grey a fifth as dark, and stays out.
            ink.at(x, y) = dark.at(x, y) > 0.38 * 255;
    std::vector<int> labels;
    const auto comps = componentsOf(ink, labels);
    const double letter = std::max(4.0, 0.006 * std::max(w, h));
    double inkArea = 0;
    int marks = 0;
    for (const Component &c : comps) {
        if (c.area < 3) continue;  // dust
        // Reaching the edge of the measured area: in from the paper's edge, not print.
        if (c.x0 <= mx || c.y0 <= my || c.x1 >= w - mx - 1 || c.y1 >= h - my - 1) continue;
        const double bw = c.width(), bh = c.height();
        // A punch hole near an edge, showing the dark backing.
        const double near = std::min({double(c.x0), double(w - c.x1), double(c.y0), double(h - c.y1)});
        if (bw / bh > 0.75 && bw / bh < 1.33 && c.area >= 0.6 * bw * bh && std::max(bw, bh) >= 0.02 * w &&
            std::max(bw, bh) <= 0.05 * w && near <= 0.1 * std::min(w, h))
            continue;
        inkArea += c.area;
        if (std::max(bw, bh) >= letter) ++marks;
    }
    if (tracing()) qDebug() << "blank? marks" << marks << "ink" << inkArea / (double(w) * h);
    return marks < 2 && inkArea < 0.0005 * w * h;
}
