#include "drawcanvas.h"
#include "shapes.h"
#include "sketch.h"

#include <QClipboard>
#include <QCursor>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QInputMethod>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QQuickWindow>
#include <cmath>
#include <functional>

using namespace ZirahDraw;

namespace
{
constexpr qreal handleRadius = 6;
constexpr qreal handleGrab = 10;

bool kindForTool(const QString &tool, Kind *kind)
{
    static const QHash<QString, Kind> map{
        {"rect", Kind::Rect}, {"ellipse", Kind::Ellipse}, {"line", Kind::Line}, {"arrow", Kind::Arrow},
        {"pen", Kind::Pen}, {"highlighter", Kind::Highlighter}, {"text", Kind::Text}, {"step", Kind::Step},
        {"blur", Kind::Blur}, {"pixelate", Kind::Pixelate}, {"spotlight", Kind::Spotlight}, {"magnify", Kind::Magnify},
        {"crop", Kind::Crop}, {"triangle", Kind::Triangle}, {"diamond", Kind::Diamond},
    };
    const auto it = map.constFind(tool);
    if (it == map.constEnd()) return false;
    *kind = *it;
    return true;
}

// Picker sizes (2, 4, 7 screen pixels) to text and badge sizes
qreal textSizeFor(qreal lw) { return std::round(12 + lw * 2.3); }
qreal stepSizeFor(qreal lw) { return std::round(14 + lw * 3.5); }

bool usesColor(Kind k) { return k != Kind::Blur && k != Kind::Pixelate && k != Kind::Spotlight && k != Kind::Crop; }
bool usesStyle(Kind k) { return k == Kind::Rect || k == Kind::Ellipse || k == Kind::Line || k == Kind::Arrow || isPolygonKind(k); }

QString colorGroup(const QString &tool) { return tool == QLatin1String("highlighter") ? tool : QStringLiteral("ink"); }

QPointF snapAngle(QPointF from, QPointF to, qreal stepDeg)
{
    const QPointF d = to - from;
    const qreal len = std::hypot(d.x(), d.y());
    if (len < 1e-6) return to;
    const qreal step = stepDeg * M_PI / 180;
    const qreal a = std::round(std::atan2(d.y(), d.x()) / step) * step;
    return from + len * QPointF(std::cos(a), std::sin(a));
}

qreal dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }
}

DrawCanvas::DrawCanvas(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::AllButtons);
    setAcceptHoverEvents(true);
    setActiveFocusOnTab(true);
    setFlag(ItemIsFocusScope, false);
    setAntialiasing(true);
    m_toolColors.insert(QStringLiteral("highlighter"), QColor(0xFA, 0xCC, 0x15));
    m_caretTimer.setInterval(530);
    connect(&m_caretTimer, &QTimer::timeout, this, [this] { m_caretOn = !m_caretOn; update(); });
    m_ownDoc = new DrawDocument(this);
    setDocument(m_ownDoc);
}

DrawCanvas::~DrawCanvas() = default;

// ---- properties -------------------------------------------------------------------------------

void DrawCanvas::setDocument(DrawDocument *doc)
{
    if (!doc) doc = m_ownDoc;
    if (doc == m_doc) return;
    if (m_doc) disconnect(m_doc, nullptr, this, nullptr);
    finishEditing();
    m_doc = doc;
    m_selected = -1;
    m_renderer.clearCache();
    m_scaledBg = QImage();
    connect(doc, &DrawDocument::changed, this, &DrawCanvas::documentChangedLater);
    connect(doc, &DrawDocument::backgroundChanged, this, [this] {
        m_scaledBg = QImage();
        m_renderer.clearCache();
        updateFit();
        clampView();
        update();
    });
    connect(doc, &DrawDocument::sizeChanged, this, [this] { updateFit(); clampView(); update(); });
    connect(doc, &DrawDocument::pageChanged, this, [this] { update(); });
    connect(doc, &DrawDocument::unitScaleChanged, this, [this] { updateFit(); emit viewChanged(); });
    emit documentChanged();
    emit selectionChanged();
    updateFit();
    update();
}

void DrawCanvas::documentChangedLater()
{
    if (m_selected >= 0 && !m_doc->find(m_selected)) {
        m_selected = -1;
        emit selectionChanged();
    }
    if (m_editing >= 0 && !m_doc->find(m_editing)) {
        m_editing = -1;
        m_caretTimer.stop();
        setFlag(ItemAcceptsInputMethod, false);
        emit editingChanged();
    }
    const QRectF r = selectionRect();
    if (r != m_lastSelectionRect) {
        m_lastSelectionRect = r;
        emit selectionRectChanged();
    }
    update();
}

void DrawCanvas::setTool(const QString &tool)
{
    if (tool == m_tool) return;
    finishEditing();
    if (m_drag == Drag::Create || m_drag == Drag::Move || m_drag == Drag::Resize) m_doc->cancelChange();
    m_drag = Drag::None;
    m_toolColors.insert(colorGroup(m_tool), m_color);
    m_tool = tool;
    const QColor c = m_toolColors.value(colorGroup(tool), m_color);
    if (c != m_color) {
        m_color = c;
        emit colorChanged();
    }
    // Crop shows its frame to adjust while it's the tool; other tools start afresh
    if (tool == QLatin1String("crop")) {
        int crop = -1;
        for (const Mark &m : m_doc->marks())
            if (m.kind == Kind::Crop) crop = m.id;
        select(crop);
    } else if (tool != QLatin1String("select")) {
        clearSelection();
    } else if (m_selected >= 0 && m_doc->find(m_selected) && m_doc->find(m_selected)->kind == Kind::Crop) {
        clearSelection();
    }
    emit toolChanged();
    updateCursor(m_lastItem, Qt::NoModifier);
    update();
}

void DrawCanvas::setColor(const QColor &c)
{
    if (c == m_color) return;
    m_color = c;
    m_toolColors.insert(colorGroup(m_tool), c);
    emit colorChanged();
    if (!m_syncing) applyToSelected([c](Mark &m) { if (usesColor(m.kind)) m.color = c; });
}

void DrawCanvas::setLineWidth(qreal w)
{
    w = std::clamp(w, 0.5, 64.0);
    if (qFuzzyCompare(w, m_lineWidth)) return;
    m_lineWidth = w;
    emit lineWidthChanged();
    if (m_syncing) return;
    const qreal u = unit();
    applyToSelected([w, u](Mark &m) {
        if (m.kind == Kind::Crop || m.kind == Kind::Spotlight) return;
        m.width = w * u;
        if (m.kind == Kind::Text) m.fontSize = textSizeFor(w) * u;
        if (m.kind == Kind::Step) m.fontSize = stepSizeFor(w) * u;
    });
}

void DrawCanvas::setFill(const QString &f)
{
    if (f == m_fill) return;
    m_fill = f;
    emit fillChanged();
    if (!m_syncing) applyToSelected([f](Mark &m) { if (canFill(m.kind)) m.fill = fillFromName(f); });
}

void DrawCanvas::setStyle(const QString &s)
{
    if (s == m_style) return;
    m_style = s;
    emit styleChanged();
    if (!m_syncing) applyToSelected([s](Mark &m) { if (usesStyle(m.kind)) m.style = styleFromName(s); });
}

