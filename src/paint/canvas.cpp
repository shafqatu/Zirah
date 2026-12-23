#include "canvas.h"

#include "app.h"
#include "document.h"
#include "shapes.h"

#include <QCursor>
#include <QPainter>
#include <QPainterPathStroker>
#include <QQuickWindow>
#include <QTabletEvent>
#include <QWindow>
#include <algorithm>
#include <cmath>

namespace Paint
{
namespace
{
bool isPaintTool(const QString &t)
{
    return t == QLatin1String("brush") || t == QLatin1String("pencil") || t == QLatin1String("spray") || t == QLatin1String("eraser");
}

QImage checkerTile()
{
    // The design's see-through squares: 8 px, light grey and white
    QImage img(16, 16, QImage::Format_ARGB32_Premultiplied);
    img.fill(QColor(0xFF, 0xFF, 0xFF));
    QPainter p(&img);
    p.fillRect(0, 0, 8, 8, QColor(0xE5, 0xE7, 0xEB));
    p.fillRect(8, 8, 8, 8, QColor(0xE5, 0xE7, 0xEB));
    return img;
}
}

Canvas::Canvas(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setAcceptTouchEvents(true);
    setAntialiasing(true);
    setFillColor(Qt::transparent);
    setFlag(ItemIsFocusScope, false);
    setActiveFocusOnTab(true);

    m_hold.setSingleShot(true);
    m_hold.setInterval(600);
    connect(&m_hold, &QTimer::timeout, this, &Canvas::holdCheck);
    m_ants.setInterval(120);
    connect(&m_ants, &QTimer::timeout, this, [this] {
        m_antsPhase += 1;
        update(selectionRect().toAlignedRect().adjusted(-4, -4, 4, 4));
    });

    PaintApp *app = PaintApp::instance();
    app->setCanvas(this);
    Document *d = app->document();
    connect(d, &Document::pixelsChanged, this, &Canvas::updateDoc);
    connect(d, &Document::sizeChanged, this, &Canvas::docSizeChanged);
    connect(d, &Document::selectionChanged, this, [this] {
        Document *d = doc();
        if (d->hasSelection() && isVisible()) m_ants.start();
        else m_ants.stop();
        emit selectionRectChanged();
        update();
    });
    connect(d, &Document::floatChanged, this, [this] {
        emit selectionRectChanged();
        update();
    });
    updateCursor();
}

Canvas::~Canvas()
{
    if (m_filtered) m_filtered->removeEventFilter(this);
}

Document *Canvas::doc() const { return PaintApp::instance()->document(); }

// ---- view ---------------------------------------------------------------------------------------

QTransform Canvas::view() const
{
    QTransform t;
    t.translate(m_offset.x(), m_offset.y());
    t.scale(m_zoom, m_zoom);
    return t;
}

QRectF Canvas::docToItem(const QRectF &r) const { return QRectF(m_offset + r.topLeft() * m_zoom, r.size() * m_zoom); }

QPointF Canvas::toItem(qreal docX, qreal docY) const { return m_offset + QPointF(docX, docY) * m_zoom; }

QPointF Canvas::toDoc(qreal itemX, qreal itemY) const { return (QPointF(itemX, itemY) - m_offset) / m_zoom; }

QRectF Canvas::pictureRect() const
{
    const QSize s = doc()->size();
    return QRectF(m_offset, QSizeF(s) * m_zoom);
}

QRectF Canvas::selectionRect() const
{
    Document *d = doc();
    if (!d->hasSelection()) return {};
    QRectF r = QRectF(d->selectionBounds());
    if (d->floating()) r = d->floatTransform().mapRect(r);
    return docToItem(r);
}

QPoint Canvas::visibleCentre() const
{
    const QPointF c = toDoc(width() / 2, height() / 2);
    const QSize s = doc()->size();
    return QPoint(std::clamp(int(c.x()), 0, std::max(0, s.width() - 1)), std::clamp(int(c.y()), 0, std::max(0, s.height() - 1)));
}

void Canvas::clampOffset()
{
    const QSizeF pic = QSizeF(doc()->size()) * m_zoom;
    const qreal keep = 48;
    m_offset.setX(std::clamp(m_offset.x(), keep - pic.width(), std::max(keep - pic.width(), width() - keep)));
    m_offset.setY(std::clamp(m_offset.y(), keep - pic.height(), std::max(keep - pic.height(), height() - keep)));
}

void Canvas::setZoom(qreal z, QPointF anchor)
{
    z = std::clamp(z, 0.02, 32.0);
    const QPointF dp = (anchor - m_offset) / m_zoom;
    m_zoom = z;
    m_offset = anchor - dp * m_zoom;
    m_fitted = false;
    clampOffset();
    update();
    emit viewChanged();
    emit selectionRectChanged();
}

void Canvas::zoomAround(qreal factor, QPointF itemPos) { setZoom(m_zoom * factor, itemPos); }

namespace
{
const qreal kSteps[] = {0.05, 0.1, 0.25, 0.33, 0.5, 0.67, 0.8, 1, 1.5, 2, 3, 4, 6, 8, 12, 16, 24, 32};
}

void Canvas::zoomIn()
{
    for (qreal s : kSteps) if (s > m_zoom + 1e-3) { setZoom(s, QPointF(width() / 2, height() / 2)); return; }
}

void Canvas::zoomOut()
{
    for (int i = int(std::size(kSteps)) - 1; i >= 0; --i)
        if (kSteps[i] < m_zoom - 1e-3) { setZoom(kSteps[i], QPointF(width() / 2, height() / 2)); return; }
}

void Canvas::zoomTo(qreal percent) { setZoom(percent / 100.0, QPointF(width() / 2, height() / 2)); }

void Canvas::fit()
{
    const QSize s = doc()->size();
    if (s.isEmpty() || width() < 10 || height() < 10) return;
    const qreal margin = 40;
    qreal z = std::min((width() - 2 * margin) / s.width(), (height() - 2 * margin) / s.height());
    // Small pictures stay at their real size; others in whole percents
    z = z >= 1 ? 1.0 : std::max(0.02, std::floor(z * 100) / 100);
    m_zoom = z;
    m_offset = QPointF(std::round((width() - s.width() * z) / 2), std::round((height() - s.height() * z) / 2));
    m_fitted = true;
    update();
    emit viewChanged();
    emit selectionRectChanged();
}

void Canvas::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (m_fitted) fit();
    else {
        clampOffset();
        emit viewChanged();
    }
}

