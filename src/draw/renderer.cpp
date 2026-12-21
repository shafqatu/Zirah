#include "renderer.h"
#include "sketch.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <cmath>

namespace ZirahDraw
{
namespace
{
constexpr qreal hachureAngle = -41;

qreal haloExtra(qreal width) { return std::max<qreal>(1.5, width * 0.4); }

QColor withAlpha(QColor c, qreal factor)
{
    c.setAlphaF(c.alphaF() * factor);
    return c;
}

QPen strokePen(const QColor &c, qreal w)
{
    QPen pen(c, std::max<qreal>(0.5, w), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    return pen;
}

// The outline each kind draws, unrotated (normal style)
QPainterPath outlinePath(const Mark &m)
{
    QPainterPath path;
    switch (m.kind) {
    case Kind::Rect: {
        const QRectF r = boxRect(m);
        const qreal radius = std::min({m.width * 1.2, r.width() / 2, r.height() / 2});
        path.addRoundedRect(r, radius, radius);
        break;
    }
    case Kind::Ellipse:
        path.addEllipse(boxRect(m));
        break;
    case Kind::Triangle:
    case Kind::Diamond:
        path.addPolygon(QPolygonF(m.points));
        path.closeSubpath();
        break;
    default:
        break;
    }
    return path;
}

QPolygonF fillPolygon(const Mark &m)
{
    switch (m.kind) {
    case Kind::Rect: return QPolygonF(boxRect(m));
    case Kind::Ellipse: return Sketch::ellipsePolygon(boxRect(m), 64);
    default: return QPolygonF(m.points);
    }
}

// An arrow's head: the two wing tips around points[1]
void arrowHead(const Mark &m, QPointF *wing1, QPointF *wing2, qreal *shaftLength)
{
    const QPointF tip = m.points[1];
    const QPointF from = arrowCurved(m) ? arrowControl(m) : m.points[0];
    QPointF dir = tip - from;
    qreal len = std::hypot(dir.x(), dir.y());
    if (len < 0.001) { dir = QPointF(1, 0); len = 1; }
    dir /= len;
    const qreal shaft = std::hypot(m.points[1].x() - m.points[0].x(), m.points[1].y() - m.points[0].y());
    const qreal head = std::min(m.width * 3 + 6, std::max<qreal>(6, shaft * 0.45));
    const qreal a = 32 * M_PI / 180;
    auto rot = [](QPointF v, qreal t) { return QPointF(v.x() * std::cos(t) - v.y() * std::sin(t), v.x() * std::sin(t) + v.y() * std::cos(t)); };
    *wing1 = tip - rot(dir, a) * head;
    *wing2 = tip - rot(dir, -a) * head;
    if (shaftLength) *shaftLength = shaft;
}

QPainterPath arrowShaft(const Mark &m)
{
    QPainterPath p(m.points[0]);
    if (arrowCurved(m)) p.quadTo(arrowControl(m), m.points[1]);
    else p.lineTo(m.points[1]);
    return p;
}

void boxBlurPass(QImage &img, int radius, bool horizontal)
{
    if (radius < 1) return;
    const int w = img.width(), h = img.height();
    const int outer = horizontal ? h : w, inner = horizontal ? w : h;
    QList<quint32> line(inner);
    for (int o = 0; o < outer; ++o) {
        auto px = [&](int i) -> quint32 & {
            return horizontal ? reinterpret_cast<quint32 *>(img.scanLine(o))[i] : reinterpret_cast<quint32 *>(img.scanLine(i))[o];
        };
        for (int i = 0; i < inner; ++i) line[i] = px(i);
        qint64 sum[4] = {0, 0, 0, 0};
        auto add = [&](quint32 v, int s) {
            sum[0] += s * qint64(v >> 24); sum[1] += s * qint64((v >> 16) & 0xFF);
            sum[2] += s * qint64((v >> 8) & 0xFF); sum[3] += s * qint64(v & 0xFF);
        };
        const int span = 2 * radius + 1;
        for (int i = -radius; i <= radius; ++i) add(line[std::clamp(i, 0, inner - 1)], 1);
        for (int i = 0; i < inner; ++i) {
            px(i) = (quint32(sum[0] / span) << 24) | (quint32(sum[1] / span) << 16) | (quint32(sum[2] / span) << 8) | quint32(sum[3] / span);
            add(line[std::clamp(i - radius, 0, inner - 1)], -1);
            add(line[std::clamp(i + radius + 1, 0, inner - 1)], 1);
        }
    }
}
}

bool Renderer::isLight(const QColor &c)
{
    const qreal l = 0.2126 * c.redF() + 0.7152 * c.greenF() + 0.0722 * c.blueF();
    return l > 0.62;
}

QColor Renderer::haloColor(const QColor &ink)
{
    return isLight(ink) ? QColor(15, 23, 42, 190) : QColor(255, 255, 255, 240);
}

QImage pixelated(const QImage &source, int block)
{
    QImage img = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    block = std::max(2, block);
    const int w = img.width(), h = img.height();
    for (int by = 0; by < h; by += block) {
        for (int bx = 0; bx < w; bx += block) {
            const int ex = std::min(w, bx + block), ey = std::min(h, by + block);
            quint64 s[4] = {0, 0, 0, 0};
            const quint64 n = quint64(ex - bx) * quint64(ey - by);
            for (int y = by; y < ey; ++y) {
                const quint32 *row = reinterpret_cast<const quint32 *>(img.constScanLine(y));
                for (int x = bx; x < ex; ++x) {
                    const quint32 v = row[x];
                    s[0] += v >> 24; s[1] += (v >> 16) & 0xFF; s[2] += (v >> 8) & 0xFF; s[3] += v & 0xFF;
                }
            }
            const quint32 avg = (quint32(s[0] / n) << 24) | (quint32(s[1] / n) << 16) | (quint32(s[2] / n) << 8) | quint32(s[3] / n);
            for (int y = by; y < ey; ++y) {
                quint32 *row = reinterpret_cast<quint32 *>(img.scanLine(y));
                std::fill(row + bx, row + ex, avg);
            }
        }
    }
    return img;
}

QImage blurred(const QImage &source, int strength)
{
    // Shrinking first throws the detail away for good (a plain blur of a
    // few pixels can be partly undone); the box passes then smooth out the
    // blocks so it reads as a blur.
    const int shrink = std::max(4, strength / 2);
    const QSize small(std::max(1, source.width() / shrink), std::max(1, source.height() / shrink));
    QImage img = source.convertToFormat(QImage::Format_ARGB32_Premultiplied)
                     .scaled(small, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                     .scaled(source.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                     .convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int r = std::max(2, shrink / 2);
    for (int pass = 0; pass < 2; ++pass) {
        boxBlurPass(img, r, true);
        boxBlurPass(img, r, false);
    }
    return img;
}

const QImage &Renderer::patch(const Scene &scene, const Mark &m, QRect *where)
{
    static const QImage none;
    const QRect r = boxRect(m).toAlignedRect() & scene.background.rect();
    *where = r;
    if (r.isEmpty()) return none;
    const int block = int(std::lround(effectBlock(m)));
    Patch &p = m_patches[m.id];
    if (p.rect == r && p.block == block && p.kind == m.kind && p.key == scene.background.cacheKey() && !p.image.isNull())
        return p.image;
    const QImage src = scene.background.copy(r);
    p.rect = r;
    p.block = block;
    p.kind = m.kind;
    p.key = scene.background.cacheKey();
    p.image = m.kind == Kind::Pixelate ? pixelated(src, block) : blurred(src, block);
    return p.image;
}

QRectF Renderer::sceneBounds(const Scene &s)
{
    if (!s.background.isNull()) return QRectF(QPointF(0, 0), QSizeF(s.background.size()));
    if (!s.pageSize.isEmpty()) return QRectF(QPointF(0, 0), s.pageSize);
    QRectF b;
    for (const Mark &m : s.marks)
        if (m.kind != Kind::Crop) b = b.united(visualBounds(m));
    if (b.isEmpty()) return QRectF(0, 0, 800, 600);
    return b.adjusted(-24, -24, 24, 24);
}

QRectF Renderer::exportArea(const Scene &s)
{
    const QRectF bounds = sceneBounds(s);
    for (const Mark &m : s.marks)
        if (m.kind == Kind::Crop) {
            const QRectF c = boxRect(m) & bounds;
            if (c.width() >= 1 && c.height() >= 1) return c;
        }
    return bounds;
}

QImage Renderer::exportImage(const Scene &s, QString *error)
{
    const QRect area = exportArea(s).toAlignedRect();
    if (area.isEmpty() || qint64(area.width()) * area.height() > 400'000'000LL) {
        if (error) *error = QStringLiteral("The picture is too large to save.");
        return QImage();
    }
    const bool alpha = s.background.isNull() ? !s.pageColor.isValid() || s.pageColor.alpha() < 255 : s.background.hasAlphaChannel();
    QImage img(area.size(), alpha ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    if (img.isNull()) {
        if (error) *error = QStringLiteral("There isn't enough memory to save the picture.");
        return QImage();
    }
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform | QPainter::TextAntialiasing);
    p.translate(-area.topLeft());
    Renderer r;
    Options o;
    o.exporting = true;
    o.visible = QRectF(area);
    r.paint(&p, s, o);
    p.end();
    return img;
}

void Renderer::paint(QPainter *p, const Scene &s, const Options &o)
{
    if (o.drawPage) {
        if (!s.background.isNull()) {
            p->drawImage(QPointF(0, 0), s.background);
        } else if (s.pageColor.isValid() && s.pageColor.alpha() > 0) {
            p->fillRect(s.pageSize.isEmpty() ? (o.visible.isEmpty() ? sceneBounds(s) : o.visible) : QRectF(QPointF(0, 0), s.pageSize), s.pageColor);
        }
    }
    bool spotlights = false;
    for (const Mark &m : s.marks) {
        if (m.id == o.hiddenId || m.kind == Kind::Crop) continue;
        if (m.kind == Kind::Spotlight) {
            // Every spotlight shares one shade, cut where the first one sits in the order
            if (!spotlights) paintSpotlights(p, s, o);
            spotlights = true;
            continue;
        }
        paintMark(p, s, m, o);
    }
    if (!o.exporting) {
        for (const Mark &m : s.marks) {
            if (m.kind != Kind::Crop) continue;
            const QRectF bounds = sceneBounds(s);
            QPainterPath shade;
            shade.addRect(bounds);
            QPainterPath hole;
            hole.addRect(boxRect(m));
            p->fillPath(shade.subtracted(hole), QColor(0, 0, 0, 115));
            p->save();
            QPen white(QColor(255, 255, 255), 0);
            white.setCosmetic(true);
            p->setPen(white);
            p->setBrush(Qt::NoBrush);
            p->drawRect(boxRect(m));
            QPen dash(QColor(15, 23, 42), 0, Qt::DashLine);
            dash.setCosmetic(true);
            p->setPen(dash);
            p->drawRect(boxRect(m));
            p->restore();
        }
    }
}

void Renderer::paintSpotlights(QPainter *p, const Scene &s, const Options &o)
{
    QRectF area = s.background.isNull() && s.pageSize.isEmpty() && !o.visible.isEmpty() ? o.visible : sceneBounds(s);
    QPainterPath shade;
    shade.addRect(area);
    QPainterPath holes;
    holes.setFillRule(Qt::WindingFill);
    for (const Mark &m : s.marks) {
        if (m.kind != Kind::Spotlight) continue;
        const QRectF r = boxRect(m);
        const qreal radius = std::min<qreal>(16, std::min(r.width(), r.height()) * 0.12);
        holes.addRoundedRect(r, radius, radius);
    }
    p->save();
    p->setPen(Qt::NoPen);
    p->fillPath(shade.subtracted(holes), QColor(0, 0, 0, 140));
    p->restore();
}

void Renderer::paintMagnify(QPainter *p, const Scene &s, const Mark &m)
{
    const QRectF lens = boxRect(m);
    if (lens.width() < 2 || lens.height() < 2) return;
    const QPointF spot = m.points.size() > 2 ? m.points[2] : lens.center();
    const qreal f = m.factor;
    const QRectF source(spot.x() - lens.width() / (2 * f), spot.y() - lens.height() / (2 * f), lens.width() / f, lens.height() / f);
    const qreal ring = std::max<qreal>(2, m.width * 0.75);
    p->save();
    // A callout: the spot it shows, joined to the lens
    if (QLineF(spot, lens.center()).length() > std::min(lens.width(), lens.height()) / 2) {
        // (the lens is drawn over the inner half of the line)
        const QLineF join(spot, lens.center());
        p->setBrush(Qt::NoBrush);
        p->setPen(strokePen(haloColor(m.color), ring + 2 * haloExtra(ring)));
        p->drawLine(join);
        p->drawEllipse(source);
        p->setPen(strokePen(m.color, ring * 0.7));
        p->drawLine(join);
        p->drawEllipse(source);
    }
    QPainterPath clip;
    clip.addEllipse(lens);
    p->setClipPath(clip, Qt::IntersectClip);
    p->fillRect(lens, s.pageColor.isValid() ? s.pageColor : QColor(Qt::white));
    if (!s.background.isNull()) p->drawImage(lens, s.background, source);
    p->setClipping(false);
    p->setBrush(Qt::NoBrush);
    p->setPen(strokePen(haloColor(m.color), ring + 2 * haloExtra(ring)));
    p->drawEllipse(lens);
    p->setPen(strokePen(m.color, ring));
    p->drawEllipse(lens);
    p->restore();
}

void Renderer::paintMark(QPainter *p, const Scene &s, const Mark &m, const Options &o)
{
    Q_UNUSED(o);
    if (m.points.isEmpty()) return;
    p->save();
    p->setTransform(markTransform(m), true);
    const bool sketchy = m.style == Style::Sketchy;
    const qreal amp = 1 + m.width * 0.45;
    Sketch::Rng rng(m.seed);
    const QColor halo = haloColor(m.color);

    switch (m.kind) {
    case Kind::Rect:
    case Kind::Ellipse:
    case Kind::Triangle:
    case Kind::Diamond: {
        if (m.kind != Kind::Ellipse && m.kind != Kind::Rect && m.points.size() < 3) break;
        if (sketchy) {
            if (m.fill != Fill::None) {
                Sketch::Rng frng(m.seed * 2654435761u + 7);
                const qreal gap = m.fill == Fill::Solid ? std::max<qreal>(3, m.width * 2.2) : std::max<qreal>(5, m.width * 4);
                QPainterPath hatch;
                for (const QLineF &l : Sketch::hachure(fillPolygon(m), gap, hachureAngle))
                    Sketch::line(hatch, l.p1(), l.p2(), amp * 0.6, frng, false);
                p->setBrush(Qt::NoBrush);
                p->setPen(strokePen(m.fill == Fill::Solid ? m.color : withAlpha(m.color, 0.55), std::max<qreal>(1, m.width * 0.55)));
                p->drawPath(hatch);
            }
            QPainterPath out;
            if (m.kind == Kind::Ellipse) {
                Sketch::ellipse(out, boxRect(m), amp, rng);
            } else {
                QPolygonF corners(m.points);
                if (m.kind == Kind::Rect) {
                    const QRectF r = boxRect(m);
                    corners = QPolygonF({r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()});
                }
                Sketch::polygon(out, corners, amp, rng);
            }
            p->setBrush(Qt::NoBrush);
            p->setPen(strokePen(m.color, std::max<qreal>(1, m.width * 0.8)));
            p->drawPath(out);
        } else {
            const QPainterPath path = outlinePath(m);
            if (m.fill != Fill::None) p->fillPath(path, m.fill == Fill::Solid ? m.color : withAlpha(m.color, 0.3));
            p->setBrush(Qt::NoBrush);
            p->setPen(strokePen(m.color, m.width));
            p->drawPath(path);
        }
        break;
    }
    case Kind::Line:
    case Kind::Arrow: {
        if (m.points.size() < 2) break;
        QPointF w1, w2;
        if (m.kind == Kind::Arrow) arrowHead(m, &w1, &w2, nullptr);
        QPainterPath path;
        if (sketchy) {
            if (arrowCurved(m)) {
                QList<QPointF> pts;
                const QPainterPath shaft = arrowShaft(m);
                for (int i = 0; i <= 12; ++i) pts << shaft.pointAtPercent(i / 12.0);
                Sketch::curve(path, pts, amp, rng);
            } else {
                Sketch::line(path, m.points[0], m.points[1], amp, rng);
            }
            if (m.kind == Kind::Arrow) {
                Sketch::line(path, m.points[1], w1, amp * 0.6, rng);
                Sketch::line(path, m.points[1], w2, amp * 0.6, rng);
            }
        } else {
            path = m.kind == Kind::Arrow ? arrowShaft(m) : QPainterPath(m.points[0]);
            if (m.kind == Kind::Line) path.lineTo(m.points[1]);
            if (m.kind == Kind::Arrow) {
                path.moveTo(w1);
                path.lineTo(m.points[1]);
                path.lineTo(w2);
            }
        }
        p->setBrush(Qt::NoBrush);
        const qreal w = sketchy ? std::max<qreal>(1, m.width * 0.8) : m.width;
        if (s.halos && !sketchy) {
            p->setPen(strokePen(halo, w + 2 * haloExtra(w)));
            p->drawPath(path);
        }
        p->setPen(strokePen(m.color, w));
        p->drawPath(path);
        break;
    }
    case Kind::Pen: {
        const QPainterPath path = Sketch::smoothPath(m.points);
        p->setBrush(Qt::NoBrush);
        if (s.halos) {
            p->setPen(strokePen(halo, m.width + 2 * haloExtra(m.width)));
            p->drawPath(path);
        }
        p->setPen(strokePen(m.color, m.width));
        p->drawPath(path);
        break;
    }
    case Kind::Highlighter: {
        // One path stroked once, so where the stroke crosses itself it isn't darker
        const QPainterPath path = Sketch::smoothPath(m.points);
        p->setBrush(Qt::NoBrush);
        QPen pen(withAlpha(m.color, 0.45), highlighterWidth(m), Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin);
        if (m.points.size() < 3) pen.setCapStyle(Qt::SquareCap);
        p->setPen(pen);
        p->drawPath(path);
        break;
    }
    case Kind::Text: {
        if (m.text.isEmpty()) break;
        const QPainterPath path = textPath(m);
        if (s.halos) {
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(halo, std::max<qreal>(2, m.fontSize * 0.16), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->drawPath(path);
        }
        p->fillPath(path, m.color);
        break;
    }
    case Kind::Step: {
        const qreal r = stepRadius(m);
        const QPointF c = m.points[0];
        p->setPen(QPen(QColor(255, 255, 255), std::max<qreal>(1.5, r * 0.13)));
        p->setBrush(m.color);
        if (isLight(m.color)) p->setPen(QPen(QColor(15, 23, 42, 200), std::max<qreal>(1.5, r * 0.1)));
        p->drawEllipse(c, r, r);
        QFont f(QStringLiteral("Inter"));
        f.setPixelSize(std::max(4, int(std::lround(r * (m.number > 99 ? 0.75 : 1.05)))));
        f.setWeight(QFont::Bold);
        f.setHintingPreference(QFont::PreferNoHinting);
        QPainterPath digits;
        const QString label = QString::number(m.number);
        digits.addText(0, 0, f, label);
        const QRectF b = digits.boundingRect();
        digits.translate(c - b.center());
        p->fillPath(digits, isLight(m.color) ? QColor(15, 23, 42) : QColor(255, 255, 255));
        break;
    }
    case Kind::Blur:
    case Kind::Pixelate: {
        if (s.background.isNull()) {
            // A whiteboard has no picture to hide; show where the area is
            p->fillRect(boxRect(m), QBrush(QColor(100, 116, 139, 90), Qt::BDiagPattern));
            break;
        }
        QRect where;
        const QImage &img = patch(s, m, &where);
        if (img.isNull()) break;
        // Replace, don't blend: in the saved file no trace of the old pixels may stay
        p->setCompositionMode(QPainter::CompositionMode_Source);
        p->drawImage(where.topLeft(), img);
        break;
    }
    case Kind::Magnify:
        paintMagnify(p, s, m);
        break;
    case Kind::Spotlight:
    case Kind::Crop:
        break;
    }
    p->restore();
}
}