void DrawCanvas::setShapeDetection(bool on)
{
    if (on == m_shapeDetection) return;
    m_shapeDetection = on;
    emit shapeDetectionChanged();
}

void DrawCanvas::setZoom(qreal z)
{
    if (m_zoom <= 0 || qFuzzyCompare(z, m_zoom)) return;
    zoomAround(z / m_zoom, QPointF(width() / 2, height() / 2));
}

void DrawCanvas::setFit(bool on)
{
    if (on == m_fit && !on) return;
    m_fit = on;
    if (on) updateFit();
    emit viewChanged();
    update();
}

qreal DrawCanvas::zoomPercent() const { return m_zoom * unit() * 100; }

void DrawCanvas::setPadding(qreal p)
{
    if (qFuzzyCompare(p, m_padding)) return;
    m_padding = p;
    updateFit();
    clampView();
    emit viewChanged();
}

void DrawCanvas::setInteractive(bool on)
{
    if (on == m_interactive) return;
    if (!on) {
        finishEditing();
        clearSelection();
    }
    m_interactive = on;
    emit interactiveChanged();
    updateCursor(m_lastItem, Qt::NoModifier);
    update();
}

void DrawCanvas::setAccent(const QColor &c)
{
    if (c == m_accent) return;
    m_accent = c;
    emit lookChanged();
    update();
}

void DrawCanvas::setSquareHandles(bool on)
{
    if (on == m_squareHandles) return;
    m_squareHandles = on;
    emit lookChanged();
    update();
}

void DrawCanvas::setPageShadow(bool on)
{
    if (on == m_pageShadow) return;
    m_pageShadow = on;
    emit lookChanged();
    update();
}

QString DrawCanvas::selectedKind() const
{
    const Mark *m = m_selected >= 0 && m_doc ? m_doc->find(m_selected) : nullptr;
    return m ? kindName(m->kind) : QString();
}

QRectF DrawCanvas::selectionRect() const
{
    const Mark *m = m_selected >= 0 && m_doc ? m_doc->find(m_selected) : nullptr;
    if (!m) return QRectF();
    return docToItem().mapRect(visualBounds(*m));
}

qreal DrawCanvas::unit() const { return m_doc ? m_doc->unitScale() : 1; }

// ---- view -------------------------------------------------------------------------------------

bool DrawCanvas::bounded() const
{
    return m_doc && (m_doc->hasBackground() || !m_doc->pageSize().isEmpty());
}

QRectF DrawCanvas::docBounds() const
{
    if (!m_doc) return QRectF(0, 0, 1, 1);
    if (bounded()) return QRectF(QPointF(0, 0), m_doc->size());
    return Renderer::sceneBounds(m_doc->scene());
}

QTransform DrawCanvas::docToItem() const
{
    return QTransform(m_zoom, 0, 0, m_zoom, m_origin.x(), m_origin.y());
}

QPointF DrawCanvas::mapFromDocument(qreal x, qreal y) const { return toItem(QPointF(x, y)); }
QPointF DrawCanvas::mapToDocument(qreal x, qreal y) const { return toDoc(QPointF(x, y)); }
QRectF DrawCanvas::mapRectFromDocument(const QRectF &r) const { return docToItem().mapRect(r); }

void DrawCanvas::updateFit()
{
    if (!m_fit || width() <= 1 || height() <= 1 || !m_doc) return;
    const QRectF b = docBounds();
    if (b.width() <= 0 || b.height() <= 0) return;
    const qreal aw = std::max<qreal>(1, width() - 2 * m_padding), ah = std::max<qreal>(1, height() - 2 * m_padding);
    qreal z = std::min(aw / b.width(), ah / b.height());
    // A small shot isn't blown up past its own size
    if (bounded()) z = std::min(z, 1 / unit());
    z = std::clamp(z, 0.01, 64.0);
    const QPointF origin = QPointF(width() / 2, height() / 2) - b.center() * z;
    if (qFuzzyCompare(z, m_zoom) && origin == m_origin) return;
    m_zoom = z;
    m_origin = origin;
    emit viewChanged();
    const QRectF r = selectionRect();
    if (r != m_lastSelectionRect) { m_lastSelectionRect = r; emit selectionRectChanged(); }
}

void DrawCanvas::clampView()
{
    if (!bounded() || m_fit) return;
    const QRectF b = docBounds();
    const qreal cw = b.width() * m_zoom, ch = b.height() * m_zoom;
    QPointF o = m_origin;
    if (cw + 2 * m_padding <= width()) o.setX((width() - cw) / 2 - b.x() * m_zoom);
    else o.setX(std::clamp(o.x(), width() - m_padding - b.right() * m_zoom, m_padding - b.x() * m_zoom));
    if (ch + 2 * m_padding <= height()) o.setY((height() - ch) / 2 - b.y() * m_zoom);
    else o.setY(std::clamp(o.y(), height() - m_padding - b.bottom() * m_zoom, m_padding - b.y() * m_zoom));
    m_origin = o;
}

void DrawCanvas::zoomAround(qreal factor, QPointF p)
{
    const qreal nz = std::clamp(m_zoom * factor, 0.02, 32.0);
    if (qFuzzyCompare(nz, m_zoom)) return;
    m_origin = p - (p - m_origin) * (nz / m_zoom);
    m_zoom = nz;
    m_fit = false;
    clampView();
    emit viewChanged();
    m_lastSelectionRect = selectionRect();
    emit selectionRectChanged();
    update();
}

void DrawCanvas::zoomIn() { zoomAround(1.25, QPointF(width() / 2, height() / 2)); }
void DrawCanvas::zoomOut() { zoomAround(1 / 1.25, QPointF(width() / 2, height() / 2)); }
void DrawCanvas::zoomTo(qreal percent) { setZoom(percent / 100 / unit()); }

void DrawCanvas::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() == oldGeometry.size()) return;
    if (m_fit) {
        updateFit();
    } else {
        // Keep the middle of the view where it was
        m_origin += QPointF(newGeometry.width() - oldGeometry.width(), newGeometry.height() - oldGeometry.height()) / 2;
        clampView();
        emit viewChanged();
    }
    m_lastSelectionRect = selectionRect();
    emit selectionRectChanged();
    update();
}

// ---- painting ---------------------------------------------------------------------------------

