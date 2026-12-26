#include "canvas.h"
#include "mermaidboard.h"

#include "mark.h"     // Zirah.Draw
#include "parts.h"
#include "shapes.h"   // Zirah.Draw: shape detection
#include "roughpen.h"

#include <QCursor>
#include <QDateTime>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPointingDevice>
#include <QQuickWindow>
#include <QStyleHints>
#include <QTabletEvent>
#include <QTouchEvent>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace Wb
{
namespace
{
constexpr qreal kMinZoom = 0.1, kMaxZoom = 8;

qreal dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }
qreal dot(QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); }

qreal segDist(QPointF p, QPointF a, QPointF b)
{
    const QPointF ab = b - a;
    const qreal l2 = dot(ab, ab);
    if (l2 < 1e-12) return dist(p, a);
    const qreal t = std::clamp(dot(p - a, ab) / l2, 0.0, 1.0);
    return dist(p, a + t * ab);
}

qreal polyDist(QPointF p, const QList<QPointF> &pts, bool closed)
{
    if (pts.isEmpty()) return 1e18;
    if (pts.size() == 1) return dist(p, pts[0]);
    qreal best = 1e18;
    const int n = pts.size();
    for (int i = 0; i + 1 < n; ++i) best = std::min(best, segDist(p, pts[i], pts[i + 1]));
    if (closed) best = std::min(best, segDist(p, pts[n - 1], pts[0]));
    return best;
}

QPointF rotateVec(QPointF v, qreal deg)
{
    const qreal a = deg * M_PI / 180;
    return {v.x() * std::cos(a) - v.y() * std::sin(a), v.x() * std::sin(a) + v.y() * std::cos(a)};
}

QPointF rotateAround(QPointF p, QPointF c, qreal deg) { return c + rotateVec(p - c, deg); }

qreal angleOf(QPointF v) { return std::atan2(v.y(), v.x()) * 180 / M_PI; }

QColor colourOf(const QVariant &v, const QColor &fallback)
{
    const QColor c = QColor::fromString(v.toString());
    return c.isValid() ? c : fallback;
}

// "Smooth my lines": a light moving average, ends kept
QList<QPointF> smoothed(const QList<QPointF> &pts)
{
    if (pts.size() < 5) return pts;
    QList<QPointF> out;
    out << pts.first();
    for (int i = 1; i + 1 < pts.size(); ++i) {
        const int a = std::max(0, i - 2), b = std::min<int>(pts.size() - 1, i + 2);
        QPointF sum;
        for (int k = a; k <= b; ++k) sum += pts[k];
        out << sum / (b - a + 1);
    }
    out << pts.last();
    return out;
}

const QVariantMap &styleDefaults()
{
    static const QVariantMap d{
        {"style", "normal"}, {"rough", "medium"}, {"stroke", "#1E293B"}, {"fillKind", "none"}, {"fill", "#BFDBFE"},
        {"width", "medium"}, {"dash", "solid"}, {"corners", "sharp"}, {"opacity", 100}, {"text", "normal"}, {"size", "m"},
        {"ends", "end"}, {"penColour", "#2563EB"}, {"penWidth", "medium"}, {"hlColour", "#FACC15"}, {"hlWidth", "medium"},
        {"stickyColour", "#FDE68A"}, {"jumps", "off"}, {"path", "straight"}};
    return d;
}
}

qreal Canvas::roughFor(const QString &level) { return level == "little" ? 0.5 : level == "very" ? 1.8 : 1.0; }
qreal Canvas::widthFor(const QString &name) { return name == "thin" ? 1.25 : name == "bold" ? 3.5 : 2.0; }
qreal Canvas::penWidthFor(const QString &name) { return name == "fine" ? 2.0 : name == "bold" ? 6.0 : 3.5; }
qreal Canvas::sizeFor(const QString &name)
{
    return name == "s" ? 18 : name == "l" ? 36 : name == "xl" ? 56 : 24;
}

Canvas::Canvas(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton | Qt::MiddleButton);
    setAcceptHoverEvents(true);
    setAcceptTouchEvents(true);
    setFlag(ItemIsFocusScope, false);
    setActiveFocusOnTab(true);
    setAntialiasing(true);
    setOpaquePainting(true);
    setFillColor(Qt::white);
    m_defaults = styleDefaults();
    setCursor(Qt::ArrowCursor);
}

Canvas::~Canvas()
{
    if (m_filtered) m_filtered->removeEventFilter(this);
}

void Canvas::setBoard(Board *board)
{
    if (m_board == board) return;
    if (m_board) disconnect(m_board, nullptr, this, nullptr);
    m_board = board;
    m_renderer.clear();
    m_sel.clear();
    if (m_board) {
        connect(m_board, &Board::changed, this, &Canvas::boardChangedSlot);
        connect(m_board, &Board::pageChanged, this, &Canvas::pageShown);
        m_shownPage = m_board->page();
        m_pageViews.clear();
        connect(m_board, &Board::loaded, this, [this] {
            m_renderer.clear();
            if (m_editingId && !m_board->find(m_editingId)) {
                m_editingId = 0;
                emit editingChanged();
            }
            pruneSelection();
        });
        connect(m_board, &Board::switched, this, [this] {
            // A different board: its own view, or everything on it (unless following someone).
            // Not on pathChanged: a new board gets its file with its first save,
            // a moment after the first stroke, and the view stays where it is
            m_pageViews.clear();
            m_shownPage = m_board->page();
            if (!m_follow.isEmpty()) {
                fitFollowArea();
                return;
            }
            m_viewSet = false;
            const QVariantMap v = m_board->view();
            if (width() <= 0 || height() <= 0) return;   // (geometryChange sets it)
            if (v.contains("zoom")) {
                setView(QPointF(v.value("x").toDouble(), v.value("y").toDouble()), std::clamp(v.value("zoom").toDouble(), kMinZoom, kMaxZoom));
            } else {
                showEverything();
            }
            m_viewSet = true;
        });
    }
    emit boardChanged();
    emitSelection();
    update();
}

// A different page shown: what was going on on the last one ends, and this
// one comes back as it was last seen here (or all of it, the first time)
void Canvas::pageShown()
{
    if (!m_board || m_board->page() == m_shownPage) return;
    if (m_editingId) cancelEdit();
    if (m_cropId) endCrop();
    m_pageViews.insert(m_shownPage, {m_origin, m_zoom});
    m_shownPage = m_board->page();
    m_hoverShape = 0;
    setSelection({});
    if (!m_follow.isEmpty()) {
        fitFollowArea();   // the leader's view, on the leader's page
    } else if (const auto it = m_pageViews.constFind(m_shownPage); it != m_pageViews.cend()) {
        setView(it->first, it->second);
    } else {
        showEverything();
    }
    update();
}

void Canvas::boardChangedSlot()
{
    pruneSelection();
    emit selectionBoxChanged();
    update();
}

void Canvas::setTool(const QString &tool)
{
    if (m_tool == tool) return;
    if (m_editingId) cancelEdit();
    if (m_cropId) endCrop();
    m_tool = tool;
    if (tool != "pen") m_drawOnPicture = 0;
    m_hoverShape = 0;
    setHint(QString());
    restoreCursor();
    if (tool != "select" && tool != "library" && tool != "picture") setSelection({});
    emit toolChanged();
    update();
}

void Canvas::restoreCursor()
{
    if (m_tool == "hand" || m_space) setCursor(Qt::OpenHandCursor);
    else if (m_tool == "select" || m_tool == "library" || m_tool == "picture") setCursor(Qt::ArrowCursor);
    else if (m_tool == "text") setCursor(Qt::IBeamCursor);
    else setCursor(Qt::CrossCursor);
}

void Canvas::setDetectShapes(bool on) { if (m_detect != on) { m_detect = on; emit optionsChanged(); } }
void Canvas::setPressure(bool on) { if (m_pressure != on) { m_pressure = on; emit optionsChanged(); } }
void Canvas::setSmoothLines(bool on) { if (m_smooth != on) { m_smooth = on; emit optionsChanged(); } }
void Canvas::setGrid(bool on) { if (m_grid != on) { m_grid = on; emit optionsChanged(); update(); } }
void Canvas::setDarkPaper(bool dark)
{
    if (m_look.darkPaper == dark) return;
    m_look.darkPaper = dark;
    setFillColor(Renderer::paperColour(dark));
    emit lookChanged();
    update();
}
void Canvas::setAccent(const QColor &c) { if (m_accent != c) { m_accent = c; emit lookChanged(); update(); } }
void Canvas::setSquareHandles(bool on) { if (m_square != on) { m_square = on; emit lookChanged(); update(); } }
void Canvas::setNormalFont(const QString &f) { if (m_look.normalFont != f && !f.isEmpty()) { m_look.normalFont = f; emit lookChanged(); update(); } }
void Canvas::setHandFont(const QString &f) { if (m_look.handFont != f && !f.isEmpty()) { m_look.handFont = f; emit lookChanged(); update(); } }

void Canvas::setDefaults(const QVariantMap &map)
{
    QVariantMap d = styleDefaults();
    for (auto it = map.begin(); it != map.end(); ++it)
        if (d.contains(it.key())) d.insert(it.key(), it.value());
    if (d == m_defaults) return;
    m_defaults = d;
    emit defaultsChanged();
}

// ---- view ---------------------------------------------------------------------------

QPointF Canvas::boardAt(QPointF p) const { return m_origin + p / m_zoom; }
QPointF Canvas::itemAt(QPointF b) const { return (b - m_origin) * m_zoom; }
QPointF Canvas::toBoard(qreal x, qreal y) const { return boardAt(QPointF(x, y)); }
QPointF Canvas::toItem(qreal bx, qreal by) const { return itemAt(QPointF(bx, by)); }

QRectF Canvas::itemRectOf(int id) const
{
    const Element *e = m_board ? m_board->find(id) : nullptr;
    if (!e) return {};
    const QRectF b = corners(*e).boundingRect();
    return QRectF(itemAt(b.topLeft()), itemAt(b.bottomRight()));
}

void Canvas::setView(QPointF origin, qreal zoom)
{
    m_origin = origin;
    m_zoom = std::clamp(zoom, kMinZoom, kMaxZoom);
    storeView();
    if (!m_fitting && !m_follow.isEmpty()) {
        // Moved by hand (or a command): no longer following
        m_follow = QRectF();
        emit followAreaChanged();
        emit brokeAway();
    }
    emit viewChanged();
    if (m_pointerInside) emit pointerMoved(boardAt(m_pointer).x(), boardAt(m_pointer).y());
    emit selectionBoxChanged();
    if (m_editingId) emit editingChanged();
    update();
}

QRectF Canvas::viewArea() const
{
    return QRectF(m_origin, QSizeF(width(), height()) / m_zoom);
}

void Canvas::setFollowArea(const QRectF &area)
{
    const QRectF a = area.isEmpty() ? QRectF() : area;
    if (a == m_follow) return;
    m_follow = a;
    emit followAreaChanged();
    fitFollowArea();
}

// All of the followed area in view, as big as it fits, its middle in the middle
void Canvas::fitFollowArea()
{
    if (m_follow.isEmpty() || width() <= 0 || height() <= 0) return;
    const qreal z = std::clamp(std::min(width() / m_follow.width(), height() / m_follow.height()), kMinZoom, kMaxZoom);
    m_fitting = true;
    m_viewSet = true;
    setView(m_follow.center() - QPointF(width(), height()) / (2 * z), z);
    m_fitting = false;
}

void Canvas::storeView()
{
    if (m_board) m_board->setView({{"x", m_origin.x()}, {"y", m_origin.y()}, {"zoom", m_zoom}});
}

void Canvas::zoomAt(qreal factor, QPointF itemPos)
{
    const QPointF b = boardAt(itemPos);
    const qreal z = std::clamp(m_zoom * factor, kMinZoom, kMaxZoom);
    setView(b - itemPos / z, z);
}

void Canvas::zoomIn() { zoomAt(1.25, QPointF(width() / 2, height() / 2)); }
void Canvas::zoomOut() { zoomAt(1 / 1.25, QPointF(width() / 2, height() / 2)); }
void Canvas::zoomTo(qreal percent) { zoomAt(percent / 100.0 / m_zoom, QPointF(width() / 2, height() / 2)); }

void Canvas::centreOn(qreal bx, qreal by)
{
    setView(QPointF(bx, by) - QPointF(width(), height()) / (2 * m_zoom), m_zoom);
}

