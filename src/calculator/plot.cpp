#include "plot.h"

#include "engine.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace
{
using Fx = std::function<double(double)>;

double niceStep(double range, int target)
{
    const double raw = range / std::max(1, target);
    const double mag = std::pow(10.0, std::floor(std::log10(raw)));
    const double f = raw / mag;
    return (f < 1.5 ? 1 : f < 3 ? 2 : f < 7 ? 5 : 10) * mag;
}

QString tick(double v, double step)
{
    if (std::fabs(v) < step * 1e-6) return QStringLiteral("0");
    const int decimals = std::max(0, int(-std::floor(std::log10(step) + 1e-9)));
    QString s = (std::fabs(v) >= 1e6 || std::fabs(v) < 1e-4) ? QString::number(v, 'g', 3) : QString::number(v, 'f', decimals);
    return s.replace(u'-', QChar(0x2212));
}

// The x in [a, b] where h is smallest (golden section)
double minimise(const Fx &h, double a, double b)
{
    const double g = (std::sqrt(5.0) - 1) / 2;
    double c = b - g * (b - a), d = a + g * (b - a);
    double fc = h(c), fd = h(d);
    for (int i = 0; i < 80; ++i) {
        if (fc < fd) { b = d; d = c; fd = fc; c = b - g * (b - a); fc = h(c); }
        else { a = c; c = d; fc = fd; d = a + g * (b - a); fd = h(d); }
    }
    return (a + b) / 2;
}

// Where h crosses or touches zero in [a, b]; jumps across an asymptote don't count
QList<double> zeros(const Fx &h, double a, double b, double tol)
{
    const int n = 1500;
    std::vector<double> xs(n + 1), ys(n + 1);
    for (int i = 0; i <= n; ++i) {
        xs[i] = a + (b - a) * i / n;
        ys[i] = h(xs[i]);
    }
    QList<double> out;
    auto add = [&](double r) { out << r; };
    for (int i = 0; i <= n; ++i) {
        if (!std::isfinite(ys[i])) continue;
        if (ys[i] == 0) { add(xs[i]); continue; }
        if (i > 0 && std::isfinite(ys[i - 1]) && ys[i - 1] != 0 && (ys[i - 1] < 0) != (ys[i] < 0)) {
            double lo = xs[i - 1], hi = xs[i], flo = ys[i - 1];
            for (int k = 0; k < 100; ++k) {
                const double mid = (lo + hi) / 2, fm = h(mid);
                if (!std::isfinite(fm)) break;
                if ((fm < 0) == (flo < 0)) { lo = mid; flo = fm; }
                else hi = mid;
            }
            const double r = (lo + hi) / 2, fr = h(r);
            if (std::isfinite(fr) && std::fabs(fr) <= tol) add(r);
        }
        // Touching zero without crossing, like x² at 0
        if (i > 0 && i < n && std::isfinite(ys[i - 1]) && std::isfinite(ys[i + 1]) && std::fabs(ys[i]) <= std::fabs(ys[i - 1])
            && std::fabs(ys[i]) < std::fabs(ys[i + 1]) && (ys[i - 1] < 0) == (ys[i] < 0) && (ys[i + 1] < 0) == (ys[i] < 0)) {
            const double r = minimise([&](double x) { return std::fabs(h(x)); }, xs[i - 1], xs[i + 1]);
            if (std::fabs(h(r)) <= tol * 1e-3) add(r);
        }
    }
    std::sort(out.begin(), out.end());
    QList<double> unique;
    for (double r : out)
        if (unique.isEmpty() || std::fabs(r - unique.last()) > (b - a) * 1e-6) unique << r;
    return unique;
}

// Local highest points of h in (a, b)
QList<QPointF> peaks(const Fx &h, double a, double b)
{
    const int n = 1200;
    std::vector<double> xs(n + 1), ys(n + 1);
    for (int i = 0; i <= n; ++i) {
        xs[i] = a + (b - a) * i / n;
        ys[i] = h(xs[i]);
    }
    QList<QPointF> out;
    for (int i = 1; i < n; ++i) {
        if (!std::isfinite(ys[i - 1]) || !std::isfinite(ys[i]) || !std::isfinite(ys[i + 1])) continue;
        if (ys[i] > ys[i - 1] && ys[i] >= ys[i + 1]) {
            const double x = minimise([&](double t) { const double v = h(t); return std::isfinite(v) ? -v : INFINITY; }, xs[i - 1], xs[i + 1]);
            // A peak is smooth; a pole (tan x at π/2) jumps right beside it
            const double y = h(x), step = (b - a) * 1e-6, yl = h(x - step), yr = h(x + step);
            const double tol = 1e-3 * (std::fabs(y) + 1.0);
            if (!std::isfinite(y) || !std::isfinite(yl) || !std::isfinite(yr) || std::fabs(yl - y) > tol || std::fabs(yr - y) > tol) continue;
            out << QPointF(x, y);
        }
    }
    return out;
}

QString list(const QList<double> &values, double scale)
{
    QStringList parts;
    for (int i = 0; i < values.size() && i < 6; ++i) parts << Plot::number(values[i], scale);
    if (values.size() > 6) parts << QStringLiteral("…");
    return parts.join(QStringLiteral(", "));
}
} // namespace