void DrawCanvas::paint(QPainter *p)
{
    if (!m_doc) return;
    p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform | QPainter::TextAntialiasing);
    const Scene &s = m_doc->scene();
    const bool hasPage = bounded();
    const QRectF page = hasPage ? QRectF(QPointF(0, 0), m_doc->size()) : QRectF();
    const QRectF pageItem = docToItem().mapRect(page);
    const QRectF visible = QRectF(toDoc(QPointF(0, 0)), toDoc(QPointF(width(), height())));

    if (hasPage && m_pageShadow) {
        // A soft shadow under the page, as the design lays the shot on the desk
        p->setPen(Qt::NoPen);
        for (int i = 6; i >= 1; --i) {
            p->setBrush(QColor(15, 23, 42, 7 + (6 - i) * 2));
            p->drawRoundedRect(pageItem.adjusted(-i, -i + 3, i, i + 4), i, i);
        }
    }

    if (!s.background.isNull()) {
        const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
        const qreal scale = m_zoom * dpr;
        if (scale < 0.999) {
            // Scaled once per zoom: drawing the full picture shrunk on every frame is slow without a GPU
            const QSize target(std::max(1, int(std::lround(s.background.width() * scale))),
                               std::max(1, int(std::lround(s.background.height() * scale))));
            if (m_scaledBg.size() != target || m_scaledKey != s.background.cacheKey()) {
                m_scaledBg = s.background.scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                m_scaledKey = s.background.cacheKey();
            }
            m_scaledBg.setDevicePixelRatio(dpr);
            p->drawImage(pageItem.topLeft(), m_scaledBg);
        } else {
            p->save();
            p->translate(m_origin);
            p->scale(m_zoom, m_zoom);
            // Zoomed in, pixels stay crisp squares
            p->setRenderHint(QPainter::SmoothPixmapTransform, scale < 2);
            const QRect part = visible.intersected(page).toAlignedRect() & s.background.rect();
            if (!part.isEmpty()) p->drawImage(QRectF(part), s.background, QRectF(part));
            p->restore();
        }
    } else if (hasPage && s.pageColor.isValid()) {
        p->fillRect(pageItem, s.pageColor);
    }

    p->save();
    p->translate(m_origin);
    p->scale(m_zoom, m_zoom);
    if (hasPage) p->setClipRect(page);     // like the saved file, which ends at the picture's edges
    Renderer::Options o;
    o.drawPage = false;
    o.visible = visible;
    m_renderer.paint(p, s, o);
    if (m_editing >= 0 && m_caretOn) {
        if (const Mark *m = m_doc->find(m_editing)) {
            p->setTransform(markTransform(*m), true);
            const QRectF caret = textCaretRect(*m, m_caret);
            p->fillRect(caret.adjusted(-1 / m_zoom, 0, 1 / m_zoom, 0), Renderer::haloColor(m->color));
            p->fillRect(caret, m->color);
        }
    }
    p->restore();

    // The selection: outline and handles, the same size at any zoom
    const Mark *sel = m_selected >= 0 ? m_doc->find(m_selected) : nullptr;
    if (!sel || m_drag == Drag::Create) return;
    const QTransform t = markTransform(*sel) * docToItem();
    QPen dash(m_accent, 1, Qt::DashLine);
    dash.setCosmetic(true);
    p->setBrush(Qt::NoBrush);
    if (sel->kind == Kind::Step) {
        const qreal r = stepRadius(*sel) * m_zoom + 4;
        p->setPen(dash);
        p->drawEllipse(toItem(sel->points[0]), r, r);
    } else if (sel->kind != Kind::Line && sel->kind != Kind::Arrow && sel->kind != Kind::Crop) {
        p->setPen(dash);
        p->drawPolygon(t.map(QPolygonF(rawBounds(*sel).adjusted(-2 / m_zoom, -2 / m_zoom, 2 / m_zoom, 2 / m_zoom))));
    }
    if (m_editing == sel->id) return;
    const QList<Handle> hs = handles(*sel);
    for (const Handle &h : hs) {
        if (h.type == HandleType::Rotate) {
            const QRectF b = rawBounds(*sel);
            p->setPen(QPen(m_accent, 1.5));
            p->drawLine(t.map(QPointF(b.center().x(), b.top())), h.at);
        }
    }
    for (const Handle &h : hs) {
        const bool small = h.type == HandleType::Mid || h.type == HandleType::Spot;
        const qreal r = small ? handleRadius - 1 : handleRadius;
        p->setPen(QPen(m_accent, 2));
        p->setBrush(h.type == HandleType::Mid || h.type == HandleType::Spot ? m_accent : QColor(Qt::white));
        if (m_squareHandles && h.type != HandleType::Rotate) p->drawRect(QRectF(h.at - QPointF(r - 1, r - 1), QSizeF(2 * r - 2, 2 * r - 2)));
        else p->drawEllipse(h.at, r, r);
    }
}

// ---- hit tests and handles ------------------------------------------------------------------------

bool DrawCanvas::hits(const Mark &m, QPointF doc, qreal tol) const
{
    if (!visualBounds(m).adjusted(-tol, -tol, tol, tol).contains(doc)) return false;
    const QPointF local = markTransform(m).inverted().map(doc);
    auto nearPath = [&](const QPainterPath &path, qreal w) {
        QPainterPathStroker st;
        st.setWidth(w + 2 * tol);
        st.setCapStyle(Qt::RoundCap);
        st.setJoinStyle(Qt::RoundJoin);
        return st.createStroke(path).contains(local);
    };
    switch (m.kind) {
    case Kind::Rect:
    case Kind::Ellipse:
    case Kind::Triangle:
    case Kind::Diamond: {
        QPainterPath path;
        if (m.kind == Kind::Rect) path.addRect(boxRect(m));
        else if (m.kind == Kind::Ellipse) path.addEllipse(boxRect(m));
        else { path.addPolygon(QPolygonF(m.points)); path.closeSubpath(); }
        if (m.fill != Fill::None && path.contains(local)) return true;
        return nearPath(path, m.width);
    }
    case Kind::Line:
    case Kind::Arrow: {
        QPainterPath path(m.points[0]);
        if (arrowCurved(m)) path.quadTo(arrowControl(m), m.points[1]);
        else path.lineTo(m.points[1]);
        return nearPath(path, m.width);
    }
    case Kind::Pen:
        return nearPath(Sketch::smoothPath(m.points), m.width);
    case Kind::Highlighter:
        return nearPath(Sketch::smoothPath(m.points), highlighterWidth(m));
    case Kind::Step:
        return dist(local, m.points[0]) <= stepRadius(m) + tol;
    case Kind::Magnify: {
        QPainterPath lens;
        lens.addEllipse(boxRect(m));
        return lens.contains(local) || (m.points.size() > 2 && dist(local, m.points[2]) < boxRect(m).width() / (2 * m.factor) + tol);
    }
    default:
        return rawBounds(m).adjusted(-tol, -tol, tol, tol).contains(local);
    }
}

int DrawCanvas::hitTest(QPointF doc, bool includeCrop) const
{
    if (!m_doc) return -1;
    const qreal tol = 6 / m_zoom;
    const QList<Mark> &marks = m_doc->marks();
    // Crop first in the crop tool, then the top mark wins
    if (includeCrop)
        for (const Mark &m : marks)
            if (m.kind == Kind::Crop && boxRect(m).contains(doc)) return m.id;
    for (int i = marks.size() - 1; i >= 0; --i) {
        const Mark &m = marks[i];
        if (m.kind == Kind::Crop) continue;
        if (hits(m, doc, tol)) return m.id;
    }
    return -1;
}