void Canvas::showEverything()
{
    if (!m_board || width() <= 0 || height() <= 0) return;
    const QRectF r = m_board->contentBounds();
    if (r.isNull() || r.isEmpty()) {
        setView(QPointF(-width() / 2, -height() / 3), 1);
        return;
    }
    const qreal margin = 48;
    const qreal z = std::clamp(std::min((width() - 2 * margin) / r.width(), (height() - 2 * margin) / r.height()), kMinZoom, 2.0);
    setView(r.center() - QPointF(width(), height()) / (2 * z), z);
}

void Canvas::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    // (The width can come before the height)
    if (!m_viewSet && newGeometry.width() > 0 && newGeometry.height() > 0 && m_board) {
        m_viewSet = true;
        const QVariantMap v = m_board->view();
        if (v.contains("zoom")) setView(QPointF(v.value("x").toDouble(), v.value("y").toDouble()), v.value("zoom").toDouble());
        else showEverything();
    }
    if (!m_follow.isEmpty() && newGeometry.size() != oldGeometry.size()) fitFollowArea();
    else if (newGeometry.size() != oldGeometry.size()) emit viewChanged();   // a different part of the board in view
    emit selectionBoxChanged();
}

// ---- selection ---------------------------------------------------------------------------

QList<int> Canvas::withGroups(const QList<int> &ids) const
{
    if (!m_board) return {};
    QSet<int> groups, want(ids.begin(), ids.end());
    for (int id : ids)
        if (const Element *e = m_board->find(id); e && e->type == Type::Mermaid)
            for (int o : ownedBy(*m_board, id)) want.insert(o);
    for (int id : QList<int>(want.begin(), want.end()))
        if (const Element *e = m_board->find(id); e && e->group) groups.insert(e->group);
    QList<int> out;
    for (const Element &e : m_board->elements())
        if (want.contains(e.id) || (e.group && groups.contains(e.group) && m_board->onPage(e))) out << e.id;
    return out;
}

void Canvas::setSelection(const QList<int> &ids)
{
    // Only what's on the page shown: a diagram on another page must not bring its frame here
    QList<int> here;
    for (int id : ids) {
        const Element *e = m_board ? m_board->find(id) : nullptr;
        if (!e || m_board->onPage(*e)) here << id;
    }
    QList<int> next = withGroups(here);
    if (next == m_sel) return;
    m_sel = next;
    if (m_cropId && !m_sel.contains(m_cropId)) endCrop();
    emitSelection();
    update();
}

void Canvas::pruneSelection()
{
    if (!m_board) return;
    QList<int> keep;
    for (int id : m_sel)
        if (m_board->find(id)) keep << id;
    // Keep them in board order (bottom to top)
    QList<int> ordered;
    const QSet<int> k(keep.begin(), keep.end());
    for (const Element &e : m_board->elements())
        if (k.contains(e.id) && m_board->onPage(e)) ordered << e.id;
    if (ordered != m_sel) {
        m_sel = ordered;
        if (m_cropId && !m_sel.contains(m_cropId)) m_cropId = 0, emit croppingChanged();
    }
    emitSelection();
}

void Canvas::emitSelection()
{
    emit selectionChanged();
    emit selectionBoxChanged();
}

QVariantList Canvas::selection() const
{
    QVariantList out;
    for (int id : m_sel) out << id;
    return out;
}

QString Canvas::selectionType() const
{
    if (!m_board || m_sel.isEmpty()) return {};
    QString type;
    for (int id : m_sel) {
        const Element *e = m_board->find(id);
        if (!e) continue;
        const QString t = typeName(e->type);
        if (type.isEmpty()) type = t;
        else if (type != t) return QStringLiteral("mixed");
    }
    return type;
}

QString Canvas::selectionLabel() const
{
    if (!m_board || m_sel.isEmpty()) return {};
    if (m_sel.size() == 1) {
        const Element *e = m_board->find(m_sel.first());
        if (e && e->type == Type::Symbol && Parts::isPart(e->symbol)) return Parts::nameOf(*e);
        if (e && e->type == Type::Symbol) return m_board->labelOf(e->id) == typeLabel(e->type) ? tr("Shape") : typeLabel(e->type);
        return e ? typeLabel(e->type) : QString();
    }
    return selectionGrouped() ? tr("Group") : tr("%n things", nullptr, int(m_sel.size()));
}

bool Canvas::selectionLocked() const
{
    if (!m_board || m_sel.isEmpty()) return false;
    for (int id : m_sel)
        if (const Element *e = m_board->find(id); e && !e->locked) return false;
    return true;
}

bool Canvas::selectionGrouped() const
{
    if (!m_board || m_sel.size() < 2) return false;
    int g = -1;
    for (int id : m_sel) {
        const Element *e = m_board->find(id);
        if (!e || !e->group) return false;
        if (g < 0) g = e->group;
        else if (g != e->group) return false;
    }
    return true;
}

QVariantMap Canvas::selectionStyle() const
{
    if (!m_board || m_sel.isEmpty()) return {};
    // The topmost selected element that has a style says what the selection looks like
    const Element *e = nullptr;
    for (int i = m_sel.size() - 1; i >= 0 && !e; --i) {
        const Element *c = m_board->find(m_sel[i]);
        if (c && c->type != Type::Picture && c->type != Type::Frame) e = c;
    }
    if (!e) e = m_board->find(m_sel.last());
    if (!e) return {};
    auto near = [](qreal v, std::initializer_list<std::pair<qreal, const char *>> opts) {
        QString best;
        qreal d = 1e9;
        for (const auto &o : opts)
            if (std::abs(v - o.first) < d) { d = std::abs(v - o.first); best = QString::fromLatin1(o.second); }
        return best;
    };
    QVariantMap s;
    s["type"] = typeName(e->type);
    s["style"] = e->sketchy ? "sketchy" : "normal";
    s["rough"] = near(e->rough, {{0.5, "little"}, {1.0, "medium"}, {1.8, "very"}});
    s["stroke"] = e->stroke.name(QColor::HexRgb).toUpper();
    s["fill"] = e->fill.name(QColor::HexRgb).toUpper();
    s["fillKind"] = e->fillKind == Fill::Solid ? "solid" : e->fillKind == Fill::Hatched ? "hatched" : "none";
    if (isFreehand(e->type)) s["width"] = near(e->width / (e->type == Type::Highlighter ? 5 : 1), {{2, "fine"}, {3.5, "medium"}, {6, "bold"}});
    else s["width"] = near(e->width, {{1.25, "thin"}, {2, "medium"}, {3.5, "bold"}});
    s["dash"] = e->dash == Dash::Dashed ? "dashed" : e->dash == Dash::Dotted ? "dotted" : "solid";
    s["corners"] = e->round ? "round" : "sharp";
    s["opacity"] = int(std::lround(e->opacity * 100));
    s["text"] = e->hand ? "hand" : "normal";
    s["size"] = near(e->fontSize, {{18, "s"}, {24, "m"}, {36, "l"}, {56, "xl"}});
    s["ends"] = e->ends == Ends::None ? "none" : e->ends == Ends::Both ? "both" : "end";
    s["jumps"] = e->jumps ? "on" : "off";
    s["path"] = e->elbow ? "elbow" : e->curved || e->bend != 0 ? "curved" : "straight";
    s["locked"] = e->locked;
    return s;
}

QRectF Canvas::selectionBounds() const
{
    QRectF r;
    if (!m_board) return r;
    for (int id : m_sel)
        if (const Element *e = m_board->find(id)) {
            const QRectF b = isLinear(e->type) ? QPolygonF(linearPath(*e)).boundingRect() : corners(*e).boundingRect();
            r = r.isNull() ? b : r.united(b);
        }
    return r;
}

QRectF Canvas::selectionBox() const
{
    const QRectF b = selectionBounds();
    if (b.isNull()) return {};
    return QRectF(itemAt(b.topLeft()), itemAt(b.bottomRight()));
}

void Canvas::selectIds(const QVariantList &ids)
{
    QList<int> list;
    for (const QVariant &v : ids) list << v.toInt();
    setSelection(list);
}

void Canvas::clearSelection() { setSelection({}); }

void Canvas::selectAll()
{
    if (!m_board) return;
    QList<int> all;
    for (const Element &e : m_board->elements())
        if (!e.locked && m_board->onPage(e)) all << e.id;
    setTool("select");
    setSelection(all);
}

// ---- hit tests ------------------------------------------------------------------------------

bool Canvas::hits(const Element &e, QPointF b, qreal t) const
{
    switch (e.type) {
    case Type::Line:
    case Type::Arrow: return polyDist(b, linearPath(e), false) <= t + e.width / 2;
    case Type::Pen: return polyDist(b, e.points, false) <= t + e.width;
    case Type::Highlighter: return polyDist(b, e.points, false) <= t + e.width / 2;
    case Type::Frame: {
        const QRectF r = e.box;
        const qreal z = std::clamp(m_zoom, 0.25, 4.0);
        const QRectF label(r.left(), r.top() - 30 / z, std::max(120 / z, r.width() * 0.4), 30 / z);
        if (label.contains(b)) return true;
        return polyDist(b, Rough::rectPts(r).toList(), true) <= t;
    }
    default: break;
    }
    // Box types: in the box's own frame
    const QPointF c = e.box.center();
    const QPointF local = e.angle != 0 ? rotateAround(b, c, -e.angle) : b;
    const QRectF r = e.box.adjusted(-t, -t, t, t);
    if (!r.contains(local)) return false;
    if (e.type == Type::Ellipse) {
        const qreal rx = e.box.width() / 2 + t, ry = e.box.height() / 2 + t;
        const QPointF d = local - c;
        return rx > 0 && ry > 0 && (d.x() * d.x()) / (rx * rx) + (d.y() * d.y()) / (ry * ry) <= 1;
    }
    if (e.type == Type::Diamond || e.type == Type::Triangle) {
        const QPolygonF poly = outline(e);
        return poly.containsPoint(local, Qt::OddEvenFill) || polyDist(local, poly.toList(), true) <= t;
    }
    return true;
}

int Canvas::elementAt(QPointF b, bool includeLocked) const
{
    if (!m_board) return 0;
    const QList<Element> &all = m_board->elements();
    const qreal t = tol();
    // Words and shapes first, top to bottom; frames only by their edge or name
    for (int i = all.size() - 1; i >= 0; --i) {
        const Element &e = all[i];
        if (e.locked && !includeLocked) continue;
        if (e.type == Type::Mermaid || !m_board->onPage(e)) continue;
        if (hits(e, b, t)) return e.id;
    }
    // A Mermaid diagram's empty room between its shapes takes the whole diagram (one on this page)
    for (int i = all.size() - 1; i >= 0; --i) {
        const Element &e = all[i];
        if (e.type != Type::Mermaid || (e.locked && !includeLocked) || !m_board->onPage(e)) continue;
        if (e.box.adjusted(-8, -8, 8, 8).contains(b)) return e.id;
    }
    return 0;
}

// The shape an arrow end at `b` joins (the topmost under it), and the spot:
// where on its outline the end was put, not one of a few fixed points, so
// arrows drawn from different places stay apart. Pressed well inside the
// shape, the end leaves it where the line towards `toward` (the other end)
// does. Within a few pixels of a side's middle, or of a spot another line
// already joins, it takes that spot exactly: lines share a spot only when
// they're drawn from it.
Canvas::Target Canvas::bindTarget(QPointF b, int exclude, const QPointF *toward) const
{
    Target t;
    if (!m_board) return t;
    const QList<Element> &all = m_board->elements();
    const qreal reach = 18 / m_zoom;
    for (int i = all.size() - 1; i >= 0; --i) {
        const Element &e = all[i];
        if (e.id == exclude || !canBind(e.type) || !m_board->onPage(e)) continue;
        const QPointF c = e.box.center();
        const QPointF local = e.angle != 0 ? rotateAround(b, c, -e.angle) : b;
        if (!e.box.adjusted(-reach, -reach, reach, reach).contains(local)) continue;
        t.id = e.id;
        // A part's pin near the pointer: that, first
        if (e.type == Type::Symbol && Parts::isPart(e.symbol)) {
            const int k = Parts::pinNear(e, b, 14 / m_zoom);
            if (k >= 0) {
                t.at = Parts::pins(e)[k].at;
                t.point = anchorPoint(e, t.at);
                t.deep = false;
                return t;
            }
        }
        t.deep = outlineDepth(e, b) > 14 / m_zoom;
        QPointF at;
        if (!t.deep || !toward || dist(*toward, b) < 2 / m_zoom || !spotAlong(e, b, *toward, &at)) at = spotNear(e, b);
        const QPointF p = anchorPoint(e, at);
        const bool part = e.type == Type::Symbol && Parts::isPart(e.symbol);
        qreal best = (part ? 16 : 7) / m_zoom;   // a part's pins pull from further
        auto magnet = [&](QPointF m) {
            const qreal d = dist(anchorPoint(e, m), p);
            if (d < best) {
                best = d;
                at = m;
            }
        };
        for (const QPointF &m : anchorsOf(e)) magnet(m);
        for (const Element &o : all) {
            if (o.id == exclude || !isLinear(o.type)) continue;
            if (o.start.id == e.id && o.start.placed()) magnet(o.start.at);
            if (o.end.id == e.id && o.end.placed()) magnet(o.end.at);
        }
        t.at = at;
        t.point = anchorPoint(e, at);
        return t;
    }
    return t;
}