Plot::Plot(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    m_factsTimer.setSingleShot(true);
    m_factsTimer.setInterval(80);
    connect(&m_factsTimer, &QTimer::timeout, this, &Plot::computeFacts);
    connect(this, &Plot::styleChanged, this, [this] { update(); });
}

QString Plot::number(double v, double scale)
{
    if (!std::isfinite(v)) return QStringLiteral("—");
    if (std::fabs(v) < std::max(1.0, scale) * 1e-9) return QStringLiteral("0");
    const double k = v / M_PI, kr = std::round(k);
    QString s;
    if (kr != 0 && std::fabs(kr) < 100 && std::fabs(k - kr) < 1e-9) {
        const int n = int(kr);
        s = n == 1 ? QStringLiteral("π") : n == -1 ? QStringLiteral("-π") : QString::number(n) + QStringLiteral("π");
    } else if (std::fabs(v - std::round(v)) < 1e-9 * std::max(1.0, std::fabs(v)) && std::fabs(v) < 1e15) {
        s = QString::number(qint64(std::round(v)));
    } else if (std::fabs(v) >= 1e6 || std::fabs(v) < 1e-3) {
        // 1.633 × 10¹⁶
        const int e = int(std::floor(std::log10(std::fabs(v))));
        QString m = QString::number(v / std::pow(10.0, e), 'f', 3);
        while (m.endsWith(u'0')) m.chop(1);
        if (m.endsWith(u'.')) m.chop(1);
        static const QString sup = QStringLiteral("⁰¹²³⁴⁵⁶⁷⁸⁹");
        QString exp;
        for (QChar ch : QString::number(std::abs(e))) exp += sup[ch.digitValue()];
        s = m + QStringLiteral(" × 10") + (e < 0 ? QStringLiteral("⁻") : QString()) + exp;
    } else {
        s = QString::number(v, 'f', 3);
        while (s.endsWith(u'0')) s.chop(1);
        if (s.endsWith(u'.')) s.chop(1);
    }
    return s.replace(u'-', QChar(0x2212));
}

void Plot::setFunctions(const QVariantList &list)
{
    QStringList before, after;
    for (const Fn &f : std::as_const(m_fns)) before << f.name;
    m_functionsIn = list;
    m_fns.clear();
    CalcEngine *engine = CalcEngine::instance();
    for (const QVariant &v : list) {
        const QVariantMap m = v.toMap();
        Fn f;
        f.name = m.value(QStringLiteral("name")).toString();
        f.color = m.value(QStringLiteral("color")).value<QColor>();
        f.dash = m.value(QStringLiteral("dash")).toInt();
        f.program = engine ? engine->program(f.name) : nullptr;
        if (f.program) {
            m_fns << f;
            after << f.name;
        }
    }
    emit functionsChanged();
    if (after != before && !m_movedByHand) fitHeight();
    computeTrace();
    m_factsTimer.start();
    update();
}