QList<DrawCanvas::Handle> DrawCanvas::handles(const Mark &m) const
{
    QList<Handle> out;
    if (m.points.isEmpty()) return out;
    if (m.kind == Kind::Line || m.kind == Kind::Arrow) {
        if (m.points.size() < 2) return out;
        out << Handle{HandleType::Point, 0, toItem(m.points[0])} << Handle{HandleType::Point, 1, toItem(m.points[1])};
        if (m.kind == Kind::Arrow)
            out << Handle{HandleType::Mid, 0, toItem(m.points.size() > 2 ? m.points[2] : (m.points[0] + m.points[1]) / 2)};
        return out;
    }
    if (m.kind == Kind::Step) return out;
    if (m.kind == Kind::Crop && m_tool != QLatin1String("crop") && m_selected != m.id) return out;
    const QTransform t = markTransform(m) * docToItem();
    const QRectF b = rawBounds(m);
    const QList<QPointF> corners{b.topLeft(), b.topRight(), b.bottomRight(), b.bottomLeft()};
    const QList<QPointF> edges{QPointF(b.center().x(), b.top()), QPointF(b.right(), b.center().y()),
                               QPointF(b.center().x(), b.bottom()), QPointF(b.left(), b.center().y())};
    const bool roomy = b.width() * m_zoom > 36 && b.height() * m_zoom > 36;
    for (int i = 0; i < 4; ++i) {
        if (m.kind == Kind::Text && (i == 0 || i == 2)) continue;   // text: its width only
        if (roomy || m.kind == Kind::Text) out << Handle{HandleType::Edge, i, t.map(edges[i])};
    }
    for (int i = 0; i < 4; ++i) out << Handle{HandleType::Corner, i, t.map(corners[i])};
    if (canRotate(m.kind)) out << Handle{HandleType::Rotate, 0, t.map(QPointF(b.center().x(), b.top() - 26 / m_zoom))};
    if (m.kind == Kind::Magnify) out << Handle{HandleType::Spot, 0, toItem(m.points.size() > 2 ? m.points[2] : boxRect(m).center())};
    return out;
}

DrawCanvas::Handle DrawCanvas::handleAt(QPointF item) const
{
    const Mark *m = m_selected >= 0 && m_doc ? m_doc->find(m_selected) : nullptr;
    if (!m || m_editing == m->id) return Handle();
    const QList<Handle> hs = handles(*m);
    // Later handles sit on top (rotate, the magnifier's spot)
    for (int i = hs.size() - 1; i >= 0; --i)
        if (dist(hs[i].at, item) <= handleGrab) return hs[i];
    return Handle();
}

void DrawCanvas::updateCursor(QPointF item, Qt::KeyboardModifiers mods)
{
    Q_UNUSED(mods);
    if (m_drag == Drag::Pan) { setCursor(Qt::ClosedHandCursor); return; }
    if (m_spaceHeld || m_tool == QLatin1String("pan")) { setCursor(Qt::OpenHandCursor); return; }
    if (!m_interactive || !m_doc) { unsetCursor(); return; }
    const QPointF doc = toDoc(item);
    if (m_editing >= 0) {
        if (const Mark *m = m_doc->find(m_editing)) {
            if (rawBounds(*m).contains(markTransform(*m).inverted().map(doc))) { setCursor(Qt::IBeamCursor); return; }
        }
    }
    const Handle h = handleAt(item);
    if (h.type != HandleType::None) {
        if (h.type == HandleType::Rotate || h.type == HandleType::Point || h.type == HandleType::Mid || h.type == HandleType::Spot) {
            setCursor(Qt::PointingHandCursor);
            return;
        }
        // Resize cursors follow the handle's direction from the mark's middle
        const Mark *m = m_doc->find(m_selected);
        const QPointF c = toItem(markTransform(*m).map(pivot(*m)));
        qreal a = std::atan2(h.at.y() - c.y(), h.at.x() - c.x()) * 180 / M_PI;
        a = std::fmod(a + 360 + 22.5, 180);
        static const Qt::CursorShape shapes[] = {Qt::SizeHorCursor, Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor};
        setCursor(shapes[std::clamp(int(a / 45), 0, 3)]);
        return;
    }
    const int hit = hitTest(doc, m_tool == QLatin1String("crop"));
    if (hit >= 0 && (m_tool == QLatin1String("select") || hit == m_selected || m_tool == QLatin1String("crop"))) {
        setCursor(Qt::SizeAllCursor);
        return;
    }
    if (m_tool == QLatin1String("text")) { setCursor(Qt::IBeamCursor); return; }
    if (m_tool == QLatin1String("select")) { unsetCursor(); return; }
    setCursor(Qt::CrossCursor);
}

// ---- selection --------------------------------------------------------------------------------

void DrawCanvas::select(int id)
{
    if (id == m_selected) return;
    m_selected = id;
    emit selectionChanged();
    m_lastSelectionRect = selectionRect();
    emit selectionRectChanged();
    syncFromSelection();
    update();
}

void DrawCanvas::selectMark(int id) { select(m_doc && m_doc->find(id) ? id : -1); }

void DrawCanvas::clearSelection()
{
    if (m_editing >= 0) finishEditing();
    select(-1);
}

// The pickers show the selected mark's look
void DrawCanvas::syncFromSelection()
{
    const Mark *m = m_selected >= 0 && m_doc ? m_doc->find(m_selected) : nullptr;
    if (!m || m->kind == Kind::Crop) return;
    m_syncing = true;
    if (usesColor(m->kind)) setColor(m->color);
    if (m->kind != Kind::Spotlight) setLineWidth(std::round(m->width / unit() * 2) / 2);
    if (canFill(m->kind)) setFill(fillName(m->fill));
    if (usesStyle(m->kind)) setStyle(styleName(m->style));
    m_syncing = false;
}

void DrawCanvas::applyToSelected(const std::function<void(Mark &)> &change)
{
    if (!m_doc || m_selected < 0) return;
    const Mark *found = m_doc->find(m_selected);
    if (!found) return;
    Mark m = *found;
    change(m);
    // While typing, the change joins the text's own undo step
    m_doc->replace(m);
}

void DrawCanvas::undo()
{
    if (!m_doc) return;
    if (m_editing >= 0) finishEditing();
    m_drag = Drag::None;
    m_creating = -1;
    m_doc->undo();
}

void DrawCanvas::redo()
{
    if (!m_doc) return;
    if (m_editing >= 0) finishEditing();
    m_drag = Drag::None;
    m_doc->redo();
}

void DrawCanvas::deleteSelected()
{
    if (!m_doc || m_selected < 0) return;
    if (m_editing >= 0) finishEditing();
    const int id = m_selected;
    select(-1);
    m_doc->remove(id);
}

void DrawCanvas::duplicateSelected()
{
    if (!m_doc || m_selected < 0) return;
    if (m_editing >= 0) finishEditing();
    const qreal d = 16 * unit();
    const int id = m_doc->duplicateMark(m_selected, d, d);
    if (id > 0) select(id);
}

void DrawCanvas::bringToFront() { if (m_doc && m_selected >= 0) m_doc->bringToFront(m_selected); }
void DrawCanvas::sendToBack() { if (m_doc && m_selected >= 0) m_doc->sendToBack(m_selected); }

// ---- creating marks ---------------------------------------------------------------------------------

Mark DrawCanvas::styledMark(Kind kind) const
{
    Mark m;
    m.kind = kind;
    m.color = m_color;
    const qreal u = unit();
    m.width = m_lineWidth * u;
    m.fill = canFill(kind) ? fillFromName(m_fill) : Fill::None;
    m.style = usesStyle(kind) ? styleFromName(m_style) : Style::Normal;
    m.seed = 0;
    if (kind == Kind::Text) m.fontSize = textSizeFor(m_lineWidth) * u;
    if (kind == Kind::Step) m.fontSize = stepSizeFor(m_lineWidth) * u;
    return m;
}

