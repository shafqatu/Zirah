// A figure as a picture for AI apps (zirah-calculator --mcp, mcp.h): a
// program's plot, or the functions of the plot tool, drawn with QPainter on
// a plain light page so any app and any model can read it. Lines in their
// own colour ("" is the ink), dashes and markers as the program asked, bars,
// the title, the axes' names, the legend.
#include "lang.h"
#include "mcp.h"

#include <QBuffer>
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <limits>

namespace calcmcp {
namespace {

const QColor kPage(0xFB, 0xFB, 0xF8);
const QColor kInk(0x1F, 0x29, 0x37);
const QColor kGrid(0xE3, 0xE5, 0xDF);
const QColor kAxis(0x6B, 0x72, 0x80);

// A step of 1, 2 or 5 times a power of ten, about `want` of them across
double niceStep(double span, int want)
{
    if (!(span > 0) || !std::isfinite(span)) return 1;
    const double raw = span / std::max(1, want);
    const double p = std::pow(10.0, std::floor(std::log10(raw)));
    const double m = raw / p;
    return (m < 1.5 ? 1 : m < 3.5 ? 2 : m < 7.5 ? 5 : 10) * p;
}

QString number(double v, double step)
{
    if (std::fabs(v) < step * 1e-9) v = 0;
    const double a = std::fabs(v);
    if (a != 0 && (a >= 1e6 || a < 1e-4)) return QString::number(v, 'g', 3);
    int decimals = 0;
    if (step < 1) decimals = std::min(6, int(std::ceil(-std::log10(step) - 1e-9)));
    QString s = QString::number(v, 'f', decimals);
    if (s.startsWith(u'-')) s.replace(0, 1, QChar(0x2212));
    return s;
}

QColor colourOf(const calclang::Series &s)
{
    if (s.colour.isEmpty()) return kInk;
    const QColor c(s.colour);
    return c.isValid() ? c : kInk;
}

Qt::PenStyle dashOf(int dash)
{
    switch (dash) {
    case 1: return Qt::DashLine;
    case 2: return Qt::DotLine;
    case 3: return Qt::DashDotLine;
    default: return Qt::SolidLine;
    }
}

void marker(QPainter &p, QPointF at, QChar kind, const QColor &c)
{
    const double r = 3.5;
    p.setPen(QPen(c, 1.6));
    p.setBrush(Qt::NoBrush);
    switch (kind.unicode()) {
    case 'o': p.drawEllipse(at, r, r); break;
    case '.': p.setBrush(c); p.drawEllipse(at, 2.0, 2.0); break;
    case 's': p.drawRect(QRectF(at.x() - r, at.y() - r, 2 * r, 2 * r)); break;
    case '+':
        p.drawLine(QPointF(at.x() - r, at.y()), QPointF(at.x() + r, at.y()));
        p.drawLine(QPointF(at.x(), at.y() - r), QPointF(at.x(), at.y() + r));
        break;
    case 'x':
        p.drawLine(QPointF(at.x() - r, at.y() - r), QPointF(at.x() + r, at.y() + r));
        p.drawLine(QPointF(at.x() - r, at.y() + r), QPointF(at.x() + r, at.y() - r));
        break;
    case '*':
        p.drawLine(QPointF(at.x() - r, at.y()), QPointF(at.x() + r, at.y()));
        p.drawLine(QPointF(at.x(), at.y() - r), QPointF(at.x(), at.y() + r));
        p.drawLine(QPointF(at.x() - r * 0.7, at.y() - r * 0.7), QPointF(at.x() + r * 0.7, at.y() + r * 0.7));
        p.drawLine(QPointF(at.x() - r * 0.7, at.y() + r * 0.7), QPointF(at.x() + r * 0.7, at.y() - r * 0.7));
        break;
    default: p.setBrush(c); p.drawEllipse(at, 2.5, 2.5); break;
    }
}

} // namespace

QByteArray drawFigure(const calclang::Figure &figure, double yMin, double yMax)
{
    constexpr int width = 800, height = 500;
    // The range: every finite point (bars stand on 0)
    double x0 = std::numeric_limits<double>::infinity(), x1 = -x0, y0 = x0, y1 = -x0;
    bool anyBars = false;
    for (const calclang::Series &s : figure.series) {
        const qsizetype n = std::min(s.x.size(), s.y.size());
        for (qsizetype i = 0; i < n; ++i) {
            if (!std::isfinite(s.x[i]) || !std::isfinite(s.y[i])) continue;
            x0 = std::min(x0, s.x[i]);
            x1 = std::max(x1, s.x[i]);
            y0 = std::min(y0, s.y[i]);
            y1 = std::max(y1, s.y[i]);
        }
        anyBars = anyBars || s.bars;
    }
    const bool empty = !(x0 <= x1) || !(y0 <= y1);
    if (empty) { x0 = 0; x1 = 1; y0 = 0; y1 = 1; }
    const bool fixedY = std::isfinite(yMin) && std::isfinite(yMax) && yMin < yMax;
    if (fixedY) { y0 = yMin; y1 = yMax; }
    if (anyBars) { y0 = std::min(y0, 0.0); y1 = std::max(y1, 0.0); }
    if (x1 - x0 < 1e-12 * std::max(1.0, std::fabs(x0))) { x0 -= 0.5; x1 += 0.5; }
    if (y1 - y0 < 1e-12 * std::max(1.0, std::fabs(y0))) { y0 -= 0.5; y1 += 0.5; }
    // A little room above and below; bars a half step at each side
    const double padY = fixedY ? 0 : (y1 - y0) * 0.06;
    if (!(anyBars && y0 == 0)) y0 -= padY;
    if (!(anyBars && y1 == 0)) y1 += padY;
    if (anyBars) {
        double gap = x1 - x0;
        for (const calclang::Series &s : figure.series)
            for (qsizetype i = 1; i < std::min(s.x.size(), s.y.size()); ++i)
                if (const double d = std::fabs(s.x[i] - s.x[i - 1]); d > 0) gap = std::min(gap, d);
        if (!(gap > 0)) gap = 1;
        x0 -= gap * 0.6;
        x1 += gap * 0.6;
    }

    QImage img(width, height, QImage::Format_RGB32);
    img.fill(kPage);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    QFont font;
    font.setPixelSize(12);
    p.setFont(font);
    const QFontMetrics fm(font);
    QFont titleFont = font;
    titleFont.setPixelSize(15);
    titleFont.setWeight(QFont::DemiBold);

    const double xStep = niceStep(x1 - x0, 8), yStep = niceStep(y1 - y0, 6);
    // Room for the widest y label
    int yLabelW = 0;
    for (double v = std::ceil(y0 / yStep) * yStep; v <= y1 + yStep * 1e-9; v += yStep) yLabelW = std::max(yLabelW, fm.horizontalAdvance(number(v, yStep)));
    const int left = 16 + yLabelW + (figure.yLabel.isEmpty() ? 0 : fm.height() + 6);
    const int top = figure.title.isEmpty() ? 18 : 18 + QFontMetrics(titleFont).height() + 8;
    const int bottom = 14 + fm.height() + (figure.xLabel.isEmpty() ? 0 : fm.height() + 6);
    const QRectF area(left, top, width - left - 20, height - top - bottom);
    auto px = [&](double x) { return area.left() + (x - x0) / (x1 - x0) * area.width(); };
    auto py = [&](double y) { return area.bottom() - (y - y0) / (y1 - y0) * area.height(); };

    // Grid, numbers, the axes through 0
    p.setPen(QPen(kGrid, 1));
    for (double v = std::ceil(x0 / xStep) * xStep; v <= x1 + xStep * 1e-9; v += xStep) p.drawLine(QPointF(px(v), area.top()), QPointF(px(v), area.bottom()));
    for (double v = std::ceil(y0 / yStep) * yStep; v <= y1 + yStep * 1e-9; v += yStep) p.drawLine(QPointF(area.left(), py(v)), QPointF(area.right(), py(v)));
    p.setPen(kAxis);
    for (double v = std::ceil(x0 / xStep) * xStep; v <= x1 + xStep * 1e-9; v += xStep) {
        const QString t = number(v, xStep);
        p.drawText(QPointF(px(v) - fm.horizontalAdvance(t) / 2.0, area.bottom() + 6 + fm.ascent()), t);
    }
    for (double v = std::ceil(y0 / yStep) * yStep; v <= y1 + yStep * 1e-9; v += yStep) {
        const QString t = number(v, yStep);
        p.drawText(QPointF(area.left() - 8 - fm.horizontalAdvance(t), py(v) + fm.ascent() / 2.0 - 1), t);
    }
    p.setPen(QPen(kAxis, 1.2));
    p.setBrush(Qt::NoBrush);
    p.drawRect(area);
    if (x0 < 0 && x1 > 0) p.drawLine(QPointF(px(0), area.top()), QPointF(px(0), area.bottom()));
    if (y0 < 0 && y1 > 0) p.drawLine(QPointF(area.left(), py(0)), QPointF(area.right(), py(0)));

    // Words around it
    p.setPen(kInk);
    if (!figure.title.isEmpty()) {
        p.setFont(titleFont);
        const QString t = QFontMetrics(titleFont).elidedText(figure.title, Qt::ElideRight, int(area.width()));
        p.drawText(QPointF(area.center().x() - QFontMetrics(titleFont).horizontalAdvance(t) / 2.0, 18 + QFontMetrics(titleFont).ascent()), t);
        p.setFont(font);
    }
    if (!figure.xLabel.isEmpty()) {
        const QString t = fm.elidedText(figure.xLabel, Qt::ElideRight, int(area.width()));
        p.drawText(QPointF(area.center().x() - fm.horizontalAdvance(t) / 2.0, height - 10), t);
    }
    if (!figure.yLabel.isEmpty()) {
        p.save();
        p.translate(14 + fm.ascent(), area.center().y());
        p.rotate(-90);
        const QString t = fm.elidedText(figure.yLabel, Qt::ElideRight, int(area.height()));
        p.drawText(QPointF(-fm.horizontalAdvance(t) / 2.0, 0), t);
        p.restore();
    }

    // The series, inside the frame
    p.save();
    p.setClipRect(area.adjusted(-1, -1, 1, 1));
    for (const calclang::Series &s : figure.series) {
        const QColor c = colourOf(s);
        const qsizetype n = std::min(s.x.size(), s.y.size());
        if (s.bars) {
            double gap = 1;
            for (qsizetype i = 1; i < n; ++i)
                if (const double d = std::fabs(s.x[i] - s.x[i - 1]); d > 0) gap = i == 1 ? d : std::min(gap, d);
            const double w = std::max(2.0, (px(x0 + gap) - px(x0)) * 0.7);
            QColor fill = c;
            fill.setAlphaF(0.75);
            p.setPen(QPen(c, 1));
            p.setBrush(fill);
            for (qsizetype i = 0; i < n; ++i) {
                if (!std::isfinite(s.x[i]) || !std::isfinite(s.y[i])) continue;
                const double a = py(0), b = py(s.y[i]);
                p.drawRect(QRectF(px(s.x[i]) - w / 2, std::min(a, b), w, std::fabs(a - b)));
            }
            continue;
        }
        if (s.line) {
            QPen pen(c, 2.2, dashOf(s.dash), Qt::RoundCap, Qt::RoundJoin);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            QPainterPath path;
            bool open = false;
            double lastY = 0;
            for (qsizetype i = 0; i < n; ++i) {
                const double x = s.x[i], y = s.y[i];
                if (!std::isfinite(x) || !std::isfinite(y)) { open = false; continue; }
                // A leap from far outside to far outside the other way (an asymptote): not joined
                const bool leap = open && ((lastY > y1 && y < y0) || (lastY < y0 && y > y1)) && std::fabs(y - lastY) > 2 * (y1 - y0);
                const QPointF at(px(x), std::clamp(py(y), area.top() - 4000.0, area.bottom() + 4000.0));
                if (!open || leap) path.moveTo(at);
                else path.lineTo(at);
                open = true;
                lastY = y;
            }
            p.drawPath(path);
        }
        if (!s.marker.isNull() && s.marker != QChar(0))
            for (qsizetype i = 0; i < n; ++i)
                if (std::isfinite(s.x[i]) && std::isfinite(s.y[i])) marker(p, QPointF(px(s.x[i]), py(s.y[i])), s.marker, c);
    }
    p.restore();

    // The legend: the series with names
    QList<const calclang::Series *> named;
    for (const calclang::Series &s : figure.series)
        if (!s.label.isEmpty()) named << &s;
    if (!named.isEmpty() && (figure.legend || named.size() > 1)) {
        int w = 0;
        for (const calclang::Series *s : std::as_const(named)) w = std::max(w, fm.horizontalAdvance(s->label.left(60)));
        const int rowH = fm.height() + 4;
        const QRectF box(area.right() - w - 54, area.top() + 8, w + 46, rowH * named.size() + 8);
        p.setPen(QPen(kGrid, 1));
        p.setBrush(QColor(255, 255, 255, 230));
        p.drawRect(box);
        for (int i = 0; i < named.size(); ++i) {
            const calclang::Series &s = *named[i];
            const QColor c = colourOf(s);
            const double y = box.top() + 4 + rowH * i + rowH / 2.0;
            if (s.bars) {
                p.setPen(QPen(c, 1));
                p.setBrush(c);
                p.drawRect(QRectF(box.left() + 8, y - 5, 20, 10));
            } else {
                if (s.line) {
                    p.setPen(QPen(c, 2.2, dashOf(s.dash), Qt::RoundCap));
                    p.drawLine(QPointF(box.left() + 8, y), QPointF(box.left() + 30, y));
                }
                if (!s.marker.isNull() && s.marker != QChar(0)) marker(p, QPointF(box.left() + 19, y), s.marker, c);
            }
            p.setPen(kInk);
            p.drawText(QPointF(box.left() + 38, y + fm.ascent() / 2.0 - 1), s.label.left(60));
        }
    }
    if (empty) {
        p.setPen(kAxis);
        const QString t = QStringLiteral("(nothing to draw)");
        p.drawText(QPointF(area.center().x() - fm.horizontalAdvance(t) / 2.0, area.center().y()), t);
    }
    p.end();

    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return png;
}

} // namespace calcmcp