void Plot::setHoverPx(double px)
{
    if (px == m_hoverPx) return;
    m_hoverPx = px;
    computeTrace();
}

void Plot::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    computeTrace();
    update();
}

void Plot::viewMoved(bool byHand)
{
    if (byHand) m_movedByHand = true;
    emit viewChanged();
    computeTrace();
    m_factsTimer.start();
    update();
}

void Plot::pan(double dxPx, double dyPx)
{
    if (width() < 1 || height() < 1) return;
    const double dx = dxPx / width() * (m_x1 - m_x0), dy = dyPx / height() * (m_y1 - m_y0);
    m_x0 -= dx;
    m_x1 -= dx;
    m_y0 += dy;
    m_y1 += dy;
    viewMoved(true);
}

void Plot::zoomAt(double px, double py, double factor)
{
    if (width() < 1 || height() < 1) return;
    const double xs = m_x1 - m_x0, ys = m_y1 - m_y0;
    if ((factor < 1 && (xs < 1e-8 || ys < 1e-8)) || (factor > 1 && (xs > 1e8 || ys > 1e8))) return;
    const double x = toX(px), y = m_y0 + (1.0 - py / height()) * ys;
    m_x0 = x - (x - m_x0) * factor;
    m_x1 = x + (m_x1 - x) * factor;
    m_y0 = y - (y - m_y0) * factor;
    m_y1 = y + (m_y1 - y) * factor;
    viewMoved(true);
}

void Plot::setView(double x0, double x1, double y0, double y1)
{
    if (!(x1 > x0) || !(y1 > y0)) return;
    m_x0 = x0;
    m_x1 = x1;
    m_y0 = y0;
    m_y1 = y1;
    viewMoved(true);
}

void Plot::resetView()
{
    m_movedByHand = false;
    if (m_showFigure) {
        fitFigure();
        return;
    }
    m_x0 = -10;
    m_x1 = 10;
    fitHeight();
}

// ---- a program's figure --------------------------------------------------------------

bool Plot::hasFigure() const
{
    const CalcEngine *engine = CalcEngine::instance();
    return engine && engine->figure();
}

void Plot::setShowFigure(bool on)
{
    if (on == m_showFigure) return;
    m_showFigure = on;
    if (on && !m_figureConnected) {
        if (CalcEngine *engine = CalcEngine::instance()) {
            connect(engine, &CalcEngine::figureChanged, this, &Plot::figureArrived);
            m_figureConnected = true;
        }
    }
    emit showFigureChanged();
    if (on) fitFigure();
    update();
}

void Plot::figureArrived()
{
    emit showFigureChanged();
    if (!m_showFigure) return;
    m_movedByHand = false;
    fitFigure();
}