void DrawCanvas::beginCreate(QPointF doc, Qt::KeyboardModifiers mods)
{
    Kind kind;
    if (!kindForTool(m_tool, &kind)) return;
    m_doc->beginChange();
    Mark m = styledMark(kind);
    switch (kind) {
    case Kind::Text:
        m.points = {doc - QPointF(0, QFontMetricsF(textFont(m)).height() / 2)};
        break;
    case Kind::Step:
        m.points = {doc};
        m.number = m_doc->nextStepNumber();
        break;
    case Kind::Pen:
    case Kind::Highlighter:
        m.points = {doc};
        break;
    case Kind::Triangle:
        m.points = {doc, doc, doc};
        break;
    case Kind::Diamond:
        m.points = {doc, doc, doc, doc};
        break;
    default:
        m.points = {doc, doc};
        break;
    }
    m_creating = m_doc->add(m);
    m_selected = m_creating;
    emit selectionChanged();
    m_drag = Drag::Create;
    if (kind == Kind::Text) startEditing(m_creating, 0, true);
    Q_UNUSED(mods);
}

void DrawCanvas::updateCreate(QPointF doc, Qt::KeyboardModifiers mods)
{
    const Mark *found = m_doc->find(m_creating);
    if (!found) return;
    Mark m = *found;
    const bool shift = mods & Qt::ShiftModifier;
    QPointF to = doc;
    if (shift && (isBoxKind(m.kind) || isPolygonKind(m.kind))) {
        // Square and circle
        const QPointF d = doc - m_pressDoc;
        const qreal s = std::max(std::abs(d.x()), std::abs(d.y()));
        to = m_pressDoc + QPointF(d.x() < 0 ? -s : s, d.y() < 0 ? -s : s);
    }
    switch (m.kind) {
    case Kind::Line:
    case Kind::Arrow:
        m.points[1] = shift ? snapAngle(m_pressDoc, doc, 45) : doc;
        break;
    case Kind::Pen:
    case Kind::Highlighter:
        if (m.kind == Kind::Highlighter && shift) {
            m.points = {m_pressDoc, snapAngle(m_pressDoc, doc, 45)};
        } else if (dist(m.points.last(), doc) * m_zoom >= 1.2) {
            m.points << doc;
        }
        break;
    case Kind::Step:
        m.points[0] = doc;
        break;
    case Kind::Text:
        if (std::abs(doc.x() - m_pressDoc.x()) * m_zoom > 10) {
            const qreal left = std::min(doc.x(), m_pressDoc.x()), right = std::max(doc.x(), m_pressDoc.x());
            m.points = {QPointF(left, m.points[0].y()), QPointF(right, m.points[0].y())};
        }
        break;
    case Kind::Triangle: {
        const QRectF r = QRectF(m_pressDoc, to).normalized();
        m.points = {QPointF(r.center().x(), r.top()), r.bottomRight(), r.bottomLeft()};
        break;
    }
    case Kind::Diamond: {
        const QRectF r = QRectF(m_pressDoc, to).normalized();
        m.points = {QPointF(r.center().x(), r.top()), QPointF(r.right(), r.center().y()),
                    QPointF(r.center().x(), r.bottom()), QPointF(r.left(), r.center().y())};
        break;
    }
    default:
        m.points[0] = m_pressDoc;
        m.points[1] = to;
        break;
    }
    m_doc->replace(m);
}

void DrawCanvas::finishCreate()
{
    m_drag = Drag::None;
    const Mark *found = m_doc->find(m_creating);
    const int id = m_creating;
    m_creating = -1;
    if (!found) {
        m_doc->cancelChange();
        return;
    }
    Mark m = *found;
    const qreal u = unit();
    const QRectF box = rawBounds(m);
    const bool tiny = box.width() * m_zoom < 4 && box.height() * m_zoom < 4;
    const bool flat = box.width() * m_zoom < 4 || box.height() * m_zoom < 4;
    switch (m.kind) {
    case Kind::Magnify:
    case Kind::Spotlight:
        if (flat) {
            // A click places one of a useful size
            const QSizeF s = m.kind == Kind::Magnify ? QSizeF(150, 150) * u : QSizeF(260, 140) * u;
            m.points = {m_pressDoc - QPointF(s.width(), s.height()) / 2, m_pressDoc + QPointF(s.width(), s.height()) / 2};
        }
        break;
    case Kind::Rect:
    case Kind::Ellipse:
    case Kind::Blur:
    case Kind::Pixelate:
    case Kind::Crop:
    case Kind::Triangle:
    case Kind::Diamond:
        if (flat) {
            m_doc->cancelChange();
            select(-1);
            return;
        }
        break;
    case Kind::Line:
    case Kind::Arrow:
        if (tiny) {
            m_doc->cancelChange();
            select(-1);
            return;
        }
        break;
    case Kind::Pen: {
        if (m.points.size() > 2) m.points = Shapes::simplify(m.points, 0.35 / m_zoom);
        break;
    }
    case Kind::Highlighter: {
        // A nearly straight swipe comes out straight, like a ruler-drawn highlight
        if (m.points.size() > 2) {
            const QPointF a = m.points.first(), b = m.points.last();
            qreal off = 0;
            const QLineF chord(a, b);
            for (const QPointF &p : m.points) {
                const QPointF d = b - a;
                const qreal len = std::hypot(d.x(), d.y());
                if (len > 0) off = std::max(off, std::abs((p.x() - a.x()) * d.y() - (p.y() - a.y()) * d.x()) / len);
            }
            if (off < highlighterWidth(m) * 0.35 && chord.length() > highlighterWidth(m)) m.points = {a, b};
            else m.points = Shapes::simplify(m.points, 0.35 / m_zoom);
        }
        break;
    }
    case Kind::Text:
        // Still typing: the change stays open until typing ends
        m_doc->replace(m);
        select(id);
        return;
    default:
        break;
    }
    m_doc->replace(m);
    m_doc->commitChange();
    select(id);
    if (m.kind == Kind::Pen && m_shapeDetection) {
        const Shapes::Result r = Shapes::recognize(m.points);
        if (r.recognized) {
            // A step of its own: undo gives the freehand stroke back
            Mark shape = m;
            shape.kind = r.kind;
            shape.points = r.points;
            shape.rotation = r.rotation;
            shape.fill = canFill(r.kind) ? fillFromName(m_fill) : Fill::None;
            shape.style = styleFromName(m_style);
            m_doc->replace(shape);
            emit shapeRecognized(r.name);
            m = shape;
        }
    }
    emit markCreated(id, kindName(m.kind));
    m_lastSelectionRect = selectionRect();
    emit selectionRectChanged();
}