void Canvas::docSizeChanged()
{
    for (QImage &m : m_mips) m = QImage();
    m_mipDirty = QRect();
    m_crop = QRect();
    emit cropChanged();
    fit();
}

namespace
{
// Halve `src` into `dst` where `rect` (in src pixels) changed: each pixel the
// average of four (premultiplied, so see-through edges stay clean)
void halve(const QImage &src, QImage &dst, const QRect &rect)
{
    const QSize half((src.width() + 1) / 2, (src.height() + 1) / 2);
    if (dst.size() != half) {
        dst = QImage(half, QImage::Format_ARGB32_Premultiplied);
        dst.fill(Qt::transparent);
    }
    const QRect r = QRect(QPoint(rect.left() / 2, rect.top() / 2), QPoint(rect.right() / 2, rect.bottom() / 2)) & dst.rect();
    const int w = src.width(), h = src.height();
    for (int y = r.top(); y <= r.bottom(); ++y) {
        const QRgb *a = reinterpret_cast<const QRgb *>(src.constScanLine(std::min(2 * y, h - 1)));
        const QRgb *b = reinterpret_cast<const QRgb *>(src.constScanLine(std::min(2 * y + 1, h - 1)));
        QRgb *o = reinterpret_cast<QRgb *>(dst.scanLine(y));
        for (int x = r.left(); x <= r.right(); ++x) {
            const int x0 = std::min(2 * x, w - 1), x1 = std::min(2 * x + 1, w - 1);
            const QRgb p[4] = {a[x0], a[x1], b[x0], b[x1]};
            int cr = 2, cg = 2, cb = 2, ca = 2;
            for (QRgb q : p) { cr += qRed(q); cg += qGreen(q); cb += qBlue(q); ca += qAlpha(q); }
            o[x] = qRgba(cr / 4, cg / 4, cb / 4, ca / 4);
        }
    }
}
}

const QImage &Canvas::pictureAt(qreal zoom)
{
    const QImage &full = doc()->composite();
    const int level = zoom <= 0.125 ? 2 : zoom <= 0.25 ? 1 : zoom <= 0.5 ? 0 : -1;
    if (level < 0 || full.width() < 64) return full;
    if (!m_mipDirty.isEmpty() || m_mips[0].isNull()) {
        QRect r = m_mips[0].isNull() ? full.rect() : m_mipDirty;
        const QImage *src = &full;
        for (int i = 0; i < 3; ++i) {
            if (src->width() < 2 || src->height() < 2) break;
            halve(*src, m_mips[i], r);
            r = QRect(QPoint(r.left() / 2, r.top() / 2), QPoint(r.right() / 2, r.bottom() / 2));
            src = &m_mips[i];
        }
        m_mipDirty = QRect();
    }
    return m_mips[level].isNull() ? full : m_mips[level];
}

void Canvas::updateDoc(const QRect &docRect)
{
    m_mipDirty |= docRect;
    update(docToItem(QRectF(docRect)).toAlignedRect().adjusted(-3, -3, 3, 3));
}

void Canvas::setSplit(bool on)
{
    if (m_split == on) return;
    m_split = on;
    update();
    emit splitChanged();
}

void Canvas::setSplitAt(qreal f)
{
    f = std::clamp(f, 0.0, 1.0);
    if (qFuzzyCompare(f, m_splitAt)) return;
    m_splitAt = f;
    update();
    emit splitChanged();
}

void Canvas::setMonoLook(bool on)
{
    if (m_mono == on) return;
    m_mono = on;
    update();
    emit lookChanged();
}

void Canvas::setInkColour(const QColor &c)
{
    if (m_ink == c) return;
    m_ink = c;
    update();
    emit lookChanged();
}

void Canvas::setSquareLook(bool on)
{
    if (m_square == on) return;
    m_square = on;
    update();
    emit lookChanged();
}

void Canvas::setTool(const QString &tool)
{
    if (m_tool == tool) return;
    if (m_transforming) finishTransform(true);
    if (tool != QLatin1String("crop")) cancelCrop();
    m_lasso.clear();
    m_rubber = QRectF();
    m_tool = tool;
    updateCursor();
    update();
    emit toolChanged();
}