// The figure's points in view, with a little room round them (and 0 under bars)
void Plot::fitFigure()
{
    const CalcEngine *engine = CalcEngine::instance();
    const calclang::Figure *fig = engine ? engine->figure() : nullptr;
    double x0 = INFINITY, x1 = -INFINITY, y0 = INFINITY, y1 = -INFINITY;
    bool bars = false;
    double barGap = INFINITY;
    if (fig) {
        for (const calclang::Series &s : fig->series) {
            const int n = std::min(s.x.size(), s.y.size());
            for (int i = 0; i < n; ++i) {
                if (!std::isfinite(s.x[i]) || !std::isfinite(s.y[i])) continue;
                x0 = std::min(x0, s.x[i]);
                x1 = std::max(x1, s.x[i]);
                y0 = std::min(y0, s.y[i]);
                y1 = std::max(y1, s.y[i]);
                if (s.bars && i > 0 && std::isfinite(s.x[i - 1])) barGap = std::min(barGap, std::fabs(s.x[i] - s.x[i - 1]));
            }
            bars = bars || s.bars;
        }
    }
    if (!(x1 >= x0) || !(y1 >= y0)) {
        x0 = -1; x1 = 1; y0 = -1; y1 = 1;
    }
    if (bars) {
        y0 = std::min(y0, 0.0);
        y1 = std::max(y1, 0.0);
        const double half = std::isfinite(barGap) && barGap > 0 ? barGap / 2 : 0.5;
        x0 -= half;
        x1 += half;
    }
    if (x1 - x0 < 1e-12) { x0 -= 1; x1 += 1; }
    if (y1 - y0 < 1e-12) { y0 -= 1; y1 += 1; }
    const double px = (x1 - x0) * 0.05, py = (y1 - y0) * 0.08;
    m_x0 = x0 - px;
    m_x1 = x1 + px;
    m_y0 = y0 - py;
    m_y1 = y1 + py;
    viewMoved(false);
}

QPen Plot::linePen(const QColor &colour, int dash, double width) const
{
    QPen pen(colour, width);
    pen.setJoinStyle(Qt::RoundJoin);
    pen.setCapStyle(dash == 2 ? Qt::RoundCap : Qt::FlatCap);
    if (dash == 1) pen.setDashPattern({3.5, 2.5});
    else if (dash == 2) pen.setDashPattern({0.1, 2.2});
    else if (dash == 3) pen.setDashPattern({3.5, 2, 0.1, 2});
    return pen;
}