// ---- handles --------------------------------------------------------------------------------

QList<Canvas::Handle> Canvas::handles() const
{
    QList<Handle> out;
    if (!m_board || m_sel.isEmpty() || selectionLocked()) return out;
    for (int id : m_sel)
        if (const Element *e = m_board->find(id); e && e->type == Type::Mermaid) return out;   // moved whole, drawn by its text
    const qreal pad = 6 / m_zoom;
    auto boxHandles = [&](const QRectF &r0, const QTransform &t, bool corner, bool turn) {
        const QRectF r = r0.adjusted(-pad, -pad, pad, pad);
        const QPointF pts[8] = {r.topLeft(), {r.center().x(), r.top()}, r.topRight(), {r.right(), r.center().y()},
                                r.bottomRight(), {r.center().x(), r.bottom()}, r.bottomLeft(), {r.left(), r.center().y()}};
        for (int k = 0; k < 8; ++k) {
            if (corner && k % 2 == 1) continue;
            out << Handle{k, t.map(pts[k])};
        }
        if (turn) out << Handle{8, t.map(QPointF(r.center().x(), r.top() - 22 / m_zoom))};
    };
    if (m_sel.size() == 1) {
        const Element *e = m_board->find(m_sel.first());
        if (!e) return out;
        if (m_cropId == e->id) {
            boxHandles(e->box, Wb::rotation(*e), false, false);
            return out;
        }
        if (isLinear(e->type)) {
            const QList<QPointF> path = linearPath(*e, 24);
            out << Handle{9, e->points.first()} << Handle{10, e->points.last()};
            if (!e->elbow) out << Handle{11, path.size() > 2 ? path[path.size() / 2] : (e->points.first() + e->points.last()) / 2};
            return out;
        }
        if (isBoxType(e->type)) {
            boxHandles(e->box, Wb::rotation(*e), e->type == Type::Text, canRotate(e->type));
            return out;
        }
    }
    boxHandles(selectionBounds(), QTransform(), false, true);
    return out;
}

int Canvas::handleAt(QPointF itemPos) const
{
    int best = -1;
    qreal bestD = 9;
    for (const Handle &h : handles()) {
        const qreal d = dist(itemAt(h.at), itemPos);
        if (d <= bestD) { bestD = d; best = h.kind; }
    }
    return best;
}

// ---- input ------------------------------------------------------------------------------------

void Canvas::mousePressEvent(QMouseEvent *e)
{
    forceActiveFocus(Qt::MouseFocusReason);
    endLost();
    // The button of the gesture in progress pressed again, or no longer held: its release got lost
    if (heldByMouse() && (e->button() == m_button || !(e->buttons() & m_button))) letGo();
    // A tablet pen the window gives us as a mouse: its pressure isn't known
    press(e->position(), e->button(), e->modifiers(), -1, false, false);
    e->accept();
}

void Canvas::mouseMoveEvent(QMouseEvent *e)
{
    endLost();
    if (heldByMouse() && !(e->buttons() & m_button)) letGo();
    move(e->position(), e->modifiers(), -1, false);
    e->accept();
}

void Canvas::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != m_button || m_finger >= 0 || m_tabletDown) return;
    release(e->position(), e->modifiers());
    e->accept();
}

// Comes straight after its own press, before anyone knows whether it's a
// double-click or a click and then a drag: release() decides
void Canvas::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && m_button == Qt::LeftButton && m_drag != Drag::Pan) m_double = true;
}

// On Wayland a press's release doesn't always come: the desktop keeps it when
// it takes the pointer meanwhile (an overview, the lock screen, another
// desktop). The pointer then comes back with no button held.
bool Canvas::heldByMouse() const
{
    return m_drag != Drag::None && m_drag != Drag::Pinch && m_finger < 0 && !m_tabletDown;
}

// The same for a pen or a finger: still noted as down, but nothing came from it lately and the
// mouse is in use. What it did stays, and the mouse works again
void Canvas::endLost()
{
    if ((!m_tabletDown && m_finger < 0) || QDateTime::currentMSecsSinceEpoch() - m_heardAt < 500) return;
    m_tabletDown = false;
    m_finger = -1;
    if (m_drag != Drag::None) letGo();
}

void Canvas::letGo()
{
    m_double = false;
    m_enterOnClick = 0;
    release(m_lastItem, Qt::NoModifier);
}

void Canvas::dropGesture()
{
    if (m_drag == Drag::None) return;
    const bool panned = m_drag == Drag::Pan;
    // Only its own step: words may be open meanwhile (a pinch leaves them be)
    const bool step = m_drag != Drag::Pan && m_drag != Drag::Pinch && m_drag != Drag::Marquee && m_drag != Drag::Draw && m_drag != Drag::Erase;
    if (step && m_board && m_board->changing()) m_board->cancel();
    m_drag = Drag::None;
    m_button = Qt::NoButton;
    m_double = false;
    m_enterOnClick = 0;
    m_activeId = 0;
    m_hoverShape = 0;
    m_snapshot.clear();
    m_stroke.clear();
    m_erasing.clear();
    m_look.faded.clear();
    m_marquee = QRectF();
    setHint(QString());
    if (panned) restoreCursor();
    emit selectionBoxChanged();
    update();
}

void Canvas::mouseUngrabEvent()
{
    if (heldByMouse()) letGo();
}

void Canvas::touchUngrabEvent()
{
    if (m_finger >= 0 || m_drag == Drag::Pinch) dropGesture();
    m_finger = -1;
}

void Canvas::focusOutEvent(QFocusEvent *e)
{
    // Another window has the keyboard now: Space let go there is never heard of here
    if (m_space) {
        m_space = false;
        if (m_drag != Drag::Pan) restoreCursor();
    }
    QQuickPaintedItem::focusOutEvent(e);
}

void Canvas::openAt(QPointF pos)
{
    if (!m_board || m_board->readOnly() || m_tool != "select") return;
    const QPointF b = boardAt(pos);
    const int id = elementAt(b, false);
    if (id) {
        const Element *el = m_board->find(id);
        // A diagram's empty room, or the card of a kind Whiteboard can't draw yet: its text in the editor
        if (el && (el->type == Type::Mermaid || (el->owner && el->key.startsWith(QLatin1String("card"))))) {
            if (const int d = diagramOf(id)) {
                setSelection({d});
                emit diagramEditRequested(d);
            }
            return;
        }
        if (el && (takesLabel(el->type) || el->type == Type::Frame)) {
            setSelection({id});
            editText(id);
        } else if (el && el->type == Type::Picture) {
            setSelection({id});
            startCrop();
        }
        return;
    }
    // Double-click on the empty board: words
    Element t = styled(Type::Text);
    t.box = QRectF(b.x(), b.y() - t.fontSize * 0.6, 20, t.fontSize * 1.25);
    m_board->begin();
    const int nid = m_board->add(t);
    setSelection({nid});
    startEdit(nid, true);
}

void Canvas::hoverMoveEvent(QHoverEvent *e)
{
    // Qt also says where the mouse still is when a picture is drawn: only a move from
    // where the pointer last was counts (the event's old position won't do: Qt 6.12
    // gives it in the window's terms, so on the Mac it always looked like a move)
    if (e->position() != m_pointer) endLost();
    m_pointer = e->position();
    m_pointerInside = true;
    updateHover(e->position());
    const QPointF b = boardAt(m_pointer);
    emit pointerMoved(b.x(), b.y());
}

bool Canvas::event(QEvent *e)
{
    switch (e->type()) {
    case QEvent::HoverLeave:
        m_pointerInside = false;
        emit pointerLeft();
        if ((m_hoverShape || m_hoverPart) && m_drag == Drag::None) { m_hoverShape = m_hoverPart = 0; update(); }
        break;
    case QEvent::NativeGesture: {
        auto *g = static_cast<QNativeGestureEvent *>(e);
        if (g->gestureType() == Qt::ZoomNativeGesture) {
            zoomAt(1 + g->value(), g->position());
            e->accept();
            return true;
        }
        if (g->gestureType() == Qt::PanNativeGesture) {
            setView(m_origin - g->delta() / m_zoom, m_zoom);
            e->accept();
            return true;
        }
        break;
    }
    default: break;
    }
    return QQuickPaintedItem::event(e);
}

void Canvas::updateHover(QPointF pos)
{
    if (!m_board || m_drag != Drag::None) return;
    const QPointF b = boardAt(pos);
    // Lines and arrows: show where they can join
    if (m_tool == "arrow" || m_tool == "line") {
        const Target t = bindTarget(b, 0);
        if (t.id != m_hoverShape || t.at != m_target.at || t.deep != m_target.deep) {
            m_hoverShape = t.id;
            m_target = t;
            update();
        }
        return;
    }
    if (m_tool == "eraser") { update(); return; }
    if (m_tool != "select" && m_tool != "library" && m_tool != "picture") return;
    if (m_space) return;
    const int h = handleAt(pos);
    if (h >= 0) {
        static const Qt::CursorShape shapes[] = {Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor};
        if (h < 8) {
            qreal angle = 0;
            if (m_sel.size() == 1) if (const Element *e = m_board->find(m_sel.first())) angle = e->angle;
            const int k = (int(std::lround(angle / 45.0)) + (h % 4) + 8) % 4;
            setCursor(shapes[k]);
        } else if (h == 8) setCursor(Qt::CrossCursor);
        else setCursor(Qt::PointingHandCursor);
        return;
    }
    const int id = elementAt(b);
    // Over a part: its pins show; on a pin, a wire can be drawn from it
    int part = 0;
    if (const Target t = pinTarget(b); t.id) {
        part = t.id;
        setCursor(Qt::CrossCursor);
    } else {
        const Element *e = id ? m_board->find(id) : nullptr;
        part = e && e->type == Type::Symbol && Parts::isPart(e->symbol) ? id : 0;
        setCursor(id ? Qt::SizeAllCursor : Qt::ArrowCursor);
    }
    if (part != m_hoverPart) {
        m_hoverPart = part;
        update();
    }
}

void Canvas::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) {
        const qreal steps = e->angleDelta().y() != 0 ? e->angleDelta().y() : e->pixelDelta().y() * 2;
        zoomAt(std::pow(1.0015, steps), e->position());
    } else {
        QPointF d = !e->pixelDelta().isNull() ? QPointF(e->pixelDelta()) : QPointF(e->angleDelta()) / 120.0 * 60;
        if ((e->modifiers() & Qt::ShiftModifier) && d.x() == 0) d = QPointF(d.y(), 0);
        setView(m_origin - d / m_zoom, m_zoom);
    }
    e->accept();
}