bool Canvas::paintsWithBrush() const { return isPaintTool(m_tool) || m_tool == QLatin1String("shapes"); }

qreal Canvas::brushRadiusItem() const
{
    const BrushSettings b = PaintApp::instance()->brushFor(m_tool);
    return std::max(0.5, b.size / 2 * m_zoom);
}

void Canvas::updateCursor()
{
    if (m_action == Action::Pan || m_spaceDown) {
        setCursor(m_action == Action::Pan ? Qt::ClosedHandCursor : Qt::OpenHandCursor);
        return;
    }
    if (m_transforming) { setCursor(Qt::SizeAllCursor); return; }
    if (isPaintTool(m_tool)) {
        // The brush's own outline shows where it paints; a cross when it's tiny
        setCursor(brushRadiusItem() * 2 >= 8 ? Qt::BlankCursor : Qt::CrossCursor);
    } else if (m_tool == QLatin1String("text")) {
        setCursor(Qt::IBeamCursor);
    } else if (m_tool == QLatin1String("move")) {
        setCursor(Qt::SizeAllCursor);
    } else if (m_tool == QLatin1String("adjust") || m_tool == QLatin1String("filters")) {
        setCursor(Qt::ArrowCursor);
    } else {
        setCursor(Qt::CrossCursor);
    }
}

void Canvas::setPointer(QPointF itemPos, bool inside)
{
    const QRectF oldRing = QRectF(m_pointerItem, QSizeF()).adjusted(-1, -1, 1, 1);
    m_pointerItem = itemPos;
    const QPointF dp = toDoc(itemPos.x(), itemPos.y());
    const QPoint p(int(std::floor(dp.x())), int(std::floor(dp.y())));
    const bool changed = p != m_pointerDoc || inside != m_pointerInside;
    m_pointerDoc = p;
    m_pointerInside = inside;
    if (paintsWithBrush()) {
        const qreal r = brushRadiusItem() + 6;
        update(oldRing.adjusted(-r, -r, r, r).toAlignedRect());
        update(QRectF(itemPos, QSizeF()).adjusted(-r, -r, r, r).toAlignedRect());
    }
    if (changed) emit pointerChanged();
}

void Canvas::showPointerAt(qreal docX, qreal docY)
{
    setPointer(toItem(docX + 0.5, docY + 0.5), true);
    m_pointerDoc = QPoint(int(docX), int(docY));
    emit pointerChanged();
    update();
}

void Canvas::pretendTablet()
{
    if (m_tabletSeen) return;
    m_tabletSeen = true;
    emit tabletSeenChanged();
}

// ---- painting the view ----------------------------------------------------------------------------