void Plot::paintFigure(QPainter *p, const QFontMetricsF &fm)
{
    const CalcEngine *engine = CalcEngine::instance();
    const calclang::Figure *fig = engine ? engine->figure() : nullptr;
    if (!fig) return;
    const double w = width(), h = height();
    int styled = 0;     // Mono: the coloured series take styles in turn
    struct Key
    {
        QString label;
        QPen pen;
        QChar marker;
        bool line, bars;
    };
    QList<Key> keys;
    for (int si = 0; si < fig->series.size(); ++si) {
        const calclang::Series &s = fig->series[si];
        const bool coloured = !s.colour.isEmpty() && !m_noColour;
        const QColor colour = coloured ? QColor(s.colour) : m_inkColor;
        int dash = s.dash;
        if (m_noColour && !s.colour.isEmpty() && dash == 0) dash = (styled++) % 3;
        const int n = std::min(s.x.size(), s.y.size());
        const QPen pen = linePen(colour, dash, 2.2);
        if (s.bars) {
            // Bars from 0, as wide as the gap to the next one allows
            double gap = INFINITY;
            for (int i = 1; i < n; ++i)
                if (std::isfinite(s.x[i]) && std::isfinite(s.x[i - 1])) gap = std::min(gap, std::fabs(s.x[i] - s.x[i - 1]));
            const double half = (std::isfinite(gap) && gap > 0 ? gap : 1.0) * 0.38;
            QColor fill = colour;
            fill.setAlphaF(0.45);
            p->setPen(QPen(colour, 1.4));
            p->setBrush(fill);
            for (int i = 0; i < n; ++i) {
                if (!std::isfinite(s.x[i]) || !std::isfinite(s.y[i])) continue;
                const double l = toPx(s.x[i] - half), r = toPx(s.x[i] + half), top = toPy(std::max(0.0, s.y[i])), bottom = toPy(std::min(0.0, s.y[i]));
                p->drawRect(QRectF(QPointF(l, top), QPointF(r, bottom)).normalized());
            }
        } else if (s.line && n > 1) {
            p->setPen(pen);
            p->setBrush(Qt::NoBrush);
            QPainterPath path;
            bool open = false;
            for (int i = 0; i < n; ++i) {
                if (!std::isfinite(s.x[i]) || !std::isfinite(s.y[i])) { open = false; continue; }
                const QPointF pt(toPx(s.x[i]), std::clamp(toPy(s.y[i]), -1e5, 1e5));
                if (open) path.lineTo(pt);
                else path.moveTo(pt);
                open = true;
            }
            p->drawPath(path);
        }
        if (!s.marker.isNull() && !s.bars) {
            p->setPen(QPen(colour, 1.6));
            for (int i = 0; i < n; ++i) {
                if (!std::isfinite(s.x[i]) || !std::isfinite(s.y[i])) continue;
                const QPointF c(toPx(s.x[i]), toPy(s.y[i]));
                if (c.x() < -6 || c.x() > w + 6 || c.y() < -6 || c.y() > h + 6) continue;
                const char m = s.marker.toLatin1();
                p->setBrush(Qt::NoBrush);
                if (m == 'o') p->drawEllipse(c, 3.5, 3.5);
                else if (m == 's') p->drawRect(QRectF(c.x() - 3.5, c.y() - 3.5, 7, 7));
                else if (m == '.') { p->setBrush(colour); p->drawEllipse(c, 2, 2); }
                if (m == 'x' || m == '*') { p->drawLine(c + QPointF(-3.5, -3.5), c + QPointF(3.5, 3.5)); p->drawLine(c + QPointF(-3.5, 3.5), c + QPointF(3.5, -3.5)); }
                if (m == '+' || m == '*') { p->drawLine(c + QPointF(-4, 0), c + QPointF(4, 0)); p->drawLine(c + QPointF(0, -4), c + QPointF(0, 4)); }
            }
        }
        keys << Key{s.label, pen, s.marker, s.line, s.bars};
    }

    // Axis names
    p->setPen(m_labelColor);
    if (!fig->xLabel.isEmpty()) p->drawText(QRectF(0, h - fm.height() - 2, w - 6, fm.height()), Qt::AlignRight | Qt::AlignBottom, fig->xLabel);
    if (!fig->yLabel.isEmpty()) {
        p->save();
        p->translate(4, 6);
        p->rotate(90);
        p->drawText(QRectF(0, -fm.height(), h - 12, fm.height()), Qt::AlignLeft | Qt::AlignBottom, fig->yLabel);
        p->restore();
    }
    // The legend: top right, on the glass
    if (fig->legend) {
        QList<Key> shown;
        for (const Key &k : std::as_const(keys))
            if (!k.label.isEmpty()) shown << k;
        if (!shown.isEmpty()) {
            double lw = 0;
            for (const Key &k : std::as_const(shown)) lw = std::max(lw, fm.horizontalAdvance(k.label));
            const double rowH = fm.height() + 4, boxW = lw + 44, boxH = rowH * shown.size() + 8;
            const QRectF box(w - boxW - 8, 8, boxW, boxH);
            p->setPen(QPen(m_labelColor, 1));
            p->setBrush(m_markFill);
            p->drawRect(box);
            for (int i = 0; i < shown.size(); ++i) {
                const Key &k = shown[i];
                const double y = box.top() + 4 + rowH * i + rowH / 2;
                if (k.bars) {
                    QColor fill = k.pen.color();
                    fill.setAlphaF(0.45);
                    p->setPen(QPen(k.pen.color(), 1.2));
                    p->setBrush(fill);
                    p->drawRect(QRectF(box.left() + 8, y - 4, 20, 8));
                } else {
                    if (k.line) {
                        p->setPen(k.pen);
                        p->drawLine(QPointF(box.left() + 8, y), QPointF(box.left() + 28, y));
                    }
                    if (!k.marker.isNull()) {
                        p->setPen(QPen(k.pen.color(), 1.6));
                        p->setBrush(Qt::NoBrush);
                        p->drawRect(QRectF(box.left() + 15, y - 3, 6, 6));
                    }
                }
                p->setPen(m_labelColor);
                p->drawText(QRectF(box.left() + 36, y - fm.height() / 2, lw + 4, fm.height()), Qt::AlignLeft | Qt::AlignVCenter, k.label);
            }
        }
    }
}