// One finger is the mouse (an item that takes touches gets no mouse events made
// from them, so it's done here); two move and zoom the board
void Canvas::touchEvent(QTouchEvent *e)
{
    e->accept();
    if (!m_tabletDown) m_heardAt = QDateTime::currentMSecsSinceEpoch();
    if (e->type() == QEvent::TouchCancel) {
        dropGesture();
        m_finger = -1;
        return;
    }
    if (e->type() == QEvent::TouchBegin && (m_finger >= 0 || m_drag == Drag::Pinch)) {
        // The first finger down, with one still noted from before: its end got lost
        dropGesture();
        m_finger = -1;
    }
    if (m_tabletDown) return;   // the hand holding the pen
    const auto &pts = e->points();
    const auto mods = e->modifiers();
    // (A touchpad's finger already moves the pointer)
    if (pts.size() < 2 && m_drag != Drag::Pinch && e->deviceType() != QInputDevice::DeviceType::TouchScreen) {
        e->ignore();
        return;
    }

    // A second finger turns the first one's press into a pinch, unless that's
    // already dragging something: then it's a palm, or a finger in the way
    const bool dragging = m_finger >= 0 && m_drag != Drag::None && m_moved;
    QList<const QEventPoint *> down;
    for (const QEventPoint &p : pts)
        if (p.state() != QEventPoint::State::Released) down << &p;
    if (down.size() >= 2 && !dragging && (m_drag == Drag::Pinch || m_drag == Drag::None || m_finger >= 0)) {
        if (m_drag != Drag::Pinch) dropGesture();
        m_finger = -1;
        m_tapAt = 0;
        const QPointF a = down[0]->position(), b = down[1]->position();
        const QPointF mid = (a + b) / 2;
        const qreal d = std::max(1.0, dist(a, b));
        const QList<int> ids{down[0]->id(), down[1]->id()};
        if (m_drag != Drag::Pinch || ids != m_pinchIds) {
            m_drag = Drag::Pinch;
            m_pinchIds = ids;
            m_pinchDist = d;
            m_pinchMid = mid;
            m_pinchZoom = m_zoom;
            m_pinchOrigin = m_origin;
        }
        const qreal z = std::clamp(m_pinchZoom * d / m_pinchDist, kMinZoom, kMaxZoom);
        const QPointF anchor = m_pinchOrigin + m_pinchMid / m_pinchZoom;   // board point under the first middle
        setView(anchor - mid / z, z);
        return;
    }
    if (m_drag == Drag::Pinch) {
        // One finger left: it does nothing more until it's lifted too
        m_pinchIds.clear();
        if (down.isEmpty()) m_drag = Drag::None;
        return;
    }

    for (const QEventPoint &p : pts) {
        const QPointF pos = p.position();
        if (p.state() == QEventPoint::State::Pressed) {
            if (m_finger >= 0 || m_drag != Drag::None || pts.size() > 1) continue;
            forceActiveFocus(Qt::MouseFocusReason);
            m_finger = p.id();
            press(pos, Qt::LeftButton, mods, -1, false, false);
            const QStyleHints *hints = QGuiApplication::styleHints();
            m_double = m_tapAt && QDateTime::currentMSecsSinceEpoch() - m_tapAt < hints->mouseDoubleClickInterval()
                       && dist(pos, m_tapPos) < std::max(16, hints->touchDoubleTapDistance()) && m_drag != Drag::Pan;
        } else if (p.id() != m_finger) {
            continue;
        } else if (p.state() == QEventPoint::State::Updated) {
            move(pos, mods, -1, false);
        } else if (p.state() == QEventPoint::State::Released) {
            const bool second = m_double;
            release(pos, mods);
            m_finger = -1;
            m_tapAt = second || m_moved ? 0 : QDateTime::currentMSecsSinceEpoch();
            m_tapPos = pos;
        }
    }
}

void Canvas::itemChange(ItemChange change, const ItemChangeData &value)
{
    if (change == ItemSceneChange) {
        if (m_filtered) m_filtered->removeEventFilter(this);
        m_filtered = value.window;
        if (m_filtered) m_filtered->installEventFilter(this);
    }
    QQuickPaintedItem::itemChange(change, value);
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
        const bool drawing = m_tool == "pen" || m_tool == "highlighter" || m_tool == "eraser" || eraserEnd;
        if (!isVisible() || !contains(pos) || !drawing || m_editingId || t->button() != Qt::LeftButton) return false;
        forceActiveFocus(Qt::MouseFocusReason);
        m_tabletDown = true;
        m_heardAt = QDateTime::currentMSecsSinceEpoch();
        press(pos, Qt::LeftButton, t->modifiers(), t->pressure(), true, eraserEnd);
        t->accept();
        return true;
    }
    if (!m_tabletDown) return false;
    m_heardAt = QDateTime::currentMSecsSinceEpoch();
    if (type == QEvent::TabletMove) move(pos, t->modifiers(), t->pressure(), true);
    else {
        m_tabletDown = false;
        release(pos, t->modifiers());
    }
    t->accept();
    return true;
}

void Canvas::keyPressEvent(QKeyEvent *e)
{
    if (!m_board || m_editingId) {
        QQuickPaintedItem::keyPressEvent(e);
        return;
    }
    const auto mods = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
    const bool ctrl = mods & Qt::ControlModifier, shift = mods & Qt::ShiftModifier;
    const int key = e->key();
    if (key == Qt::Key_Space && !e->isAutoRepeat() && !ctrl) {
        m_space = true;
        setCursor(Qt::OpenHandCursor);
        return;
    }
    if (ctrl) {
        switch (key) {
        case Qt::Key_Z: shift ? redo() : undo(); return;
        case Qt::Key_Y: redo(); return;
        case Qt::Key_A: selectAll(); return;
        case Qt::Key_D: duplicate(); return;
        case Qt::Key_C: if (shift) copyAsPicture(); else copy(); return;
        case Qt::Key_X: cut(); return;
        case Qt::Key_V: if (shift) pasteMermaid(); else paste(); return;
        case Qt::Key_G: shift ? ungroup() : group(); return;
        case Qt::Key_L: if (shift) { toggleLock(); return; } break;
        case Qt::Key_BracketRight: shift ? bringToFront() : bringForward(); return;
        case Qt::Key_BracketLeft: shift ? sendToBack() : sendBackward(); return;
        // (With Shift held, most keyboards send { and } instead)
        case Qt::Key_BraceRight: bringToFront(); return;
        case Qt::Key_BraceLeft: sendToBack(); return;
        case Qt::Key_Equal:
        case Qt::Key_Plus: zoomIn(); return;
        case Qt::Key_Minus: zoomOut(); return;
        case Qt::Key_0: zoomTo(100); return;
        // Turning a quarter (back, with Shift); quick add
        case Qt::Key_R: if (!m_sel.isEmpty()) { rotateSelection(shift ? -90 : 90); return; } break;
        case Qt::Key_K: {
            const QPointF at = m_pointerInside ? m_pointer : QPointF(width() / 2, height() / 2);
            emit quickAddRequested(at.x(), at.y());
            return;
        }
        default: break;
        }
        QQuickPaintedItem::keyPressEvent(e);
        return;
    }
    switch (key) {
    case Qt::Key_Delete:
    case Qt::Key_Backspace: deleteSelected(); return;
    case Qt::Key_Escape:
        if (m_drag != Drag::None) dropGesture();
        else if (m_cropId) endCrop();
        else if (m_tool != "select") setTool("select");
        else clearSelection();
        return;
    case Qt::Key_Tab:
        if (m_sel.size() == 1) { addMindIdea(false); return; }
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (m_cropId) { endCrop(); return; }
        if (m_sel.size() == 1) {
            const int id = m_sel.first();
            if (m_board->find(id) && (m_board->find(id)->parent || !m_board->children(id).isEmpty())) addMindIdea(true);
            else editText(id);
            return;
        }
        break;
    case Qt::Key_F2: editText(); return;
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down: {
        if (m_sel.isEmpty() || selectionLocked()) break;
        const qreal step = shift ? 10 : 1;
        const QPointF d = key == Qt::Key_Left ? QPointF(-step, 0) : key == Qt::Key_Right ? QPointF(step, 0)
                        : key == Qt::Key_Up ? QPointF(0, -step) : QPointF(0, step);
        m_snapshot.clear();
        for (int id : movingSet()) if (const Element *el = m_board->find(id)) m_snapshot << *el;
        m_board->begin();
        applyMove(d);
        rememberMoves(*m_board, movingSet());
        m_board->commit();
        return;
    }
    case Qt::Key_Exclam:
    case Qt::Key_1:
        if (shift) { showEverything(); return; }
        break;
    default: break;
    }
    // Flipping (Shift+H, Shift+V), the Shapes library (S), quick add (/)
    if (!m_sel.isEmpty() && mods == Qt::ShiftModifier && (key == Qt::Key_H || key == Qt::Key_V)) {
        flipSelection(key == Qt::Key_H);
        return;
    }
    if (mods == Qt::NoModifier && key == Qt::Key_S) {
        emit shapesRequested();
        return;
    }
    if (key == Qt::Key_Slash && (mods == Qt::NoModifier || mods == Qt::ShiftModifier)) {
        const QPointF at = m_pointerInside ? m_pointer : QPointF(width() / 2, height() / 2);
        emit quickAddRequested(at.x(), at.y());
        return;
    }
    if (mods == Qt::NoModifier || mods == Qt::ShiftModifier) {
        static const QHash<int, QString> tools = {
            {Qt::Key_V, "select"}, {Qt::Key_H, "hand"}, {Qt::Key_P, "pen"}, {Qt::Key_E, "eraser"}, {Qt::Key_L, "line"},
            {Qt::Key_A, "arrow"}, {Qt::Key_R, "rect"}, {Qt::Key_O, "ellipse"}, {Qt::Key_D, "diamond"}, {Qt::Key_T, "text"},
            {Qt::Key_N, "sticky"}, {Qt::Key_F, "frame"}};
        if (mods == Qt::NoModifier && tools.contains(key)) {
            setTool(tools.value(key));
            return;
        }
        if (mods == Qt::NoModifier && key == Qt::Key_M) {
            emit mermaidMenuRequested();
            return;
        }
    }
    QQuickPaintedItem::keyPressEvent(e);
}

void Canvas::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        m_space = false;
        restoreCursor();
        return;
    }
    QQuickPaintedItem::keyReleaseEvent(e);
}

// ---- gestures ------------------------------------------------------------------------------

QList<int> Canvas::movingSet() const
{
    if (!m_board) return {};
    QList<int> out;
    QSet<int> seen;
    auto addId = [&](int id) {
        if (seen.contains(id)) return;
        const Element *e = m_board->find(id);
        if (!e || e->locked) return;
        seen.insert(id);
        out << id;
    };
    for (int id : m_sel) {
        addId(id);
        const Element *e = m_board->find(id);
        if (!e) continue;
        if (e->type == Type::Frame)
            for (int c : m_board->frameContents(id)) addId(c);
        for (int c : m_board->descendants(id)) addId(c);
    }
    return out;
}

Element Canvas::styled(Type type) const
{
    const QVariantMap &d = m_defaults;
    Element e;
    e.type = type;
    e.sketchy = d.value("style").toString() != "normal";
    e.rough = roughFor(d.value("rough").toString());
    e.stroke = colourOf(d.value("stroke"), e.stroke);
    e.fill = colourOf(d.value("fill"), e.fill);
    const QString fk = d.value("fillKind").toString();
    e.fillKind = fk == "solid" ? Fill::Solid : fk == "hatched" ? Fill::Hatched : Fill::None;
    e.width = widthFor(d.value("width").toString());
    const QString dash = d.value("dash").toString();
    e.dash = dash == "dashed" ? Dash::Dashed : dash == "dotted" ? Dash::Dotted : Dash::Solid;
    e.round = d.value("corners").toString() == "round";
    e.opacity = std::clamp(d.value("opacity").toDouble() / 100.0, 0.05, 1.0);
    e.hand = d.value("text").toString() != "normal";
    e.fontSize = sizeFor(d.value("size").toString());
    const QString ends = d.value("ends").toString();
    e.ends = ends == "none" ? Ends::None : ends == "both" ? Ends::Both : Ends::End;
    e.jumps = isLinear(type) && d.value("jumps").toString() == "on";
    e.curved = isLinear(type) && d.value("path").toString() == "curved";
    e.elbow = isLinear(type) && d.value("path").toString() == "elbow";
    switch (type) {
    case Type::Pen:
        e.stroke = colourOf(d.value("penColour"), QColor(0x25, 0x63, 0xEB));
        e.width = penWidthFor(d.value("penWidth").toString());
        e.opacity = 1;
        break;
    case Type::Highlighter:
        e.stroke = colourOf(d.value("hlColour"), QColor(0xFA, 0xCC, 0x15));
        e.width = penWidthFor(d.value("hlWidth").toString()) * 5;
        e.opacity = 1;
        break;
    case Type::Sticky:
        e.fill = colourOf(d.value("stickyColour"), QColor(0xFD, 0xE6, 0x8A));
        e.fillKind = Fill::Solid;
        e.stroke = e.fill.lightnessF() > 0.97 || e.fill.lightnessF() < 0.1 ? colourOf(d.value("stroke"), Qt::black)
                                                                            : QColor(0x3F, 0x2D, 0x00);
        if (Renderer::ink(e.fill, false).lightnessF() < 0.5) e.stroke = Qt::white;
        e.hand = true;
        e.fontSize = 24;
        e.opacity = 1;
        break;
    case Type::Frame:
        e.sketchy = false;
        e.fillKind = Fill::None;
        e.opacity = 1;
        break;
    case Type::Picture:
        e.opacity = 1;
        break;
    case Type::Text:
        e.fillKind = Fill::None;
        break;
    default: break;
    }
    return e;
}

bool Canvas::onItem(QPointF pos) const
{
    return handleAt(pos) >= 0 || elementAt(boardAt(pos), false) || (diagramId() && !m_diagramTab.isNull() && m_diagramTab.contains(pos));
}