void Canvas::paint(QPainter *p)
{
    Document *d = doc();
    if (!d || d->size().isEmpty()) return;
    const QRectF pic = pictureRect();
    p->setRenderHint(QPainter::Antialiasing);

    // The picture's shadow: soft below it, or the one-bit theme's hard offset
    if (m_mono) {
        p->fillRect(pic.translated(3, 3), m_ink);
    } else {
        // The design's 0 8px 24px shadow, as stacked see-through layers that
        // thin out towards the edge (no blur needed, and no GPU)
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(15, 23, 42, 4));
        for (int i = 16; i >= 1; --i) {
            const qreal g = i * 1.5 - 6;
            p->drawRoundedRect(pic.translated(0, 8).adjusted(-g, -g, g, g), std::max(0.0, g), std::max(0.0, g));
        }
    }
    // See-through parts show the checks
    static const QImage checks = checkerTile();
    QBrush checkBrush(checks);
    checkBrush.setTransform(QTransform::fromTranslate(pic.left(), pic.top()));
    p->fillRect(pic, checkBrush);

    p->setRenderHint(QPainter::SmoothPixmapTransform, m_zoom < 2);
    const QImage &now = d->composite();
    if (m_split && d->previewing()) {
        const qreal sx = pic.left() + pic.width() * m_splitAt;
        p->save();
        p->setClipRect(QRectF(pic.left(), pic.top(), sx - pic.left(), pic.height()), Qt::IntersectClip);
        p->drawImage(pic, d->compositeBefore());
        p->restore();
        p->save();
        p->setClipRect(QRectF(sx, pic.top(), pic.right() - sx, pic.height()), Qt::IntersectClip);
        p->drawImage(pic, now);
        p->restore();
    } else {
        p->drawImage(pic, pictureAt(m_zoom));
    }
    if (m_mono) {
        p->setPen(QPen(m_ink, 1));
        p->setBrush(Qt::NoBrush);
        p->drawRect(pic.adjusted(-0.5, -0.5, 0.5, 0.5));
    }

    // Loose pixels being moved, turned or resized
    if (d->floating()) {
        p->save();
        p->setWorldTransform(QTransform::fromTranslate(d->floatSource().x(), d->floatSource().y()) * d->floatTransform() * view(), true);
        p->drawImage(QPointF(0, 0), d->floatImage());
        p->restore();
    }

    // Marching ants: around the selection, a rectangle or lasso being drawn
    auto ants = [&](const QPainterPath &path, bool tint) {
        if (path.isEmpty()) return;
        if (tint && !m_mono) p->fillPath(path, QColor(59, 130, 246, 36));
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(Qt::black, 2, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        p->drawPath(path);
        QPen white(Qt::white, 2, Qt::CustomDashLine, Qt::FlatCap, Qt::MiterJoin);
        white.setDashPattern({3.2, 2.4});
        white.setDashOffset(-m_antsPhase * 0.8);
        p->setPen(white);
        p->drawPath(path);
    };
    if (d->hasSelection()) {
        QTransform t = view();
        if (d->floating()) t = d->floatTransform() * view();
        ants(t.map(d->selectionOutline()), !d->floating());
    }
    if (!m_rubber.isNull() && (m_action == Action::RectSelect)) {
        QPainterPath r;
        r.addRect(docToItem(m_rubber.normalized()));
        ants(r, false);
    }
    if (m_action == Action::Lasso && m_lasso.size() > 1) {
        QPainterPath l;
        l.addPolygon(view().map(m_lasso));
        ants(l, false);
    }

    // The crop frame: what goes is dimmed
    const QRectF cropDoc = m_action == Action::Crop ? m_rubber.normalized() : QRectF(m_crop);
    if (!cropDoc.isEmpty()) {
        const QRectF c = docToItem(cropDoc);
        QPainterPath dim;
        dim.addRect(pic);
        dim.addRect(c);
        dim.setFillRule(Qt::OddEvenFill);
        p->fillPath(dim, QColor(0, 0, 0, 115));
        p->setPen(QPen(QColor(255, 255, 255, 110), 1));
        for (int i = 1; i < 3; ++i) {
            p->drawLine(QPointF(c.left() + c.width() * i / 3, c.top()), QPointF(c.left() + c.width() * i / 3, c.bottom()));
            p->drawLine(QPointF(c.left(), c.top() + c.height() * i / 3), QPointF(c.right(), c.top() + c.height() * i / 3));
        }
        p->setPen(QPen(Qt::white, 2));
        p->setBrush(Qt::NoBrush);
        p->drawRect(c);
    }

    // Turn or resize: the frame, its corners and the turning handle
    if (m_transforming && d->floating()) {
        const QPolygonF c = floatCorners();
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(QColor(0, 0, 0, 160), 3));
        p->drawPolygon(c);
        p->setPen(QPen(Qt::white, 1.5));
        p->drawPolygon(c);
        const QPointF top = (c[0] + c[1]) / 2;
        QPointF n = top - (c[0] + c[1] + c[2] + c[3]) / 4;
        const qreal nl = std::hypot(n.x(), n.y());
        n = nl > 0 ? n / nl : QPointF(0, -1);
        const QPointF knob = top + n * 26;
        p->drawLine(top, knob);
        p->setPen(QPen(QColor(15, 23, 42), 1.5));
        p->setBrush(Qt::white);
        p->drawEllipse(knob, 6, 6);
        for (const QPointF &k : c) {
            const QRectF h(k.x() - 5, k.y() - 5, 10, 10);
            if (m_square) p->drawRect(h);
            else p->drawRoundedRect(h, 2, 2);
        }
    }

    // The brush under the pointer, its real size
    if (paintsWithBrush() && m_pointerInside && m_action != Action::Pan && !m_spaceDown && !m_transforming) {
        const qreal r = brushRadiusItem();
        p->setBrush(Qt::NoBrush);
        if (r * 2 >= 8) {
            p->setPen(QPen(Qt::white, 2.5));
            p->drawEllipse(m_pointerItem, r, r);
            p->setPen(QPen(QColor(0, 0, 0, 140), 1.2));
            p->drawEllipse(m_pointerItem, r + 2.5, r + 2.5);
        }
    }
}

// ---- Turn or resize ---------------------------------------------------------------------------------

QTransform Canvas::floatTransform() const
{
    const QPointF c = QRectF(doc()->floatSource()).center();
    QTransform t;
    t.translate(c.x() + m_tOffset.x(), c.y() + m_tOffset.y());
    t.rotate(m_tAngle);
    t.scale(m_tScaleX, m_tScaleY);
    t.translate(-c.x(), -c.y());
    return t;
}

QPolygonF Canvas::floatCorners() const
{
    const QRectF s = QRectF(doc()->floatSource());
    const QTransform t = floatTransform() * view();
    return QPolygonF{t.map(s.topLeft()), t.map(s.topRight()), t.map(s.bottomRight()), t.map(s.bottomLeft())};
}

void Canvas::applyFloat()
{
    doc()->setFloatTransform(floatTransform());
    emit selectionRectChanged();
    update();
}

Canvas::Grip Canvas::gripAt(QPointF pos, int *corner) const
{
    const QPolygonF c = floatCorners();
    for (int i = 0; i < 4; ++i) {
        if (std::hypot(pos.x() - c[i].x(), pos.y() - c[i].y()) < 10) {
            if (corner) *corner = i;
            return Grip::Corner;
        }
    }
    const QPointF top = (c[0] + c[1]) / 2;
    QPointF n = top - (c[0] + c[1] + c[2] + c[3]) / 4;
    const qreal nl = std::hypot(n.x(), n.y());
    n = nl > 0 ? n / nl : QPointF(0, -1);
    const QPointF knob = top + n * 26;
    if (std::hypot(pos.x() - knob.x(), pos.y() - knob.y()) < 11) return Grip::Rotate;
    if (c.containsPoint(pos, Qt::OddEvenFill)) return Grip::Move;
    return Grip::None;
}