void Plot::fitHeight()
{
    std::vector<double> ys;
    for (const Fn &f : std::as_const(m_fns)) {
        for (int k = 0; k <= 400; ++k) {
            const double y = (*f.program)(m_x0 + (m_x1 - m_x0) * k / 400);
            if (std::isfinite(y)) ys.push_back(y);
        }
    }
    double lo = -6, hi = 6;
    if (!ys.empty()) {
        std::sort(ys.begin(), ys.end());
        lo = ys[size_t(ys.size() * 0.02)];
        hi = ys[std::min(ys.size() - 1, size_t(ys.size() * 0.98))];
        if (hi - lo < 1e-9) { lo -= 1; hi += 1; }
        const double pad = (hi - lo) * 0.12;
        lo -= pad;
        hi += pad;
        // Keep the x axis in sight when it is close
        const double span = hi - lo;
        if (lo > 0 && lo < 0.4 * span) lo = -0.05 * span;
        if (hi < 0 && -hi < 0.4 * span) hi = 0.05 * span;
    }
    m_y0 = lo;
    m_y1 = hi;
    viewMoved(false);
}

void Plot::computeTrace()
{
    QVariantList trace;
    QString tx;
    if (m_hoverPx >= 0 && width() > 1 && !m_fns.isEmpty() && !m_showFigure) {
        const double x = toX(m_hoverPx);
        tx = number(x, m_x1 - m_x0);
        for (const Fn &f : std::as_const(m_fns)) {
            const double y = (*f.program)(x);
            if (!std::isfinite(y)) continue;
            trace << QVariantMap{{QStringLiteral("name"), f.name}, {QStringLiteral("color"), f.color.name()},
                                 {QStringLiteral("value"), number(y, m_y1 - m_y0)}, {QStringLiteral("py"), toPy(y)}};
        }
    }
    m_trace = trace;
    m_traceX = tx;
    emit hoverChanged();
    update();
}

void Plot::computeFacts()
{
    m_marks.clear();
    QVariantList facts;
    const double xspan = m_x1 - m_x0, yspan = m_y1 - m_y0;
    const double tol = 1e-7 * std::max(1.0, yspan);
    const int count = std::min<int>(m_fns.size(), 3);
    // Each function's own facts, then where it meets the ones before it
    for (int i = 0; i < count; ++i) {
        const Fn &f = m_fns[i];
        const Program &p = *f.program;
        const Fx h = [&p](double x) { return p(x); };
        const QList<double> r = zeros(h, m_x0, m_x1, tol);
        for (double x : r) m_marks << Mark{x, 0.0, 0, f.color};
        if (!r.isEmpty()) facts << QVariantMap{{QStringLiteral("label"), tr("Roots of %1").arg(f.name)}, {QStringLiteral("value"), list(r, xspan)}};

        const QList<QPointF> top = peaks(h, m_x0, m_x1);
        const QList<QPointF> bottom = peaks([&p](double x) { return -p(x); }, m_x0, m_x1);
        if (!top.isEmpty()) {
            const QPointF best = *std::max_element(top.begin(), top.end(), [](const QPointF &a, const QPointF &b) { return a.y() < b.y(); });
            m_marks << Mark{best.x(), best.y(), 1, f.color};
            facts << QVariantMap{{QStringLiteral("label"), tr("Highest point of %1").arg(f.name)},
                                 {QStringLiteral("value"), QStringLiteral("(%1, %2)").arg(number(best.x(), xspan), number(best.y(), yspan))}};
        }
        if (!bottom.isEmpty()) {
            const QPointF best = *std::max_element(bottom.begin(), bottom.end(), [](const QPointF &a, const QPointF &b) { return a.y() < b.y(); });
            m_marks << Mark{best.x(), -best.y(), 1, f.color};
            facts << QVariantMap{{QStringLiteral("label"), tr("Lowest point of %1").arg(f.name)},
                                 {QStringLiteral("value"), QStringLiteral("(%1, %2)").arg(number(best.x(), xspan), number(-best.y(), yspan))}};
        }
        for (int j = 0; j < i; ++j) {
            const Program &a = *m_fns[j].program;
            const QList<double> c = zeros([&](double x) { return a(x) - p(x); }, m_x0, m_x1, tol);
            for (double x : c) m_marks << Mark{x, a(x), 2, f.color};
            if (!c.isEmpty())
                facts << QVariantMap{{QStringLiteral("label"), tr("%1 = %2 at x =").arg(m_fns[j].name, f.name)}, {QStringLiteral("value"), list(c, xspan)}};
        }
    }
    m_facts = facts.mid(0, 8);
    emit factsChanged();
    update();
}