void DrawCanvas::dragHandle(QPointF doc, Qt::KeyboardModifiers mods)
{
    Mark m = m_original;
    const bool shift = mods & Qt::ShiftModifier;
    switch (m_handle.type) {
    case HandleType::Point: {
        const int other = 1 - m_handle.index;
        m.points[m_handle.index] = shift ? snapAngle(m.points[other], doc, 45) : doc;
        break;
    }
    case HandleType::Mid: {
        const QPointF straight = (m.points[0] + m.points[1]) / 2;
        if (dist(doc, straight) * m_zoom < 6) {
            m.points = m.points.mid(0, 2);
        } else {
            if (m.points.size() < 3) m.points << doc;
            else m.points[2] = doc;
        }
        break;
    }
    case HandleType::Spot:
        if (m.points.size() < 3) m.points << doc;
        else m.points[2] = doc;
        break;
    case HandleType::Rotate: {
        const QPointF c = pivot(m_original);
        qreal a = std::atan2(doc.y() - c.y(), doc.x() - c.x()) * 180 / M_PI + 90;
        if (shift) a = std::round(a / 15) * 15;
        a = std::fmod(a + 360, 360);
        if (a > 180) a -= 360;
        m.rotation = std::abs(a) < 0.5 ? 0 : a;
        break;
    }
    case HandleType::Corner:
    case HandleType::Edge: {
        const QTransform t0 = markTransform(m_original);
        const QPointF local = t0.inverted().map(doc);
        const QRectF r0 = rawBounds(m_original);
        if (r0.width() <= 0 && r0.height() <= 0) break;
        // The opposite corner or side stays put
        qreal left = r0.left(), top = r0.top(), right = r0.right(), bottom = r0.bottom();
        QPointF anchor;
        const int i = m_handle.index;
        if (m_handle.type == HandleType::Corner) {
            if (i == 0) { left = local.x(); top = local.y(); anchor = r0.bottomRight(); }
            if (i == 1) { right = local.x(); top = local.y(); anchor = r0.bottomLeft(); }
            if (i == 2) { right = local.x(); bottom = local.y(); anchor = r0.topLeft(); }
            if (i == 3) { left = local.x(); bottom = local.y(); anchor = r0.topRight(); }
            if ((shift || m.kind == Kind::Text) && r0.width() > 0 && r0.height() > 0) {
                // Keep the shape's proportions (text always grows as a whole)
                const qreal s = std::max(std::abs(right - left) / r0.width(), std::abs(bottom - top) / r0.height());
                const qreal w = r0.width() * s, h = r0.height() * s;
                if (i == 0) { left = anchor.x() - w; top = anchor.y() - h; }
                if (i == 1) { right = anchor.x() + w; top = anchor.y() - h; }
                if (i == 2) { right = anchor.x() + w; bottom = anchor.y() + h; }
                if (i == 3) { left = anchor.x() - w; bottom = anchor.y() + h; }
            }
        } else {
            if (i == 0) { top = local.y(); anchor = QPointF(r0.center().x(), r0.bottom()); }
            if (i == 1) { right = local.x(); anchor = QPointF(r0.left(), r0.center().y()); }
            if (i == 2) { bottom = local.y(); anchor = QPointF(r0.center().x(), r0.top()); }
            if (i == 3) { left = local.x(); anchor = QPointF(r0.right(), r0.center().y()); }
        }
        const QRectF r(QPointF(left, top), QPointF(right, bottom));   // may be flipped
        const QRectF n = r.normalized();
        if (isBoxKind(m.kind)) {
            m.points[0] = n.topLeft();
            m.points[1] = n.bottomRight();
        } else if (scalesPoints(m.kind)) {
            const qreal sx = r0.width() > 0 ? r.width() / r0.width() : 1, sy = r0.height() > 0 ? r.height() / r0.height() : 1;
            for (QPointF &p : m.points) p = QPointF(r.left() + (p.x() - r0.left()) * sx, r.top() + (p.y() - r0.top()) * sy);
        } else if (m.kind == Kind::Text) {
            if (m_handle.type == HandleType::Corner) {
                const qreal s = r0.height() > 0 ? n.height() / r0.height() : 1;
                m.fontSize = std::max<qreal>(6, m_original.fontSize * s);
                m.points = {n.topLeft()};
                if (m_original.points.size() > 1) m.points << n.topLeft() + QPointF(textWrapWidth(m_original) * s, 0);
            } else {
                m.points = {QPointF(n.left(), r0.top()), QPointF(n.left() + std::max(n.width(), m.fontSize), r0.top())};
            }
        }
        if (m.rotation != 0) {
            // Turned marks: keep the anchor where it is on screen
            const QPointF before = t0.map(anchor);
            const QPointF after = markTransform(m).map(anchor);
            const QPointF d = before - after;
            for (QPointF &p : m.points) p += d;
        }
        break;
    }
    case HandleType::None:
        break;
    }
    m_doc->replace(m);
}

// ---- text -------------------------------------------------------------------------------------

void DrawCanvas::editText(int id)
{
    const Mark *m = m_doc ? m_doc->find(id) : nullptr;
    if (!m || m->kind != Kind::Text) return;
    startEditing(id, m->text.size(), false);
}

void DrawCanvas::startEditing(int id, int caret, bool continueChange)
{
    if (m_editing >= 0 && m_editing != id) finishEditing();
    if (m_editing == id) {
        setCaret(caret);
        return;
    }
    if (!continueChange) m_doc->beginChange();
    m_editing = id;
    select(id);
    const Mark *m = m_doc->find(id);
    m_caret = std::clamp(caret, 0, int(m ? m->text.size() : 0));
    m_caretOn = true;
    m_caretTimer.start();
    setFlag(ItemAcceptsInputMethod, true);
    forceActiveFocus(Qt::OtherFocusReason);
    QGuiApplication::inputMethod()->update(Qt::ImEnabled | Qt::ImCursorRectangle);
    emit editingChanged();
    update();
}

void DrawCanvas::finishEditing()
{
    if (m_editing < 0 || !m_doc) return;
    const int id = m_editing;
    m_editing = -1;
    m_caretTimer.stop();
    const Mark *m = m_doc->find(id);
    if (m && m->text.trimmed().isEmpty()) {
        m_doc->remove(id);
        if (m_selected == id) select(-1);
    }
    m_doc->commitChange();
    setFlag(ItemAcceptsInputMethod, false);
    QGuiApplication::inputMethod()->update(Qt::ImEnabled);
    if (m_doc->find(id)) emit markCreated(id, QStringLiteral("text"));
    emit editingChanged();
    update();
}

void DrawCanvas::insertText(const QString &s)
{
    const Mark *found = m_doc->find(m_editing);
    if (!found) return;
    Mark m = *found;
    m.text.insert(m_caret, s);
    m_caret += s.size();
    m_caretOn = true;
    m_caretTimer.start();
    m_doc->replace(m);
    QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle | Qt::ImSurroundingText | Qt::ImCursorPosition);
}

void DrawCanvas::setCaret(int pos)
{
    const Mark *m = m_doc->find(m_editing);
    if (!m) return;
    m_caret = std::clamp(pos, 0, int(m->text.size()));
    m_caretOn = true;
    m_caretTimer.start();
    QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle | Qt::ImCursorPosition);
    update();
}

void DrawCanvas::moveCaretLine(int dir)
{
    const Mark *m = m_doc->find(m_editing);
    if (!m) return;
    const QRectF c = textCaretRect(*m, m_caret);
    const QPointF target(c.x(), c.center().y() + dir * c.height());
    const QRectF b = rawBounds(*m);
    if (target.y() < b.top() || target.y() > b.bottom()) {
        setCaret(dir < 0 ? 0 : m->text.size());
        return;
    }
    setCaret(textPositionAt(*m, target));
}