void Canvas::startTransform()
{
    Document *d = doc();
    if (m_transforming) return;
    const QString why = d->paintBlocker();
    if (!why.isEmpty()) { emit blocked(why); return; }
    if (!d->lift()) { emit message(tr("There's nothing to turn or resize on this layer.")); return; }
    m_transforming = true;
    m_tOffset = QPointF();
    m_tScaleX = m_tScaleY = 1;
    m_tAngle = 0;
    updateCursor();
    update();
    emit transformingChanged();
}

void Canvas::finishTransform(bool keep)
{
    if (!m_transforming) return;
    doc()->dropFloat(keep, tr("Turn or resize"));
    m_transforming = false;
    m_tOffset = QPointF();
    m_tScaleX = m_tScaleY = 1;
    m_tAngle = 0;
    updateCursor();
    update();
    emit transformingChanged();
    emit selectionRectChanged();
}

// ---- crop ----------------------------------------------------------------------------------------------

void Canvas::applyCrop()
{
    if (m_crop.isEmpty()) return;
    const QRect r = m_crop;
    m_crop = QRect();
    emit cropChanged();
    doc()->crop(r);
    update();
}

void Canvas::cancelCrop()
{
    if (m_crop.isEmpty() && m_action != Action::Crop) return;
    m_crop = QRect();
    if (m_action == Action::Crop) m_action = Action::None;
    emit cropChanged();
    update();
}

// ---- input ---------------------------------------------------------------------------------------------

void Canvas::press(QPointF pos, Qt::MouseButton button, Qt::KeyboardModifiers mods, qreal pressure, bool tablet, bool eraserEnd)
{
    Document *d = doc();
    PaintApp *app = PaintApp::instance();
    forceActiveFocus(Qt::MouseFocusReason);
    emit touched();
    m_button = button;
    m_pressItem = m_lastItem = pos;
    m_pressDoc = toDoc(pos.x(), pos.y());
    const QPointF dp = m_pressDoc;
    const QVariantMap s = app->settings();
    if (button == Qt::MiddleButton || (button == Qt::LeftButton && m_spaceDown)) {
        m_action = Action::Pan;
        updateCursor();
        return;
    }
    if (button != Qt::LeftButton) {
        m_action = Action::None;
        return;
    }
    if (m_transforming) {
        int corner = -1;
        const Grip g = gripAt(pos, &corner);
        if (g == Grip::None) {
            finishTransform(true);
            m_action = Action::None;
            return;
        }
        m_action = Action::Grip;
        m_grip = g;
        m_gripCorner = corner;
        m_gripStartOffset = m_tOffset;
        return;
    }
    const QString tool = eraserEnd ? QStringLiteral("eraser") : m_tool;
    auto blockedHere = [&] {
        const QString why = d->paintBlocker();
        if (why.isEmpty()) return false;
        emit blocked(why);
        m_action = Action::None;
        return true;
    };
    if (isPaintTool(tool)) {
        if (blockedHere()) return;
        if (!d->beginStroke(app->brushFor(tool), app->colour(), tool == QLatin1String("eraser"), dp, pressure, tablet)) return;
        if (tool != QLatin1String("eraser")) app->useColour(app->colour());
        m_action = Action::Paint;
        m_eraserEnd = eraserEnd;
        m_holdAnchor = pos;
        m_holdArmed = (tool == QLatin1String("brush") || tool == QLatin1String("pencil")) && s.value(QStringLiteral("tidy.on")).toBool();
        m_hold.stop();
        return;
    }
    if (tool == QLatin1String("shapes")) {
        if (blockedHere()) return;
        m_action = Action::Shape;
        return;
    }
    if (tool == QLatin1String("fill")) {
        if (blockedHere()) return;
        if (d->fillAt(QPoint(int(std::floor(dp.x())), int(std::floor(dp.y()))), app->colour(), s.value(QStringLiteral("fill.tolerance")).toInt(),
                      s.value(QStringLiteral("fill.opacity")).toInt() / 100.0))
            app->useColour(app->colour());
        return;
    }
    if (tool == QLatin1String("text")) {
        if (blockedHere()) return;
        emit textRequested(dp, pos);
        return;
    }
    if (tool == QLatin1String("picker")) {
        m_action = Action::Picker;
        const QColor c = d->colourAt(QPoint(int(dp.x()), int(dp.y())), s.value(QStringLiteral("picker.all"), true).toBool());
        if (c.isValid() && c.alpha() > 0) emit colourPicked(c);
        return;
    }
    if (tool == QLatin1String("rect")) {
        m_action = Action::RectSelect;
        m_rubber = QRectF(dp, dp);
        return;
    }
    if (tool == QLatin1String("lasso")) {
        m_action = Action::Lasso;
        m_lasso = {dp};
        return;
    }
    if (tool == QLatin1String("wand") || tool == QLatin1String("samecolour")) {
        const QPoint at(int(std::floor(dp.x())), int(std::floor(dp.y())));
        if (!QRect(QPoint(), d->size()).contains(at)) { d->deselect(); return; }
        const bool touching = tool == QLatin1String("wand") && s.value(QStringLiteral("select.touching"), true).toBool();
        const QImage mask = floodMask(d->composite(), at, s.value(QStringLiteral("select.tolerance")).toInt(), touching ? Reach::Spread : Reach::Everywhere);
        d->selectMask(mask, tool == QLatin1String("wand") ? tr("Magic wand") : tr("Same colour"));
        return;
    }
    if (tool == QLatin1String("move")) {
        if (blockedHere()) return;
        if (!d->lift()) { emit message(tr("There's nothing to move on this layer.")); return; }
        m_action = Action::Move;
        m_tOffset = QPointF();
        m_tScaleX = m_tScaleY = 1;
        m_tAngle = 0;
        return;
    }
    if (tool == QLatin1String("crop")) {
        if (m_crop.contains(dp.toPoint())) {
            m_action = Action::CropMove;
            m_cropGrab = dp - QPointF(m_crop.topLeft());
        } else {
            m_action = Action::Crop;
            m_rubber = QRectF(dp, dp);
        }
        return;
    }
    Q_UNUSED(mods);
}