void Plot::paint(QPainter *p)
{
    const double w = width(), h = height();
    if (w < 2 || h < 2) return;
    p->setRenderHint(QPainter::Antialiasing, true);
    QFont font(m_fontFamily);
    font.setPixelSize(m_fontSize);
    p->setFont(font);
    const QFontMetricsF fm(font);

    // Grid
    const double sx = niceStep(m_x1 - m_x0, std::max(4, int(w / 70))), sy = niceStep(m_y1 - m_y0, std::max(3, int(h / 55)));
    if (m_gridStyle == 2) {
        // An LCD's grid: dots where the lines would cross, and fainter ones between
        p->setPen(Qt::NoPen);
        QColor faint = m_gridColor;
        faint.setAlphaF(m_gridColor.alphaF() * 0.55);
        for (int pass = 0; pass < 2; ++pass) {
            const double stepX = pass ? sx : sx / 2, stepY = pass ? sy : sy / 2;
            const double dot = pass ? 1.8 : 1.3;
            p->setBrush(pass ? m_gridColor : faint);
            for (double gx = std::ceil(m_x0 / stepX) * stepX; gx <= m_x1; gx += stepX)
                for (double gy = std::ceil(m_y0 / stepY) * stepY; gy <= m_y1; gy += stepY)
                    p->drawRect(QRectF(std::round(toPx(gx)) - dot / 2, std::round(toPy(gy)) - dot / 2, dot, dot));
        }
    } else {
        p->setPen(QPen(m_gridColor, 1, m_gridStyle == 1 ? Qt::DotLine : Qt::SolidLine));
        for (double gx = std::ceil(m_x0 / sx) * sx; gx <= m_x1; gx += sx) {
            const double px = std::round(toPx(gx)) + 0.5;
            p->drawLine(QPointF(px, 0), QPointF(px, h));
        }
        for (double gy = std::ceil(m_y0 / sy) * sy; gy <= m_y1; gy += sy) {
            const double py = std::round(toPy(gy)) + 0.5;
            p->drawLine(QPointF(0, py), QPointF(w, py));
        }
    }

    // Axes with their ticks, and their numbers (kept on screen when an axis is out of view)
    const double ax = toPx(0), ay = toPy(0);
    p->setPen(QPen(m_axisColor, 1.4));
    if (ay >= 0 && ay <= h) {
        p->drawLine(QPointF(0, ay), QPointF(w, ay));
        for (double gx = std::ceil(m_x0 / sx) * sx; gx <= m_x1; gx += sx) p->drawLine(QPointF(toPx(gx), ay - 4), QPointF(toPx(gx), ay + 4));
    }
    if (ax >= 0 && ax <= w) {
        p->drawLine(QPointF(ax, 0), QPointF(ax, h));
        for (double gy = std::ceil(m_y0 / sy) * sy; gy <= m_y1; gy += sy) p->drawLine(QPointF(ax - 4, toPy(gy)), QPointF(ax + 4, toPy(gy)));
    }
    p->setPen(m_labelColor);
    const double labelY = std::clamp(ay + 7, 3.0, h - fm.height() - 3);
    for (double gx = std::ceil(m_x0 / sx) * sx; gx <= m_x1; gx += sx) {
        if (std::fabs(gx) < sx * 1e-6) continue;
        const double px = toPx(gx);
        if (px < 14 || px > w - 14) continue;
        p->drawText(QRectF(px - 40, labelY, 80, fm.height()), Qt::AlignHCenter | Qt::AlignTop, tick(gx, sx));
    }
    const double labelX = std::clamp(ax + 8, 4.0, w - 60);
    for (double gy = std::ceil(m_y0 / sy) * sy; gy <= m_y1; gy += sy) {
        if (std::fabs(gy) < sy * 1e-6) continue;
        const double py = toPy(gy);
        if (py < 10 || py > h - 10) continue;
        p->drawText(QRectF(labelX, py - fm.height() / 2, 60, fm.height()), Qt::AlignLeft | Qt::AlignVCenter, tick(gy, sy));
    }
    if (ax >= 0 && ax <= w && ay >= 0 && ay <= h) p->drawText(QRectF(ax + 8, ay + 7, 40, fm.height()), Qt::AlignLeft | Qt::AlignTop, QStringLiteral("0"));

    if (m_showFigure) {
        paintFigure(p, fm);
        return;
    }

    // The functions: a point per pixel, broken where they aren't defined or jump
    for (int i = 0; i < m_fns.size(); ++i) {
        const Fn &f = m_fns[i];
        p->setPen(linePen(f.color, f.dash, 2.4));
        p->setBrush(Qt::NoBrush);
        QPainterPath path;
        bool open = false;
        double lastPy = 0, lastX = 0;
        const int n = int(w);
        for (int k = 0; k <= n; ++k) {
            const double px = w * k / n, x = toX(px), y = (*f.program)(x);
            if (!std::isfinite(y)) { open = false; continue; }
            const double py = toPy(y);
            if (open && std::fabs(py - lastPy) > h) {
                const double mid = (*f.program)((x + lastX) / 2), mpy = toPy(mid);
                if (!std::isfinite(mid) || mpy < std::min(py, lastPy) - h / 2 || mpy > std::max(py, lastPy) + h / 2) open = false;
            }
            const QPointF pt(px, std::clamp(py, -1e5, 1e5));
            if (open) path.lineTo(pt);
            else path.moveTo(pt);
            open = true;
            lastPy = py;
            lastX = x;
        }
        p->drawPath(path);
    }

    // Roots, highest and lowest points, crossings: square, as an LCD draws them
    for (const Mark &m : std::as_const(m_marks)) {
        const QPointF c(toPx(m.x), toPy(m.y));
        if (c.x() < -6 || c.x() > w + 6 || c.y() < -6 || c.y() > h + 6) continue;
        if (m.kind == 2) {
            p->setPen(Qt::NoPen);
            p->setBrush(m.color);
            p->drawRect(QRectF(c.x() - 3.5, c.y() - 3.5, 7, 7));
        } else {
            p->setPen(QPen(m.color, 1.8));
            p->setBrush(m_markFill);
            const double r = m.kind == 1 ? 4.5 : 3.5;
            p->drawRect(QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r));
        }
    }

    // What's under the pointer: a dotted line down, and a square on each function
    if (m_hoverPx >= 0 && m_hoverPx <= w) {
        p->setPen(QPen(m_axisColor, 1, Qt::DotLine));
        p->drawLine(QPointF(std::round(m_hoverPx) + 0.5, 0), QPointF(std::round(m_hoverPx) + 0.5, h));
        for (const QVariant &v : std::as_const(m_trace)) {
            const QVariantMap t = v.toMap();
            const double py = t.value(QStringLiteral("py")).toDouble();
            if (py < -6 || py > h + 6) continue;
            p->setPen(QPen(m_markFill, 1.5));
            p->setBrush(QColor(t.value(QStringLiteral("color")).toString()));
            p->drawRect(QRectF(m_hoverPx - 4.5, py - 4.5, 9, 9));
        }
    }
}