QVariant DrawCanvas::inputMethodQuery(Qt::InputMethodQuery query) const
{
    const Mark *m = m_editing >= 0 && m_doc ? m_doc->find(m_editing) : nullptr;
    switch (query) {
    case Qt::ImEnabled: return m != nullptr;
    case Qt::ImHints: return int(Qt::ImhMultiLine | Qt::ImhNoPredictiveText);
    case Qt::ImCursorRectangle:
        if (m) return (markTransform(*m) * docToItem()).mapRect(textCaretRect(*m, m_caret));
        return QRectF();
    case Qt::ImSurroundingText: return m ? m->text : QString();
    case Qt::ImCursorPosition:
    case Qt::ImAnchorPosition: return m_caret;
    default: return QQuickPaintedItem::inputMethodQuery(query);
    }
}

void DrawCanvas::inputMethodEvent(QInputMethodEvent *e)
{
    if (m_editing < 0) {
        e->ignore();
        return;
    }
    if (e->replacementLength() > 0) {
        const Mark *found = m_doc->find(m_editing);
        if (found) {
            Mark m = *found;
            const int from = std::clamp(m_caret + e->replacementStart(), 0, int(m.text.size()));
            m.text.remove(from, e->replacementLength());
            m_caret = from;
            m_doc->replace(m);
        }
    }
    if (!e->commitString().isEmpty()) insertText(e->commitString());
    e->accept();
}

// ---- pointer ----------------------------------------------------------------------------------

void DrawCanvas::mousePressEvent(QMouseEvent *e)
{
    const QPointF pos = e->position();
    m_pressItem = m_lastItem = pos;
    m_pressDoc = toDoc(pos);
    m_panOnEmpty = false;
    if (!m_doc) {
        e->ignore();
        return;
    }
    if (e->button() == Qt::MiddleButton || (e->button() == Qt::LeftButton && (m_spaceHeld || m_tool == QLatin1String("pan")))) {
        m_drag = Drag::Pan;
        setCursor(Qt::ClosedHandCursor);
        e->accept();
        return;
    }
    if (!m_interactive) {
        e->ignore();
        return;
    }
    forceActiveFocus(Qt::MouseFocusReason);
    e->accept();
    const bool cropTool = m_tool == QLatin1String("crop");

    if (e->button() == Qt::RightButton) {
        if (m_editing >= 0) finishEditing();
        const int hit = hitTest(m_pressDoc, cropTool);
        select(hit);
        emit contextMenuRequested(pos.x(), pos.y(), hit);
        return;
    }
    if (e->button() != Qt::LeftButton) return;

    // A click in the text being typed moves the caret; elsewhere it ends typing
    if (m_editing >= 0) {
        if (const Mark *m = m_doc->find(m_editing)) {
            const QPointF local = markTransform(*m).inverted().map(m_pressDoc);
            const qreal tol = 4 / m_zoom;
            if (rawBounds(*m).adjusted(-tol, -tol, tol, tol).contains(local)) {
                setCaret(textPositionAt(*m, local));
                return;
            }
        }
        finishEditing();
    }

    if (m_selected >= 0) {
        const Handle h = handleAt(pos);
        if (h.type != HandleType::None) {
            m_doc->beginChange();
            m_original = *m_doc->find(m_selected);
            m_handle = h;
            m_drag = Drag::Resize;
            return;
        }
    }

    const int hit = hitTest(m_pressDoc, cropTool);
    const Mark *hitMark = hit >= 0 ? m_doc->find(hit) : nullptr;
    if (m_tool == QLatin1String("text") && hitMark && hitMark->kind == Kind::Text) {
        startEditing(hit, textPositionAt(*hitMark, markTransform(*hitMark).inverted().map(m_pressDoc)), false);
        return;
    }
    // Moving: anything with the select tool, the selected mark with a drawing tool
    // (to adjust what was just drawn), the crop frame with the crop tool
    if (hitMark && (m_tool == QLatin1String("select") || hit == m_selected || (cropTool && hitMark->kind == Kind::Crop))) {
        select(hit);
        m_doc->beginChange();
        m_original = *hitMark;
        m_drag = Drag::Move;
        return;
    }
    if (m_tool == QLatin1String("select")) {
        clearSelection();
        // On an empty spot, drag the view when the picture is larger than it
        const QRectF b = docBounds();
        m_panOnEmpty = b.width() * m_zoom > width() - 2 * m_padding + 1 || b.height() * m_zoom > height() - 2 * m_padding + 1;
        if (m_panOnEmpty) {
            m_drag = Drag::Pan;
            setCursor(Qt::ClosedHandCursor);
        }
        return;
    }
    clearSelection();
    beginCreate(m_pressDoc, e->modifiers());
}

void DrawCanvas::mouseMoveEvent(QMouseEvent *e)
{
    const QPointF pos = e->position();
    const QPointF doc = toDoc(pos);
    switch (m_drag) {
    case Drag::Pan:
        m_origin += pos - m_lastItem;
        m_fit = false;
        clampView();
        emit viewChanged();
        m_lastSelectionRect = selectionRect();
        emit selectionRectChanged();
        update();
        break;
    case Drag::Create:
        updateCreate(doc, e->modifiers());
        break;
    case Drag::Move: {
        // A click that wobbles a pixel doesn't move anything
        if (dist(pos, m_pressItem) < 3 && m_doc->find(m_original.id) && *m_doc->find(m_original.id) == m_original) break;
        QPointF d = doc - m_pressDoc;
        if (e->modifiers() & Qt::ShiftModifier) {
            if (std::abs(d.x()) > std::abs(d.y())) d.setY(0);
            else d.setX(0);
        }
        Mark m = m_original;
        for (QPointF &p : m.points) p += d;
        m_doc->replace(m);
        break;
    }
    case Drag::Resize:
        dragHandle(doc, e->modifiers());
        break;
    case Drag::None:
        break;
    }
    m_lastItem = pos;
    e->accept();
}

void DrawCanvas::mouseReleaseEvent(QMouseEvent *e)
{
    switch (m_drag) {
    case Drag::Create:
        finishCreate();
        break;
    case Drag::Move:
    case Drag::Resize:
        m_drag = Drag::None;
        m_doc->commitChange();
        break;
    default:
        break;
    }
    m_drag = Drag::None;
    updateCursor(e->position(), e->modifiers());
    e->accept();
}

void DrawCanvas::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (!m_interactive || e->button() != Qt::LeftButton || !m_doc) {
        e->ignore();
        return;
    }
    // (the second press came as a press of its own just before this)
    const QPointF doc = toDoc(e->position());
    const int hit = hitTest(doc, false);
    const Mark *m = hit >= 0 ? m_doc->find(hit) : nullptr;
    if (m && m->kind == Kind::Text && m_editing != hit) {
        if (m_drag == Drag::Move || m_drag == Drag::Resize) m_doc->commitChange();
        m_drag = Drag::None;
        startEditing(hit, textPositionAt(*m, markTransform(*m).inverted().map(doc)), false);
    }
    e->accept();
}

void DrawCanvas::hoverMoveEvent(QHoverEvent *e)
{
    m_lastItem = e->position();
    updateCursor(e->position(), e->modifiers());
}