void Canvas::move(QPointF pos, Qt::KeyboardModifiers mods, qreal pressure)
{
    Document *d = doc();
    PaintApp *app = PaintApp::instance();
    setPointer(pos, contains(pos));
    QPointF dp = toDoc(pos.x(), pos.y());
    const bool shift = mods & Qt::ShiftModifier;
    auto squareUp = [&](QPointF from, QPointF to) {
        const QPointF dlt = to - from;
        const qreal side = std::max(std::abs(dlt.x()), std::abs(dlt.y()));
        return from + QPointF(dlt.x() < 0 ? -side : side, dlt.y() < 0 ? -side : side);
    };
    switch (m_action) {
    case Action::Pan:
        m_offset += pos - m_lastItem;
        m_fitted = false;
        clampOffset();
        update();
        emit viewChanged();
        emit selectionRectChanged();
        break;
    case Action::Paint:
        d->strokeTo(dp, pressure);
        if (m_holdArmed && !d->strokeTidied() && std::hypot(pos.x() - m_holdAnchor.x(), pos.y() - m_holdAnchor.y()) > 3) {
            // Moving again: the 0.6 s of holding still starts over
            m_holdAnchor = pos;
            m_hold.start();
        }
        break;
    case Action::Shape: {
        const QVariantMap s = app->settings();
        const ShapeKind kind = shapeKindFromId(s.value(QStringLiteral("shape.kind")).toString());
        QPointF to = dp;
        if (shift) {
            if (kind == ShapeKind::Line || kind == ShapeKind::Arrow) {
                // Level, upright or at 45°
                const QPointF dl = dp - m_pressDoc;
                const qreal a = std::round(std::atan2(dl.y(), dl.x()) / (M_PI / 4)) * (M_PI / 4), len = std::hypot(dl.x(), dl.y());
                to = m_pressDoc + QPointF(std::cos(a), std::sin(a)) * len;
            } else {
                to = squareUp(m_pressDoc, dp);
            }
        }
        d->previewShape(kind, m_pressDoc, to, app->brushFor(QStringLiteral("shapes")), shapeFillFromId(s.value(QStringLiteral("shape.fill")).toString()),
                        app->colour(), app->colour2());
        break;
    }
    case Action::RectSelect:
    case Action::Crop: {
        const QSizeF sz(d->size());
        dp = QPointF(std::clamp(dp.x(), 0.0, sz.width()), std::clamp(dp.y(), 0.0, sz.height()));
        m_rubber.setBottomRight(shift ? squareUp(m_rubber.topLeft(), dp) : dp);
        update();
        if (m_action == Action::Crop) {
            m_crop = m_rubber.normalized().toAlignedRect() & QRect(QPoint(), d->size());
            emit cropChanged();
        }
        break;
    }
    case Action::Lasso:
        if (m_lasso.isEmpty() || std::hypot(dp.x() - m_lasso.last().x(), dp.y() - m_lasso.last().y()) * m_zoom > 2) {
            m_lasso << dp;
            update();
        }
        break;
    case Action::Move:
        m_tOffset += (pos - m_lastItem) / m_zoom;
        applyFloat();
        break;
    case Action::CropMove: {
        QPoint tl = (dp - m_cropGrab).toPoint();
        tl.setX(std::clamp(tl.x(), 0, d->size().width() - m_crop.width()));
        tl.setY(std::clamp(tl.y(), 0, d->size().height() - m_crop.height()));
        m_crop.moveTopLeft(tl);
        update();
        break;
    }
    case Action::Grip: {
        const QPointF c = toItem(QRectF(d->floatSource()).center().x() + m_tOffset.x(), QRectF(d->floatSource()).center().y() + m_tOffset.y());
        if (m_grip == Grip::Move) {
            m_tOffset = m_gripStartOffset + (pos - m_pressItem) / m_zoom;
        } else if (m_grip == Grip::Rotate) {
            qreal a = std::atan2(pos.y() - c.y(), pos.x() - c.x()) * 180 / M_PI + 90;
            if (shift) a = std::round(a / 15) * 15;
            m_tAngle = a;
        } else if (m_grip == Grip::Corner) {
            const QSizeF half = QSizeF(d->floatSource().size()) / 2;
            QTransform unturn;
            unturn.rotate(-m_tAngle);
            const QPointF local = unturn.map(pos - c) / m_zoom;
            m_tScaleX = std::max(0.02, std::abs(local.x()) / std::max(1.0, half.width()));
            m_tScaleY = std::max(0.02, std::abs(local.y()) / std::max(1.0, half.height()));
            if (shift) m_tScaleX = m_tScaleY = std::max(m_tScaleX, m_tScaleY);
        }
        applyFloat();
        break;
    }
    case Action::Picker: {
        const QColor col = d->colourAt(QPoint(int(dp.x()), int(dp.y())), app->settings().value(QStringLiteral("picker.all"), true).toBool());
        if (col.isValid() && col.alpha() > 0) emit colourPicked(col);
        break;
    }
    case Action::None:
        break;
    }
    m_lastItem = pos;
}