void Canvas::press(QPointF pos, Qt::MouseButton button, Qt::KeyboardModifiers mods, qreal pressure, bool tablet, bool eraserEnd)
{
    if (!m_board || m_drag != Drag::None) return;
    m_double = false;
    m_pressItem = m_lastItem = pos;
    m_pressBoard = m_lastBoard = boardAt(pos);
    m_button = button;
    m_moved = false;
    m_activeId = 0;
    m_eraserEnd = eraserEnd;
    const QPointF b = m_pressBoard;

    // Someone else's board, to look at only: every press pans
    const bool viewOnly = m_board->readOnly();
    if (viewOnly && button == Qt::RightButton) return;
    const bool hand = m_space || m_tool == "hand" || viewOnly;
    // Most touchpads send the middle button when pressed near the middle of their
    // lower edge, and nothing on them says so. A press there on an item is still
    // meant for the item; on the empty board the middle button moves the board.
    if (button == Qt::MiddleButton && !hand && m_tool == "select" && onItem(pos)) button = Qt::LeftButton;
    if (button == Qt::MiddleButton || (button == Qt::LeftButton && hand)) {
        m_drag = Drag::Pan;
        m_snapshot.clear();
        m_startBounds = QRectF(m_origin, QSizeF());
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (button == Qt::RightButton) {
        const int id = elementAt(b);
        if (id && !m_sel.contains(id)) setSelection({id});
        if (!id && m_tool == "select") setSelection({});
        emit contextMenuRequested(pos.x(), pos.y(), !m_sel.isEmpty());
        m_button = Qt::NoButton;
        return;
    }
    if (button != Qt::LeftButton) return;

    if (eraserEnd || m_tool == "eraser") {
        m_drag = Drag::Erase;
        m_erasing.clear();
        eraseAlong(b, b);
        return;
    }
    if (m_tool == "pen" || m_tool == "highlighter") {
        m_drag = Drag::Draw;
        m_stroke = {b};
        m_strokePressure = {pressure < 0 ? 0.5 : pressure};
        m_strokeHasPressure = tablet && pressure >= 0 && m_pressure && m_tool == "pen";
        update();
        return;
    }
    // A part's pin, with the select tool: a wire starts from it
    if (m_tool == "select" && !m_cropId && handleAt(pos) < 0 && !(mods & (Qt::ShiftModifier | Qt::ControlModifier | Qt::MetaModifier))) {
        const Target t = pinTarget(b);
        if (t.id) {
            Element e = styled(Type::Line);
            e.elbow = true;
            e.points = {t.point, t.point};
            e.start = Bind{t.id, t.at};
            m_startDeep = false;
            m_board->begin();
            m_activeId = m_board->add(e);
            m_drag = Drag::CreateLinear;
            m_hoverPart = 0;
            return;
        }
    }
    if (m_tool == "line" || m_tool == "arrow") {
        Element e = styled(m_tool == "arrow" ? Type::Arrow : Type::Line);
        const Target t = bindTarget(b, 0);
        const QPointF start = t.id ? t.point : b;
        e.points = {start, start};
        if (t.id) e.start = Bind{t.id, t.at};
        m_startDeep = t.id && t.deep;
        m_board->begin();
        m_activeId = m_board->add(e);
        m_drag = Drag::CreateLinear;
        return;
    }
    static const QHash<QString, Type> boxTools = {{"rect", Type::Rect}, {"ellipse", Type::Ellipse}, {"diamond", Type::Diamond},
                                                  {"triangle", Type::Triangle}, {"frame", Type::Frame}};
    if (boxTools.contains(m_tool)) {
        Element e = styled(boxTools.value(m_tool));
        e.box = QRectF(b, QSizeF(0, 0));
        int index = -1;
        if (e.type == Type::Frame) {
            const QList<int> slides = m_board->slides();
            int order = 0;
            for (int id : slides) order = std::max(order, m_board->find(id)->order);
            e.order = order + 1;
            e.name = tr("Frame %1").arg(slides.size() + 1);
            index = 0;
            while (index < m_board->count() && m_board->elements()[index].type == Type::Frame) ++index;
        }
        m_board->begin();
        m_activeId = m_board->add(e, index);
        m_drag = Drag::Create;
        return;
    }
    if (m_tool == "text" || m_tool == "sticky") {
        const int id = elementAt(b, false);
        const Element *hit = id ? m_board->find(id) : nullptr;
        if (m_tool == "text" && hit && takesLabel(hit->type)) {
            setSelection({id});
            editText(id);
            return;
        }
        createDefault(m_tool == "text" ? Type::Text : Type::Sticky, b);
        return;
    }

    // Select (and the picture and library tools, which act like it on the board)
    if (m_cropId) {
        const int h = handleAt(pos);
        if (h >= 0 && h < 8) {
            m_handle = h;
            m_drag = Drag::Crop;
            if (const Element *e = m_board->find(m_cropId)) m_snapshot = {*e};
            m_board->begin();
            return;
        }
        endCrop();
    }
    const int h = handleAt(pos);
    if (h >= 0) {
        m_handle = h;
        m_snapshot.clear();
        const QList<int> moving = (h == 9 || h == 10 || h == 11) ? m_sel : movingSet();
        for (int id : moving) if (const Element *e = m_board->find(id)) m_snapshot << *e;
        m_startBounds = selectionBounds();
        if (m_sel.size() == 1) if (const Element *e = m_board->find(m_sel.first())) m_startAngle = e->angle;
        m_drag = h == 8 ? Drag::Rotate : h == 9 || h == 10 ? Drag::EndPoint : h == 11 ? Drag::Bend : Drag::Resize;
        m_board->begin();
        return;
    }
    int id = elementAt(b);
    m_enterOnClick = 0;
    if (!m_diagramTab.isNull() && m_diagramTab.contains(pos) && diagramId()) id = diagramId();
    if (const int d = id ? diagramOf(id) : 0; d && !(mods & (Qt::ShiftModifier | Qt::ControlModifier))) {
        // The first click takes the whole diagram; a click (no drag) on one of its
        // shapes then takes just that shape, to move it or type on it
        bool inside = false;
        for (int sid : m_sel) inside = inside || diagramOf(sid) == d;
        if (id != d && m_sel.contains(d)) m_enterOnClick = id;
        if (!inside || id == d) id = d;
        else if (m_sel.contains(d)) id = d;
    }
    if (id) {
        const bool add = mods & (Qt::ShiftModifier | Qt::ControlModifier);
        if (add) {
            QList<int> next = m_sel;
            const QList<int> grp = withGroups({id});
            if (m_sel.contains(id)) for (int g : grp) next.removeAll(g);
            else next << grp;
            setSelection(next);
            if (!m_sel.contains(id)) return;
        } else if (!m_sel.contains(id)) {
            setSelection({id});
        }
        if (selectionLocked()) return;
        m_board->begin();
        if (mods & Qt::AltModifier) {
            // Alt-drag: a copy moves, the original stays
            const QList<int> copies = m_board->paste(m_board->toJson(QSet<int>(m_sel.begin(), m_sel.end())), QPointF());
            setSelection(copies);
        }
        m_snapshot.clear();
        for (int mid : movingSet()) if (const Element *e = m_board->find(mid)) m_snapshot << *e;
        m_drag = Drag::Move;
        return;
    }
    m_drag = Drag::Marquee;
    m_marqueeBase = (mods & (Qt::ShiftModifier | Qt::ControlModifier)) ? m_sel : QList<int>();
    if (m_marqueeBase.isEmpty()) setSelection({});
    m_marquee = QRectF(b, QSizeF());
}

void Canvas::move(QPointF pos, Qt::KeyboardModifiers mods, qreal pressure, bool tablet)
{
    m_pointer = pos;
    if (!m_board) return;
    const QPointF b = boardAt(pos);
    emit pointerMoved(b.x(), b.y());
    if (m_drag == Drag::None) {
        updateHover(pos);
        if (m_tool == "eraser") update();
        return;
    }
    if (dist(pos, m_pressItem) > (m_finger >= 0 ? 8 : 3)) m_moved = true;   // (a fingertip rolls a little)
    switch (m_drag) {
    case Drag::Pan:
        setView(m_startBounds.topLeft() - (pos - m_pressItem) / m_zoom, m_zoom);
        break;
    case Drag::Marquee: {
        m_marquee = QRectF(m_pressBoard, b).normalized();
        QList<int> inside = m_marqueeBase;
        for (const Element &e : m_board->elements()) {
            if (e.locked || !m_board->onPage(e)) continue;
            const QRectF r = isLinear(e.type) ? QPolygonF(linearPath(e)).boundingRect() : corners(e).boundingRect();
            if (m_marquee.contains(r)) inside << e.id;
        }
        setSelection(inside);
        update();
        break;
    }
    case Drag::Move: {
        QPointF d = b - m_pressBoard;
        if (mods & Qt::ShiftModifier) d = std::abs(d.x()) > std::abs(d.y()) ? QPointF(d.x(), 0) : QPointF(0, d.y());
        if (m_moved) applyMove(d);
        break;
    }
    case Drag::Resize: applyResize(b, mods); break;
    case Drag::Rotate: applyRotate(b, mods); break;
    case Drag::Crop: applyCrop(b); break;
    case Drag::Create: {
        Element *e = m_board->edit(m_activeId);
        if (!e) break;
        QPointF to = b;
        if (mods & Qt::ShiftModifier) {
            const qreal s = std::max(std::abs(b.x() - m_pressBoard.x()), std::abs(b.y() - m_pressBoard.y()));
            to = m_pressBoard + QPointF(b.x() < m_pressBoard.x() ? -s : s, b.y() < m_pressBoard.y() ? -s : s);
        }
        QRectF r = QRectF(m_pressBoard, to).normalized();
        if (mods & Qt::AltModifier) r = QRectF(m_pressBoard * 2 - to, to).normalized();
        e->box = r;
        if (e->type == Type::Frame)
            setHint(tr("New frame · %1 × %2").arg(qRound(r.width())).arg(qRound(r.height())), itemAt(r.bottomRight()) + QPointF(8, 8));
        break;
    }
    case Drag::CreateLinear:
    case Drag::EndPoint: {
        const int id = m_drag == Drag::CreateLinear ? m_activeId : m_sel.value(0);
        const Element *cur = m_board->find(id);
        if (!cur) break;
        const bool atStart = m_drag == Drag::EndPoint && m_handle == 9;
        QPointF other = atStart ? cur->points.last() : cur->points.first();
        // Started well inside a shape: the start leaves it towards where the end is now
        if (m_drag == Drag::CreateLinear && m_startDeep && cur->start.id) {
            const Target ts = bindTarget(m_pressBoard, id, &b);
            if (ts.id == cur->start.id && ts.at != cur->start.at) {
                Element *e = m_board->edit(id);
                e->start.at = ts.at;
                e->points.first() = other = ts.point;
            }
        }
        Target t = (mods & Qt::AltModifier) ? Target() : bindTarget(b, id, &other);
        QPointF p = t.id ? t.point : b;
        if (!t.id && (mods & Qt::ShiftModifier)) {
            const qreal a = std::round(angleOf(b - other) / 15) * 15 * M_PI / 180, l = dist(b, other);
            p = other + QPointF(std::cos(a), std::sin(a)) * l;
        }
        Element *e = m_board->edit(id);
        (atStart ? e->points.first() : e->points.last()) = p;
        (atStart ? e->start : e->end) = t.id ? Bind{t.id, t.at} : Bind();
        if (!t.id) (atStart ? e->startNormal : e->endNormal) = QPointF();
        fitBoxToPoints(*e);
        m_board->refresh();
        m_hoverShape = t.id;
        m_target = t;
        if (t.id) setHint(tr("Joins %1 · moves with it").arg(m_board->labelOf(t.id)), pos + QPointF(16, 16));
        else setHint(QString());
        break;
    }
    case Drag::Bend: {
        const Element *cur = m_board->find(m_sel.value(0));
        if (!cur) break;
        const QPointF p0 = cur->points.first(), p1 = cur->points.last();
        const QPointF d = p1 - p0;
        const qreal l = std::max(1e-6, std::hypot(d.x(), d.y()));
        const QPointF n(-d.y() / l, d.x() / l);
        qreal bend = dot(b - (p0 + p1) / 2, n);
        if (std::abs(bend) < 6 / m_zoom) bend = 0;
        Element *e = m_board->edit(cur->id);
        e->bend = bend;
        fitBoxToPoints(*e);
        break;
    }
    case Drag::Draw: {
        if (dist(b, m_stroke.last()) < 0.8 / m_zoom) break;
        m_stroke << b;
        m_strokePressure << (pressure < 0 ? 0.5 : pressure);
        if (tablet && pressure >= 0) m_strokeHasPressure = m_strokeHasPressure || (m_pressure && m_tool == "pen");
        update();
        break;
    }
    case Drag::Erase:
        eraseAlong(m_lastBoard, b);
        break;
    default: break;
    }
    m_lastItem = pos;
    m_lastBoard = b;
    emit selectionBoxChanged();
}

void Canvas::release(QPointF pos, Qt::KeyboardModifiers mods)
{
    if (!m_board) return;
    const Drag drag = m_drag;
    const bool opens = m_double && !m_moved && dist(pos, m_pressItem) <= (m_finger >= 0 ? 8 : 3);
    m_drag = Drag::None;
    m_button = Qt::NoButton;
    m_double = false;
    switch (drag) {
    case Drag::Pan:
        restoreCursor();
        break;
    case Drag::Marquee:
        m_marquee = QRectF();
        update();
        break;
    case Drag::Move:
    case Drag::Resize:
    case Drag::Rotate:
    case Drag::Bend:
    case Drag::EndPoint:
    case Drag::Crop:
        if (m_moved) {
            if (drag == Drag::Move) {
                // Diagrams remember what was moved by hand (the next drawing keeps it there)
                QList<int> moved;
                for (const Element &e : m_snapshot) moved << e.id;
                rememberMoves(*m_board, moved);
            }
            m_board->commit();
        } else m_board->cancel();
        if (drag == Drag::Move && !m_moved && m_enterOnClick && m_board->find(m_enterOnClick)) setSelection({m_enterOnClick});
        m_enterOnClick = 0;
        m_snapshot.clear();
        m_hoverShape = 0;
        setHint(QString());
        // A plain click on one of a group's things (no drag): just that thing
        if (drag == Drag::Move && !m_moved && !(mods & (Qt::ShiftModifier | Qt::ControlModifier))) {
            // (groups select whole; nothing else to do)
        }
        break;
    case Drag::Create:
        finishCreate(mods);
        break;
    case Drag::CreateLinear: {
        const Element *e = m_board->find(m_activeId);
        if (!e || dist(itemAt(e->points.first()), itemAt(e->points.last())) < 6) {
            m_board->cancel();
        } else {
            m_board->commit();
            setSelection({m_activeId});
            emit toolDone();
        }
        m_hoverShape = 0;
        setHint(QString());
        break;
    }
    case Drag::Draw:
        finishStroke(mods);
        break;
    case Drag::Erase:
        if (!m_erasing.isEmpty()) {
            QList<int> gone(m_erasing.begin(), m_erasing.end());
            m_erasing.clear();
            m_board->begin();
            m_board->remove(removeWithText(gone));
            m_board->commit();
        }
        m_look.faded.clear();
        update();
        break;
    default: break;
    }
    m_activeId = 0;
    emit selectionBoxChanged();
    update();
    if (opens) openAt(m_pressItem);
}

void Canvas::finishCreate(Qt::KeyboardModifiers mods)
{
    Q_UNUSED(mods);
    Element *e = m_board->edit(m_activeId);
    if (!e) {
        m_board->cancel();
        return;
    }
    if (!m_moved || e->box.width() * m_zoom < 6 || e->box.height() * m_zoom < 6) {
        // A click: the shape at its usual size, centred where it was clicked
        QSizeF s(160, 100);
        if (e->type == Type::Ellipse) s = QSizeF(140, 100);
        if (e->type == Type::Diamond) s = QSizeF(150, 110);
        if (e->type == Type::Triangle) s = QSizeF(140, 120);
        if (e->type == Type::Frame) s = QSizeF(320, 200);
        e->box = QRectF(m_pressBoard - QPointF(s.width(), s.height()) / 2, s);
    }
    const int id = m_activeId;
    m_board->commit();
    setHint(QString());
    setSelection({id});
    emit toolDone();
}

void Canvas::createDefault(Type type, QPointF at)
{
    Element e = styled(type);
    if (type == Type::Sticky) {
        e.box = QRectF(at - QPointF(95, 70), QSizeF(190, 140));
        e.angle = (int(e.seed % 5) - 2) * 0.8;   // set below once the seed is known
    } else {
        e.box = QRectF(at.x(), at.y() - e.fontSize * 0.6, 20, e.fontSize * 1.25);
    }
    m_board->begin();
    const int id = m_board->add(e);
    if (type == Type::Sticky) {
        Element *s = m_board->edit(id);
        s->angle = (int(s->seed % 5) - 2) * 0.9;   // a little tilt, like a note stuck on by hand
    }
    setSelection({id});
    startEdit(id, true);
}

void Canvas::finishStroke(Qt::KeyboardModifiers mods)
{
    QList<QPointF> pts = m_stroke;
    QList<qreal> pressure = m_strokePressure;
    m_stroke.clear();
    m_strokePressure.clear();
    if (pts.isEmpty()) return;
    if (pts.size() == 1) {
        pts << pts.first() + QPointF(0.01, 0);
        pressure << pressure.first();
    }
    const QList<QPointF> raw = pts;   // shapes are recognised from the stroke as drawn
    if (m_smooth && pts.size() >= 5) pts = smoothed(pts);
    Element e = styled(m_tool == "highlighter" ? Type::Highlighter : Type::Pen);
    e.points = pts;
    if (m_strokeHasPressure && e.type == Type::Pen) e.pressure = pressure;
    // Drawing on a picture: the strokes go with it
    if (m_drawOnPicture) {
        if (const Element *pic = m_board->find(m_drawOnPicture)) {
            const QRectF sb = QPolygonF(pts).boundingRect();
            if (pic->box.intersects(sb)) {
                int g = pic->group;
                m_board->begin();
                if (!g) {
                    g = m_board->newGroupId();
                    m_board->edit(pic->id)->group = g;
                }
                e.group = g;
                m_board->add(e);
                m_board->commit();
                update();
                return;
            }
        }
    }
    m_board->begin();
    const int rawId = m_board->add(e);
    m_board->commit();

    if (e.type != Type::Pen || !m_detect) return;
    // A head drawn at the end of the line just made: an arrow
    if (mergeHead(raw, rawId)) return;
    ZirahDraw::Shapes::Options options;
    options.elbows = options.curves = true;
    const ZirahDraw::Shapes::Result r = ZirahDraw::Shapes::recognize(raw, options);
    if (!r.recognized || r.points.size() < 2) return;
    const bool perfect = mods & Qt::ShiftModifier;
    const QString pw = m_defaults.value("penWidth").toString();
    const qreal width = pw == "fine" ? 1.25 : pw == "bold" ? 3.5 : 2.0;
    Element s;
    QString name = r.name;
    switch (r.kind) {
    case ZirahDraw::Kind::Line:
    case ZirahDraw::Kind::Arrow: {
        s = styled(r.kind == ZirahDraw::Kind::Arrow ? Type::Arrow : Type::Line);
        const bool elbow = r.name == QLatin1String("elbow");
        const QList<QPointF> &c = r.points;
        QPointF a = c.first(), b = elbow ? c.last() : c[1];
        if (perfect && !elbow) {
            const qreal ang = std::round(angleOf(b - a) / 45) * 45 * M_PI / 180, l = dist(a, b);
            b = a + QPointF(std::cos(ang), std::sin(ang)) * l;
        }
        s.points = {a, b};
        s.bend = 0;
        if (elbow) {
            // Right angles: leaving and arriving the way it was drawn, the middle run where it was
            s.elbow = true;
            auto level = [](QPointF p, QPointF q) { return std::abs(q.y() - p.y()) < std::abs(q.x() - p.x()); };
            const bool h0 = level(c[0], c[1]);
            s.extra.insert(QStringLiteral("leave"), h0 ? QStringLiteral("h") : QStringLiteral("v"));
            s.extra.insert(QStringLiteral("arrive"), level(c[c.size() - 2], c.last()) ? QStringLiteral("h") : QStringLiteral("v"));
            if (c.size() == 4) {
                const qreal from = (h0 ? a.x() : a.y()), to = (h0 ? b.x() : b.y()), sign = to >= from ? 1 : -1;
                const qreal span = (to - from) - 2 * 18 * sign;      // between the stubs (elbowPath)
                if (std::abs(span) > 1)
                    s.extra.insert(QStringLiteral("mid"), std::clamp(((h0 ? c[1].x() : c[1].y()) - from - 18 * sign) / span, 0.0, 1.0));
            }
        } else if (c.size() > 2 && !perfect) {
            // A bow: through the stroke's middle
            s.elbow = false;
            const QPointF d = b - a;
            const qreal l = std::max(1e-6, std::hypot(d.x(), d.y()));
            s.bend = dot(c[2] - (a + b) / 2, QPointF(-d.y() / l, d.x() / l));
        }
        // Drawn from one shape to another: joined to both
        const QPointF afterStart = elbow ? c[1] : b, beforeEnd = elbow ? c[c.size() - 2] : a;
        const Target ts = bindTarget(a, rawId, &afterStart), te = bindTarget(b, rawId, &beforeEnd);
        if (ts.id) { s.points.first() = ts.point; s.start = Bind{ts.id, ts.at}; }
        if (te.id && te.id != ts.id) { s.points.last() = te.point; s.end = Bind{te.id, te.at}; }
        break;
    }
    case ZirahDraw::Kind::Rect:
    case ZirahDraw::Kind::Ellipse: {
        s = styled(r.kind == ZirahDraw::Kind::Rect ? Type::Rect : Type::Ellipse);
        QRectF box = QRectF(r.points[0], r.points[1]).normalized();
        if (perfect) {
            const qreal side = std::max(box.width(), box.height());
            box = QRectF(box.center() - QPointF(side, side) / 2, QSizeF(side, side));
            name = r.kind == ZirahDraw::Kind::Rect ? QStringLiteral("square") : QStringLiteral("circle");
        }
        s.box = box;
        s.angle = perfect ? 0 : r.rotation;
        break;
    }
    case ZirahDraw::Kind::Triangle:
    case ZirahDraw::Kind::Diamond: {
        s = styled(r.kind == ZirahDraw::Kind::Triangle ? Type::Triangle : Type::Diamond);
        QPolygonF poly(r.points);
        if (r.rotation != 0) {
            QTransform t;
            const QPointF c = poly.boundingRect().center();
            t.translate(c.x(), c.y());
            t.rotate(r.rotation);
            t.translate(-c.x(), -c.y());
            poly = t.map(poly);
        }
        QRectF box = poly.boundingRect();
        if (perfect) {
            const qreal side = std::max(box.width(), box.height());
            box = QRectF(box.center() - QPointF(side, side * (s.type == Type::Triangle ? 0.866 : 1)) / 2,
                         QSizeF(side, side * (s.type == Type::Triangle ? 0.866 : 1)));
        } else if (box.width() > 1 && box.height() > 1) {
            for (const QPointF &p : poly) s.points << QPointF((p.x() - box.x()) / box.width(), (p.y() - box.y()) / box.height());
        }
        s.box = box;
        break;
    }
    default: return;
    }
    s.stroke = e.stroke;
    s.width = width;
    m_board->begin();
    m_board->remove({rawId});
    const int sid = m_board->add(s);
    m_board->refresh();
    m_board->commit();
    m_detectedStep = m_board->undoDepth();
    if (isLinear(s.type)) m_recentLine = Recent{sid, QDateTime::currentMSecsSinceEpoch()};
    else m_recentLine = Recent();
    static const QHash<QString, QString> names = {
        {"line", tr("Line")}, {"arrow", tr("Arrow")}, {"rectangle", tr("Rectangle")}, {"square", tr("Square")},
        {"ellipse", tr("Ellipse")}, {"circle", tr("Circle")}, {"triangle", tr("Triangle")}, {"diamond", tr("Diamond")},
        {"elbow", tr("Right-angle line")}, {"curve", tr("Curved line")}};
    const QRectF ir = itemRectOf(sid);
    emit shapeDetected(names.value(name, name), ir.left(), ir.bottom() + 10);
}

// A head drawn on its own at an end of the line detection just made: in one
// stroke (a V or a "<") or two (a wing each side), within a few seconds. The
// line becomes an arrow, or a double arrow when the other end has one already
bool Canvas::mergeHead(const QList<QPointF> &stroke, int strokeId)
{
    Recent &r = m_recentLine;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const Element *line = r.id ? m_board->find(r.id) : nullptr;
    if (!line || !isLinear(line->type) || line->points.size() < 2 || now - r.at > 4000 || !m_board->onPage(*line)) {
        r = Recent();
        return false;
    }
    const QList<QPointF> path = linearPath(*line, 32);
    // A point back along the line from an end, for which way it arrives
    auto behind = [&](bool atEnd) {
        qreal walked = 0;
        const int n = int(path.size());
        for (int k = 1; k < n; ++k) {
            const QPointF p = atEnd ? path[n - 1 - k] : path[k], q = atEnd ? path[n - k] : path[k - 1];
            walked += dist(p, q);
            if (walked >= 30) return p;
        }
        return atEnd ? path.first() : path.last();
    };
    const qreal near = 20 / m_zoom;
    for (int end = 1; end >= 0; --end) {
        const bool arrow = line->type == Type::Arrow && line->ends != Ends::None;
        if (end == 1 ? arrow : (arrow && line->ends == Ends::Both)) continue;      // has a head there
        const QPointF tip = end ? path.last() : path.first();
        int side = 0;
        const int got = ZirahDraw::Shapes::headAt(stroke, tip, behind(end == 1), near, &side);
        const bool pair = got == 1 && r.wing && r.wingEnd == end && r.wingSide == -side && m_board->find(r.wing);
        if (got == 2 || pair) {
            const int lineId = r.id;
            QList<int> gone{strokeId};
            if (pair) gone << r.wing;
            m_board->begin();
            Element *l = m_board->edit(lineId);
            if (l->type == Type::Arrow && l->ends != Ends::None) {
                l->ends = Ends::Both;
            } else {
                l->type = Type::Arrow;
                l->ends = Ends::End;
                if (end == 0) {
                    // The head goes where it was drawn: the line turned round
                    std::reverse(l->points.begin(), l->points.end());
                    std::swap(l->start, l->end);
                    std::swap(l->startNormal, l->endNormal);
                    l->bend = -l->bend;
                    const QJsonValue leave = l->extra.value(QStringLiteral("leave")), arrive = l->extra.value(QStringLiteral("arrive"));
                    if (!leave.isUndefined()) l->extra.insert(QStringLiteral("arrive"), leave);
                    if (!arrive.isUndefined()) l->extra.insert(QStringLiteral("leave"), arrive);
                    if (l->extra.contains(QStringLiteral("mid")))
                        l->extra.insert(QStringLiteral("mid"), 1 - l->extra.value(QStringLiteral("mid")).toDouble());
                }
            }
            const bool both = l->ends == Ends::Both;
            m_board->remove(gone);
            m_board->refresh();
            m_board->commit();
            m_detectedStep = m_board->undoDepth();
            r = Recent{lineId, now};
            const QRectF ir = itemRectOf(lineId);
            emit shapeDetected(both ? tr("Double arrow") : tr("Arrow"), ir.left(), ir.bottom() + 10);
            return true;
        }
        if (got == 1) {
            // One wing: as drawn, until the other comes
            r.wing = strokeId;
            r.wingEnd = end;
            r.wingSide = side;
            r.at = now;
            return true;
        }
    }
    return false;
}

void Canvas::eraseAlong(QPointF from, QPointF to)
{
    const qreal radius = 10 / m_zoom;
    const qreal len = dist(from, to);
    const int steps = std::max(1, int(len / (radius / 2)));
    bool any = false;
    for (const Element &e : m_board->elements()) {
        if (e.locked || m_erasing.contains(e.id) || !m_board->onPage(e)) continue;
        if (e.type == Type::Frame || e.type == Type::Mermaid) continue;   // frames and whole diagrams go with Delete
        if (!bounds(e).adjusted(-radius, -radius, radius, radius).intersects(QRectF(from, to).normalized().adjusted(-1, -1, 1, 1))) continue;
        for (int i = 0; i <= steps; ++i) {
            const QPointF p = from + (to - from) * (qreal(i) / steps);
            if (hits(e, p, radius)) {
                m_erasing.insert(e.id);
                any = true;
                break;
            }
        }
    }
    m_look.faded = m_erasing;
    if (any) update();
    update();
}

void Canvas::applyMove(QPointF d)
{
    QSet<int> moving;
    for (const Element &e : m_snapshot) moving.insert(e.id);
    for (const Element &orig : m_snapshot) {
        Element *e = m_board->edit(orig.id);
        if (!e) continue;
        if (isBoxType(orig.type)) {
            e->box = orig.box.translated(d);
            if (orig.type == Type::Mermaid) {
                e->extra = orig.extra;
                shiftDiagram(*e, d);
            }
        } else {
            e->points = orig.points;
            for (QPointF &p : e->points) p += d;
            if (isLinear(orig.type)) {
                // An arrow dragged on its own comes loose from its shapes; moved
                // together with one of them, its other end stays joined (and stretches)
                const bool withShape = (orig.start.id && moving.contains(orig.start.id)) || (orig.end.id && moving.contains(orig.end.id));
                e->start = withShape ? orig.start : Bind();
                e->end = withShape ? orig.end : Bind();
            }
            fitBoxToPoints(*e);
        }
    }
    m_board->refresh();
}

void Canvas::applyResize(QPointF b, Qt::KeyboardModifiers mods)
{
    const bool shift = mods & Qt::ShiftModifier;
    const int h = m_handle;
    auto moveEdges = [&](QRectF r, QPointF d) {
        qreal l = r.left(), t = r.top(), rr = r.right(), bb = r.bottom();
        if (h == 0 || h == 6 || h == 7) l += d.x();
        if (h == 2 || h == 3 || h == 4) rr += d.x();
        if (h == 0 || h == 1 || h == 2) t += d.y();
        if (h == 4 || h == 5 || h == 6) bb += d.y();
        const qreal minS = 4;
        if (rr - l < minS) { if (h == 0 || h == 6 || h == 7) l = rr - minS; else rr = l + minS; }
        if (bb - t < minS) { if (h == 0 || h == 1 || h == 2) t = bb - minS; else bb = t + minS; }
        return QRectF(QPointF(l, t), QPointF(rr, bb));
    };
    auto keepAspect = [&](const QRectF &orig, QRectF r) {
        const qreal sx = r.width() / std::max(1e-6, orig.width()), sy = r.height() / std::max(1e-6, orig.height());
        const qreal s = (h % 2 == 1) ? (h == 1 || h == 5 ? sy : sx) : std::max(sx, sy);
        const QSizeF size(orig.width() * s, orig.height() * s);
        // The opposite corner (or edge) stays put
        QPointF fixed;
        switch (h) {
        case 0: fixed = orig.bottomRight(); return QRectF(fixed - QPointF(size.width(), size.height()), size);
        case 2: fixed = orig.bottomLeft(); return QRectF(QPointF(fixed.x(), fixed.y() - size.height()), size);
        case 4: return QRectF(orig.topLeft(), size);
        case 6: fixed = orig.topRight(); return QRectF(QPointF(fixed.x() - size.width(), fixed.y()), size);
        case 1: return QRectF(QPointF(orig.center().x() - size.width() / 2, orig.bottom() - size.height()), size);
        case 5: return QRectF(QPointF(orig.center().x() - size.width() / 2, orig.top()), size);
        case 3: return QRectF(QPointF(orig.left(), orig.center().y() - size.height() / 2), size);
        default: return QRectF(QPointF(orig.right() - size.width(), orig.center().y() - size.height() / 2), size);
        }
    };
    const QPointF delta = b - m_pressBoard;
    if (m_snapshot.size() == 1 && isBoxType(m_snapshot.first().type)) {
        const Element &o = m_snapshot.first();
        const QPointF dl = rotateVec(delta, -o.angle);
        QRectF n = moveEdges(o.box, dl);
        const bool aspect = shift != (o.type == Type::Picture || o.type == Type::Text || (o.type == Type::Symbol && h % 2 == 0));
        if (aspect) n = keepAspect(o.box, n);
        // Turned shapes keep the opposite side where it was on screen
        const QPointF c = o.box.center();
        const QPointF centre = c + rotateVec(n.center() - c, o.angle);
        n.moveCenter(centre);
        Element *e = m_board->edit(o.id);
        e->box = n;
        if (o.type == Type::Text) e->fontSize = std::clamp(o.fontSize * n.height() / std::max(1.0, o.box.height()), 6.0, 400.0);
        m_board->refresh();
        setHint(QStringLiteral("%1 × %2").arg(qRound(n.width())).arg(qRound(n.height())), itemAt(b) + QPointF(16, 16));
        return;
    }
    // Several things (or a pen stroke): scaled together in the selection's box
    const QRectF s0 = m_startBounds;
    QRectF s1 = moveEdges(s0, delta);
    if (shift) s1 = keepAspect(s0, s1);
    const qreal sx = s1.width() / std::max(1e-6, s0.width()), sy = s1.height() / std::max(1e-6, s0.height());
    auto map = [&](QPointF p) { return QPointF(s1.left() + (p.x() - s0.left()) * sx, s1.top() + (p.y() - s0.top()) * sy); };
    for (const Element &o : m_snapshot) {
        Element *e = m_board->edit(o.id);
        if (!e) continue;
        if (isBoxType(o.type)) {
            const QPointF c = map(o.box.center());
            const QSizeF size(o.box.width() * sx, o.box.height() * sy);
            e->box = QRectF(c - QPointF(size.width(), size.height()) / 2, size);
            if (o.type == Type::Text) e->fontSize = std::clamp(o.fontSize * std::min(sx, sy), 6.0, 400.0);
        } else {
            e->points = o.points;
            for (QPointF &p : e->points) p = map(p);
            if (o.type == Type::Pen || o.type == Type::Highlighter) {
                // keep the line width
            }
            fitBoxToPoints(*e);
        }
    }
    m_board->refresh();
}

void Canvas::applyRotate(QPointF b, Qt::KeyboardModifiers mods)
{
    const bool shift = mods & Qt::ShiftModifier;
    if (m_snapshot.size() == 1 && canRotate(m_snapshot.first().type)) {
        const Element &o = m_snapshot.first();
        qreal a = angleOf(b - o.box.center()) + 90;
        if (shift) a = std::round(a / 15) * 15;
        while (a > 180) a -= 360;
        while (a <= -180) a += 360;
        if (std::abs(a) < 1.5 && !shift) a = 0;
        m_board->edit(o.id)->angle = a;
        m_board->refresh();
        setHint(QStringLiteral("%1°").arg(qRound(a)), itemAt(b) + QPointF(16, 16));
        return;
    }
    const QPointF c = m_startBounds.center();
    qreal delta = angleOf(b - c) - angleOf(m_pressBoard - c);
    if (shift) delta = std::round(delta / 15) * 15;
    for (const Element &o : m_snapshot) {
        Element *e = m_board->edit(o.id);
        if (!e) continue;
        if (isBoxType(o.type)) {
            const QPointF nc = rotateAround(o.box.center(), c, delta);
            e->box = o.box.translated(nc - o.box.center());
            if (canRotate(o.type)) e->angle = o.angle + delta;
        } else {
            e->points = o.points;
            for (QPointF &p : e->points) p = rotateAround(p, c, delta);
            fitBoxToPoints(*e);
        }
    }
    m_board->refresh();
    setHint(QStringLiteral("%1°").arg(qRound(delta)), itemAt(b) + QPointF(16, 16));
}

void Canvas::applyCrop(QPointF b)
{
    if (m_snapshot.isEmpty()) return;
    const Element &o = m_snapshot.first();
    const QSize full = m_board->pictureSize(o.picture);
    if (full.isEmpty()) return;
    const QRectF crop0 = o.crop.isEmpty() ? QRectF(QPointF(0, 0), QSizeF(full)) : o.crop;
    // Board pixels per picture pixel, and where the whole picture would lie (unrotated)
    const qreal k = o.box.width() / std::max(1e-6, crop0.width());
    const QRectF whole(o.box.left() - crop0.left() * k, o.box.top() - crop0.top() * k, full.width() * k, full.height() * k);
    const QPointF dl = rotateVec(b - m_pressBoard, -o.angle);
    QRectF n = o.box;
    const int h = m_handle;
    if (h == 0 || h == 6 || h == 7) n.setLeft(std::clamp(o.box.left() + dl.x(), whole.left(), n.right() - 8));
    if (h == 2 || h == 3 || h == 4) n.setRight(std::clamp(o.box.right() + dl.x(), n.left() + 8, whole.right()));
    if (h == 0 || h == 1 || h == 2) n.setTop(std::clamp(o.box.top() + dl.y(), whole.top(), n.bottom() - 8));
    if (h == 4 || h == 5 || h == 6) n.setBottom(std::clamp(o.box.bottom() + dl.y(), n.top() + 8, whole.bottom()));
    const QRectF crop((n.left() - whole.left()) / k, (n.top() - whole.top()) / k, n.width() / k, n.height() / k);
    const QPointF c = o.box.center();
    const QPointF centre = c + rotateVec(n.center() - c, o.angle);
    n.moveCenter(centre);
    Element *e = m_board->edit(o.id);
    e->box = n;
    e->crop = crop;
}

// ---- painting -------------------------------------------------------------------------------

void Canvas::paintGrid(QPainter *p)
{
    qreal step = 24;
    while (step * m_zoom < 12) step *= 2;
    const qreal s = step * m_zoom;
    const qreal x0 = std::fmod(-m_origin.x() * m_zoom, s), y0 = std::fmod(-m_origin.y() * m_zoom, s);
    const qreal r = std::clamp(1.1 * std::sqrt(m_zoom), 0.8, 1.6);
    p->setPen(Qt::NoPen);
    p->setBrush(Renderer::dotColour(m_look.darkPaper));
    p->setRenderHint(QPainter::Antialiasing, true);
    for (qreal x = x0 < 0 ? x0 + s : x0; x < width(); x += s)
        for (qreal y = y0 < 0 ? y0 + s : y0; y < height(); y += s)
            p->drawEllipse(QPointF(x, y), r, r);
}

void Canvas::paint(QPainter *p)
{
    p->fillRect(QRectF(0, 0, width(), height()), Renderer::paperColour(m_look.darkPaper));
    if (m_grid) paintGrid(p);
    if (!m_board) return;
    p->save();
    p->scale(m_zoom, m_zoom);
    p->translate(-m_origin);
    m_look.zoom = m_zoom;
    m_look.visible = QRectF(m_origin, QSizeF(width() / m_zoom, height() / m_zoom)).adjusted(-60, -60, 60, 60);
    m_look.faded = m_erasing;
    m_look.hideTextOf = m_editingId;
    // A picture being cropped: all of it, dimmed, under the part kept
    if (m_cropId) {
        if (const Element *e = m_board->find(m_cropId)) {
            const QSize full = m_board->pictureSize(e->picture);
            const QRectF crop0 = e->crop.isEmpty() ? QRectF(QPointF(0, 0), QSizeF(full)) : e->crop;
            const qreal k = e->box.width() / std::max(1e-6, crop0.width());
            const QRectF whole(e->box.left() - crop0.left() * k, e->box.top() - crop0.top() * k, full.width() * k, full.height() * k);
            p->save();
            p->setTransform(Wb::rotation(*e), true);
            p->setOpacity(0.35);
            p->drawImage(whole, m_board->screenImage(e->picture));
            p->restore();
        }
    }
    m_renderer.paint(p, *m_board, m_look);
    // The stroke being drawn
    if (m_drag == Drag::Draw && !m_stroke.isEmpty()) {
        Element e = styled(m_tool == "highlighter" ? Type::Highlighter : Type::Pen);
        e.id = -1;
        e.points = m_stroke;
        if (m_strokeHasPressure && e.type == Type::Pen) e.pressure = m_strokePressure;
        e.rev = quint64(m_stroke.size()) + (quint64(1) << 62);
        m_renderer.forget(-1);
        m_renderer.paintElement(p, *m_board, e, m_look);
    }
    p->restore();
    paintOverlay(p);
}

void Canvas::paintHandle(QPainter *p, QPointF at, bool round, qreal size) const
{
    const QRectF r(at - QPointF(size / 2, size / 2), QSizeF(size, size));
    p->setPen(QPen(m_accent, 2));
    p->setBrush(Qt::white);
    if (round) p->drawEllipse(r.adjusted(1, 1, -1, -1));
    else p->drawRect(r.adjusted(1, 1, -1, -1));
}

QRectF Canvas::visibleArea() const
{
    return QRectF(boardAt(QPointF(0, 0)), boardAt(QPointF(width(), height()))).normalized();
}

void Canvas::bringIntoView(const QList<int> &ids, bool select)
{
    if (!m_board || width() <= 0 || height() <= 0) return;
    QRectF all;
    QList<int> here;
    for (int id : ids) {
        const Element *e = m_board->find(id);
        if (!e || !m_board->onPage(*e)) continue;
        here << id;
        all = all.isNull() ? bounds(*e) : all.united(bounds(*e));
    }
    if (all.isNull()) return;
    if (select) setSelection(withGroups(here));
    if (visibleArea().contains(all)) return;
    const qreal margin = 60;
    qreal z = m_zoom;
    if (all.width() * z > width() - 2 * margin || all.height() * z > height() - 2 * margin)
        z = std::clamp(std::min((width() - 2 * margin) / all.width(), (height() - 2 * margin) / all.height()), 0.1, m_zoom);
    setView(QPointF(all.center().x() - width() / (2 * z), all.center().y() - height() / (2 * z)), z);
}

void Canvas::setGlow(const QVariantList &ids)
{
    QList<int> list;
    for (const QVariant &v : ids) list << v.toInt();
    if (list == m_glow) return;
    m_glow = list;
    update();
}

void Canvas::paintOverlay(QPainter *p)
{
    p->setRenderHint(QPainter::Antialiasing, true);
    const bool round = !m_square;
    // What an AI just changed: a soft violet glow round each
    if (!m_glow.isEmpty() && m_board) {
        const QColor glow(0x8B, 0x5C, 0xF6);
        for (int id : m_glow) {
            const Element *e = m_board->find(id);
            if (!e || !m_board->onPage(*e)) continue;
            QPainterPath path;
            if (isLinear(e->type)) {
                const QList<QPointF> pts = linearPath(*e);
                path.moveTo(itemAt(pts.first()));
                for (const QPointF &q : pts) path.lineTo(itemAt(q));
            } else {
                QPolygonF poly;
                for (const QPointF &q : corners(*e)) poly << itemAt(q);
                path.addPolygon(poly);
                path.closeSubpath();
            }
            for (int k = 3; k >= 1; --k) {
                QColor c = glow;
                c.setAlphaF(0.10 + 0.08 * (3 - k));
                p->setPen(QPen(c, 4.0 * k, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p->setBrush(Qt::NoBrush);
                p->drawPath(path);
            }
        }
    }
    paintDiagramBlock(p);
    // Selection
    if (!m_sel.isEmpty() && !m_editingId && !diagramWhole()) {
        const bool locked = selectionLocked();
        QPen dashed(m_accent, 1.5, Qt::DashLine);
        dashed.setDashPattern({4, 3});
        const qreal pad = 6;
        if (m_sel.size() > 1) {
            QPen thin(m_accent, 1);
            for (int id : m_sel) {
                const Element *e = m_board->find(id);
                if (!e) continue;
                p->setPen(thin);
                p->setBrush(Qt::NoBrush);
                QPolygonF poly;
                if (isLinear(e->type)) {
                    QPainterPath path;
                    const QList<QPointF> pts = linearPath(*e);
                    path.moveTo(itemAt(pts.first()));
                    for (const QPointF &q : pts) path.lineTo(itemAt(q));
                    p->drawPath(path);
                    continue;
                }
                for (const QPointF &q : corners(*e)) poly << itemAt(q);
                p->drawPolygon(poly);
            }
            const QRectF r = selectionBox().adjusted(-pad, -pad, pad, pad);
            p->setPen(dashed);
            p->drawRect(r);
        } else if (const Element *e = m_board->find(m_sel.first())) {
            p->setPen(dashed);
            p->setBrush(Qt::NoBrush);
            if (isLinear(e->type)) {
                // the line itself is the outline
            } else {
                const QRectF r = e->box.adjusted(-pad / m_zoom, -pad / m_zoom, pad / m_zoom, pad / m_zoom);
                QPolygonF poly;
                for (const QPointF &q : Wb::rotation(*e).map(QPolygonF(Rough::rectPts(r)))) poly << itemAt(q);
                p->drawPolygon(poly);
            }
        }
        if (locked) {
            // A small padlock at the top right
            const QRectF r = selectionBox();
            const QPointF at = r.topRight() + QPointF(10, -10);
            p->setPen(Qt::NoPen);
            p->setBrush(m_accent);
            p->drawEllipse(at, 10, 10);
            p->setPen(QPen(Qt::white, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->setBrush(Qt::NoBrush);
            p->drawRect(QRectF(at.x() - 4, at.y() - 1, 8, 6));
            p->drawArc(QRectF(at.x() - 3, at.y() - 6, 6, 8), 0, 180 * 16);
        }
        const QList<Handle> hs = handles();
        for (const Handle &h : hs) {
            if (h.kind == 8) {
                // The turn handle, on a short stem
                QPointF top;
                for (const Handle &k : hs) if (k.kind == 1) top = itemAt(k.at);
                if (top.isNull()) for (const Handle &k : hs) if (k.kind == 0) top = itemAt(k.at);
                p->setPen(QPen(m_accent, 1.5));
                if (!top.isNull() && m_sel.size() == 1) p->drawLine(top, itemAt(h.at));
                paintHandle(p, itemAt(h.at), true, 12);
            } else if (h.kind == 11) {
                p->setPen(QPen(m_accent, 1.5));
                p->setBrush(m_accent);
                p->drawEllipse(itemAt(h.at), 4, 4);
            } else {
                paintHandle(p, itemAt(h.at), round || h.kind >= 9, 10);
            }
        }
    }
    // Where an arrow joins a shape: the spot it would take, anywhere on the
    // outline, and the side middles, which pull it in when it's near. Pointing
    // well inside, before drawing: the outline lights up (the end leaves the
    // shape where the arrow does)
    if (m_hoverShape && m_board) {
        if (const Element *e = m_board->find(m_hoverShape)) {
            const bool drawing = m_drag == Drag::CreateLinear || m_drag == Drag::EndPoint;
            const bool whole = m_target.id == e->id && m_target.deep && !drawing;
            if (whole) {
                QPolygonF o;
                for (const QPointF &q : Wb::rotation(*e).map(joinOutline(*e))) o << itemAt(q);
                QColor glow = m_accent;
                glow.setAlphaF(0.55f);
                p->setPen(QPen(glow, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p->setBrush(Qt::NoBrush);
                p->drawPolygon(o);
            }
            for (const QPointF &at : anchorsOf(*e)) {
                if (m_target.id == e->id && m_target.at == at && !whole) continue;
                p->setPen(QPen(m_accent, 1.5));
                p->setBrush(QColor(Qt::white));
                p->drawEllipse(itemAt(anchorPoint(*e, at)), 3.5, 3.5);
            }
            if (m_target.id == e->id && !whole) {
                const QPointF at = itemAt(m_target.point);
                p->setPen(QPen(QColor(Qt::white), 2));
                p->setBrush(m_accent);
                p->drawEllipse(at, 6.5, 6.5);
            }
        }
    }
    // A part's pins, under the pointer
    if (m_hoverPart && m_hoverPart != m_hoverShape && m_drag == Drag::None) {
        if (const Element *e = m_board->find(m_hoverPart)) {
            const Target t = pinTarget(boardAt(m_pointer));
            for (const Parts::Pin &pin : Parts::pins(*e)) {
                const QPointF at = itemAt(anchorPoint(*e, pin.at));
                const bool here = t.id == e->id && t.at == pin.at;
                p->setPen(QPen(m_accent, 1.5));
                p->setBrush(here ? QBrush(m_accent) : QBrush(QColor(Qt::white)));
                p->drawEllipse(at, here ? 5 : 3.2, here ? 5 : 3.2);
            }
            if (t.id == e->id)
                for (const Parts::Pin &pin : Parts::pins(*e))
                    if (pin.at == t.at) {
                        QFont f;
                        f.setPixelSize(11);
                        f.setWeight(QFont::DemiBold);
                        p->setFont(f);
                        const QPointF at = itemAt(anchorPoint(*e, pin.at)) + QPointF(8, -10);
                        const QString label = pin.name;
                        const QRectF r(at, QSizeF(QFontMetricsF(f).horizontalAdvance(label) + 10, 18));
                        p->setPen(Qt::NoPen);
                        p->setBrush(m_accent);
                        p->drawRoundedRect(r, 4, 4);
                        p->setPen(Qt::white);
                        p->drawText(r, Qt::AlignCenter, label);
                    }
        }
    }
    // The marquee
    if (!m_marquee.isNull()) {
        const QRectF r(itemAt(m_marquee.topLeft()), itemAt(m_marquee.bottomRight()));
        QColor fill = m_accent;
        fill.setAlphaF(0.08f);
        p->setPen(QPen(m_accent, 1));
        p->setBrush(fill);
        p->drawRect(r);
    }
    // The eraser
    if (m_tool == "eraser" && m_pointerInside) {
        p->setPen(QPen(m_look.darkPaper ? QColor(255, 255, 255, 160) : QColor(15, 23, 42, 140), 1.2));
        p->setBrush(Qt::NoBrush);
        p->drawEllipse(m_pointer, 10, 10);
    }
}

void Canvas::setHint(const QString &text, QPointF at)
{
    if (m_hint == text && m_hintAt == at) return;
    m_hint = text;
    m_hintAt = at;
    emit hintChanged();
}
}