void DrawCanvas::wheelEvent(QWheelEvent *e)
{
    if (!m_doc) {
        e->ignore();
        return;
    }
    if (e->modifiers() & Qt::ControlModifier) {
        const qreal steps = !e->pixelDelta().isNull() ? e->pixelDelta().y() / 60.0 : e->angleDelta().y() / 120.0;
        zoomAround(std::pow(1.2, steps), e->position());
    } else {
        QPointF d = !e->pixelDelta().isNull() ? QPointF(e->pixelDelta()) : QPointF(e->angleDelta()) / 3;
        if (e->modifiers() & Qt::ShiftModifier) d = QPointF(d.y(), d.x());
        const QPointF before = m_origin;
        m_origin += d;
        m_fit = false;
        clampView();
        if (m_origin != before) {
            emit viewChanged();
            m_lastSelectionRect = selectionRect();
            emit selectionRectChanged();
            update();
        }
    }
    e->accept();
}

// ---- keys -------------------------------------------------------------------------------------

bool DrawCanvas::event(QEvent *e)
{
    if (e->type() == QEvent::ShortcutOverride) {
        auto *k = static_cast<QKeyEvent *>(e);
        const Qt::KeyboardModifiers mods = k->modifiers() & ~(Qt::ShiftModifier | Qt::KeypadModifier);
        // Typing goes to the text, not to the window's shortcuts
        if (m_editing >= 0 && (mods == Qt::NoModifier || k->matches(QKeySequence::Paste)
                               || ((mods == Qt::ControlModifier) && (k->key() == Qt::Key_Left || k->key() == Qt::Key_Right
                                                                      || k->key() == Qt::Key_Backspace || k->key() == Qt::Key_Return)))) {
            e->accept();
            return true;
        }
        // Keys that act on the selection win over the window's shortcuts while there is one
        if (m_editing < 0 && m_selected >= 0 && mods == Qt::NoModifier
            && (k->key() == Qt::Key_Delete || k->key() == Qt::Key_Backspace || k->key() == Qt::Key_Escape
                || k->key() == Qt::Key_Left || k->key() == Qt::Key_Right || k->key() == Qt::Key_Up || k->key() == Qt::Key_Down)) {
            e->accept();
            return true;
        }
    }
    return QQuickPaintedItem::event(e);
}

void DrawCanvas::keyPressEvent(QKeyEvent *e)
{
    if (!m_doc) {
        e->ignore();
        return;
    }
    if (m_editing >= 0) {
        const Mark *m = m_doc->find(m_editing);
        if (!m) return;
        const bool ctrl = e->modifiers() & Qt::ControlModifier;
        switch (e->key()) {
        case Qt::Key_Escape:
            finishEditing();
            return;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (ctrl) finishEditing();
            else insertText(QStringLiteral("\n"));
            return;
        case Qt::Key_Backspace:
            if (m_caret > 0) {
                Mark t = *m;
                int from = m_caret - 1;
                if (ctrl) {
                    while (from > 0 && t.text[from].isSpace()) --from;
                    while (from > 0 && !t.text[from - 1].isSpace()) --from;
                }
                t.text.remove(from, m_caret - from);
                m_caret = from;
                m_doc->replace(t);
                setCaret(m_caret);
            }
            return;
        case Qt::Key_Delete:
            if (m_caret < m->text.size()) {
                Mark t = *m;
                t.text.remove(m_caret, 1);
                m_doc->replace(t);
                setCaret(m_caret);
            }
            return;
        case Qt::Key_Left:
        case Qt::Key_Right: {
            const int dir = e->key() == Qt::Key_Left ? -1 : 1;
            int pos = m_caret + dir;
            if (ctrl) {
                while (pos > 0 && pos < m->text.size() && !m->text[pos].isSpace()) pos += dir;
            }
            setCaret(pos);
            return;
        }
        case Qt::Key_Up: moveCaretLine(-1); return;
        case Qt::Key_Down: moveCaretLine(1); return;
        case Qt::Key_Home:
        case Qt::Key_End: {
            for (const TextLine &l : layoutText(*m).lines) {
                if (m_caret >= l.start && m_caret <= l.start + l.text.size()) {
                    QString t = l.text;
                    setCaret(e->key() == Qt::Key_Home ? l.start : l.start + (t.endsWith(' ') ? t.size() - 1 : t.size()));
                    break;
                }
            }
            return;
        }
        default:
            break;
        }
        if (e->matches(QKeySequence::Paste)) {
            QString s = QGuiApplication::clipboard()->text();
            s.remove(QLatin1Char('\r'));
            insertText(s.left(20000));
            return;
        }
        const QString s = e->text();
        if (!s.isEmpty() && !(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) && s.at(0).isPrint()) {
            insertText(s);
            return;
        }
        e->ignore();
        return;
    }

    if (e->key() == Qt::Key_Space && !e->isAutoRepeat() && e->modifiers() == Qt::NoModifier) {
        m_spaceHeld = true;
        updateCursor(m_lastItem, e->modifiers());
        return;
    }
    const bool ctrl = e->modifiers() & Qt::ControlModifier;
    const bool shift = e->modifiers() & Qt::ShiftModifier;
    if (e->matches(QKeySequence::Undo)) { undo(); return; }
    if (e->matches(QKeySequence::Redo) || (ctrl && e->key() == Qt::Key_Y) || (ctrl && shift && e->key() == Qt::Key_Z)) { redo(); return; }
    if (ctrl && e->key() == Qt::Key_D) { duplicateSelected(); return; }
    if (ctrl && (e->key() == Qt::Key_Plus || e->key() == Qt::Key_Equal)) { zoomIn(); return; }
    if (ctrl && e->key() == Qt::Key_Minus) { zoomOut(); return; }
    if (ctrl && e->key() == Qt::Key_0) { setFit(true); return; }
    if (ctrl && e->key() == Qt::Key_1) { zoomTo(100); return; }
    switch (e->key()) {
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        if (m_selected >= 0) { deleteSelected(); return; }
        break;
    case Qt::Key_Escape:
        if (m_drag != Drag::None && m_drag != Drag::Pan) {
            m_doc->cancelChange();
            m_drag = Drag::None;
            m_creating = -1;
            return;
        }
        if (m_selected >= 0) { clearSelection(); return; }
        emit escapePressed();
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (m_selected >= 0 && m_doc->find(m_selected) && m_doc->find(m_selected)->kind == Kind::Text) { editText(m_selected); return; }
        // Enter settles a crop
        if (m_tool == QLatin1String("crop")) { setTool(QStringLiteral("select")); return; }
        break;
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down: {
        if (m_selected < 0) break;
        const qreal step = (shift ? 10 : 1) * unit();
        const QPointF d = e->key() == Qt::Key_Left ? QPointF(-step, 0) : e->key() == Qt::Key_Right ? QPointF(step, 0)
                        : e->key() == Qt::Key_Up ? QPointF(0, -step) : QPointF(0, step);
        applyToSelected([d](Mark &m) { for (QPointF &p : m.points) p += d; });
        m_lastSelectionRect = selectionRect();
        emit selectionRectChanged();
        return;
    }
    default:
        break;
    }
    e->ignore();
}

void DrawCanvas::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat() && m_spaceHeld) {
        m_spaceHeld = false;
        updateCursor(m_lastItem, e->modifiers());
        return;
    }
    e->ignore();
}

void DrawCanvas::focusOutEvent(QFocusEvent *e)
{
    // Leaving for another field ends typing; the window losing focus doesn't
    if (e->reason() != Qt::ActiveWindowFocusReason && e->reason() != Qt::PopupFocusReason) finishEditing();
    m_spaceHeld = false;
    QQuickPaintedItem::focusOutEvent(e);
}