void Canvas::release(QPointF pos, Qt::KeyboardModifiers mods)
{
    Q_UNUSED(pos);
    Q_UNUSED(mods);
    Document *d = doc();
    switch (m_action) {
    case Action::Paint:
        m_hold.stop();
        d->endStroke();
        break;
    case Action::Shape:
        d->commitShape();
        PaintApp::instance()->useColour(PaintApp::instance()->colour());
        break;
    case Action::RectSelect: {
        const QRect r = m_rubber.normalized().toAlignedRect();
        m_rubber = QRectF();
        if (r.width() < 2 && r.height() < 2) d->deselect();
        else d->selectRect(r);
        update();
        break;
    }
    case Action::Lasso: {
        const QRectF b = m_lasso.boundingRect();
        if (m_lasso.size() >= 3 && (b.width() >= 2 || b.height() >= 2)) d->selectPolygon(m_lasso);
        else d->deselect();
        m_lasso.clear();
        update();
        break;
    }
    case Action::Move:
        d->dropFloat(true, tr("Move"));
        m_tOffset = QPointF();
        break;
    case Action::Crop:
        m_crop = m_rubber.normalized().toAlignedRect() & QRect(QPoint(), d->size());
        if (m_crop.width() < 2 || m_crop.height() < 2) m_crop = QRect();
        m_rubber = QRectF();
        emit cropChanged();
        update();
        break;
    default:
        break;
    }
    m_action = Action::None;
    m_button = Qt::NoButton;
    updateCursor();
}

void Canvas::holdCheck()
{
    Document *d = doc();
    if (m_action != Action::Paint || !d->strokeActive() || d->strokeTidied()) return;
    const ZirahDraw::Shapes::Result shape = ZirahDraw::Shapes::recognize(d->strokePoints());
    if (!shape.recognized) return;
    PaintApp *app = PaintApp::instance();
    const ShapeFill fill = shapeFillFromId(app->settings().value(QStringLiteral("tidy.fill")).toString());
    if (d->tidyStroke(shape, fill, app->colour2())) emit tidied(shape.name);
}

bool Canvas::drawStroke(const QVariantList &points, bool holdAtEnd)
{
    if (points.size() < 2) return false;
    auto at = [&](int i) {
        const QPointF dp = points[i].toPointF();
        return toItem(dp.x(), dp.y());
    };
    press(at(0), Qt::LeftButton, Qt::NoModifier, 1, false, false);
    for (int i = 1; i < points.size(); ++i) move(at(i), Qt::NoModifier, 1);
    if (holdAtEnd) holdCheck();
    const bool tidiedNow = doc()->strokeTidied();
    release(at(points.size() - 1), Qt::NoModifier);
    return tidiedNow;
}

void Canvas::mousePressEvent(QMouseEvent *e)
{
    // A tablet pen the window gives us as a mouse: its pressure isn't known
    press(e->position(), e->button(), e->modifiers(), 1, false, false);
    e->accept();
}

void Canvas::mouseMoveEvent(QMouseEvent *e)
{
    move(e->position(), e->modifiers(), 1);
    e->accept();
}

void Canvas::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != m_button) return;
    release(e->position(), e->modifiers());
    e->accept();
}

void Canvas::mouseDoubleClickEvent(QMouseEvent *e)
{
    // Inside the crop frame: crop
    if (m_tool == QLatin1String("crop") && !m_crop.isEmpty() && e->button() == Qt::LeftButton) {
        const QPointF dp = toDoc(e->position().x(), e->position().y());
        if (m_crop.contains(dp.toPoint())) { applyCrop(); e->accept(); return; }
    }
    if (m_transforming && e->button() == Qt::LeftButton) {
        finishTransform(true);
        e->accept();
        return;
    }
    mousePressEvent(e);
}

void Canvas::hoverMoveEvent(QHoverEvent *e)
{
    setPointer(e->position(), true);
}

void Canvas::hoverLeaveEvent(QHoverEvent *e)
{
    setPointer(e->position(), false);
    update();
}

void Canvas::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) {
        const qreal steps = e->angleDelta().y() / 120.0;
        if (steps != 0) zoomAround(std::pow(1.2, steps), e->position());
    } else {
        QPointF delta = e->pixelDelta().isNull() ? QPointF(e->angleDelta()) / 120.0 * 48 : QPointF(e->pixelDelta());
        if ((e->modifiers() & Qt::ShiftModifier) && delta.x() == 0) delta = QPointF(delta.y(), 0);
        m_offset += delta;
        m_fitted = false;
        clampOffset();
        update();
        emit viewChanged();
        emit selectionRectChanged();
    }
    e->accept();
}

void Canvas::touchEvent(QTouchEvent *e)
{
    const auto &pts = e->points();
    if (pts.size() >= 2) {
        // Two fingers: pinch to zoom, move to pan (a stroke the first finger began stops)
        if (m_action == Action::Paint) {
            doc()->endStroke();
            m_action = Action::None;
        }
        const QPointF a = pts[0].position(), b = pts[1].position();
        const qreal dist = std::max(1.0, std::hypot(a.x() - b.x(), a.y() - b.y()));
        const QPointF mid = (a + b) / 2;
        if (m_pinchStart <= 0 || e->type() == QEvent::TouchBegin) {
            m_pinchStart = dist;
            m_pinchZoom = m_zoom;
            m_pinchCentre = mid;
        } else {
            m_offset += mid - m_pinchCentre;
            m_pinchCentre = mid;
            setZoom(m_pinchZoom * dist / m_pinchStart, mid);
        }
        if (e->type() == QEvent::TouchEnd) m_pinchStart = 0;
        e->accept();
        return;
    }
    m_pinchStart = 0;
    if (pts.isEmpty()) return;
    const QEventPoint &p = pts.first();
    // A finger paints like a mouse; a stylus that reports pressure as a touch keeps it
    const qreal pressure = p.pressure() > 0 && p.pressure() < 1 ? p.pressure() : 1;
    const bool hasPressure = p.device() && p.device()->type() == QInputDevice::DeviceType::Stylus;
    switch (e->type()) {
    case QEvent::TouchBegin: press(p.position(), Qt::LeftButton, e->modifiers(), pressure, hasPressure, false); break;
    case QEvent::TouchUpdate: move(p.position(), e->modifiers(), pressure); break;
    case QEvent::TouchEnd: release(p.position(), e->modifiers()); break;
    case QEvent::TouchCancel:
        if (m_action == Action::Paint) doc()->endStroke();
        m_action = Action::None;
        break;
    default: break;
    }
    e->accept();
}

// The window's Esc (Main.qml's "escape") comes here first: the key itself never reaches the canvas
bool Canvas::dropLasso()
{
    if (m_action != Action::Lasso) return false;
    m_lasso.clear();
    m_action = Action::None;
    update();
    return true;
}

void Canvas::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        m_spaceDown = true;
        updateCursor();
        update();
        e->accept();
        return;
    }
    if (e->key() == Qt::Key_Escape) {
        if (m_transforming) { finishTransform(false); e->accept(); return; }
        if (!m_crop.isEmpty()) { cancelCrop(); e->accept(); return; }
        if (dropLasso()) { e->accept(); return; }
    }
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        if (m_transforming) { finishTransform(true); e->accept(); return; }
        if (!m_crop.isEmpty()) { applyCrop(); e->accept(); return; }
    }
    QQuickPaintedItem::keyPressEvent(e);
}

void Canvas::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        m_spaceDown = false;
        updateCursor();
        update();
        e->accept();
        return;
    }
    QQuickPaintedItem::keyReleaseEvent(e);
}

void Canvas::itemChange(ItemChange change, const ItemChangeData &value)
{
    if (change == ItemSceneChange) {
        if (m_filtered) m_filtered->removeEventFilter(this);
        m_filtered = value.window;
        if (m_filtered) m_filtered->installEventFilter(this);
    }
    if (change == ItemVisibleHasChanged) {
        if (value.boolValue && doc()->hasSelection()) m_ants.start();
        else m_ants.stop();
    }
    QQuickPaintedItem::itemChange(change, value);
    // A screen at another size (125%, say) makes the picture's surface anew, empty
    if (change == ItemDevicePixelRatioHasChanged) update();
}

bool Canvas::eventFilter(QObject *watched, QEvent *e)
{
    if (watched != m_filtered) return false;
    const auto type = e->type();
    if (type != QEvent::TabletPress && type != QEvent::TabletMove && type != QEvent::TabletRelease) return false;
    auto *t = static_cast<QTabletEvent *>(e);
    if (!m_tabletSeen) {
        m_tabletSeen = true;
        emit tabletSeenChanged();
    }
    const QPointF pos = mapFromScene(t->scenePosition());
    const bool eraserEnd = t->pointerType() == QPointingDevice::PointerType::Eraser;
    if (type == QEvent::TabletPress) {
        if (!isVisible() || !contains(pos) || t->button() != Qt::LeftButton) return false;
        // Only painting takes pressure; other tools get the pen as a mouse
        if (!isPaintTool(m_tool) && !eraserEnd) return false;
        m_tabletDown = true;
        press(pos, Qt::LeftButton, t->modifiers(), t->pressure(), true, eraserEnd);
        t->accept();
        return true;
    }
    if (!m_tabletDown) {
        if (type == QEvent::TabletMove) setPointer(pos, contains(pos));
        return false;
    }
    if (type == QEvent::TabletMove) move(pos, t->modifiers(), t->pressure());
    else {
        m_tabletDown = false;
        release(pos, t->modifiers());
    }
    t->accept();
    return true;
}
}
