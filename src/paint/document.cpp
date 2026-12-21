#include "document.h"

#include "mark.h"
#include "shapes.h"

#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QRegion>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace Paint
{
namespace
{
constexpr qint64 kHistoryBytes = 512ll * 1024 * 1024;   // undo keeps at most this much
constexpr int kHistorySteps = 120;

QImage blankLayer(QSize size)
{
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    return img;
}

void clearRect(QImage &img, const QRect &rect)
{
    const QRect r = rect & img.rect();
    if (r.isEmpty()) return;
    const int bpp = img.depth() / 8;
    for (int y = r.top(); y <= r.bottom(); ++y) std::memset(img.scanLine(y) + r.left() * bpp, 0, size_t(r.width()) * bpp);
}

void copyRect(QImage &dst, const QImage &src, const QRect &rect, QPoint srcOffset = QPoint())
{
    const QRect r = rect & dst.rect();
    if (r.isEmpty()) return;
    const int bpp = dst.depth() / 8;
    for (int y = r.top(); y <= r.bottom(); ++y)
        std::memcpy(dst.scanLine(y) + r.left() * bpp, src.constScanLine(y - srcOffset.y()) + (r.left() - srcOffset.x()) * bpp,
                    size_t(r.width()) * bpp);
}

// The bounds of what's painted on a layer
QRect alphaBounds(const QImage &img)
{
    int x0 = img.width(), y0 = img.height(), x1 = -1, y1 = -1;
    for (int y = 0; y < img.height(); ++y) {
        const QRgb *s = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            if (!qAlpha(s[x])) continue;
            x0 = std::min(x0, x); x1 = std::max(x1, x);
            y0 = std::min(y0, y); y1 = std::max(y1, y);
        }
    }
    return x1 < 0 ? QRect() : QRect(QPoint(x0, y0), QPoint(x1, y1));
}

// The edges of a selection mask as closed outlines (marching ants): every
// side between a selected and an unselected pixel, joined into loops, with
// straight runs merged. Holes come out as loops of their own (odd-even fill).
QPainterPath traceOutline(const QImage &mask)
{
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    if (mask.isNull()) return path;
    const int w = mask.width(), h = mask.height();
    auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && mask.constScanLine(y)[x] >= 128; };
    const int cw = w + 1;
    std::vector<std::pair<int, int>> edges;            // corner → corner, the inside on the right (y down)
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (!in(x, y)) continue;
            const int tl = y * cw + x, tr = tl + 1, bl = tl + cw, br = bl + 1;
            if (!in(x, y - 1)) edges.push_back({tl, tr});
            if (!in(x + 1, y)) edges.push_back({tr, br});
            if (!in(x, y + 1)) edges.push_back({br, bl});
            if (!in(x - 1, y)) edges.push_back({bl, tl});
        }
    }
    std::unordered_multimap<int, int> from;
    from.reserve(edges.size() * 2);
    for (int i = 0; i < int(edges.size()); ++i) from.emplace(edges[i].first, i);
    std::vector<char> used(edges.size(), 0);
    for (int start = 0; start < int(edges.size()); ++start) {
        if (used[start]) continue;
        QPolygonF loop;
        int e = start;
        while (e >= 0 && !used[e]) {
            used[e] = 1;
            const int a = edges[e].first;
            const QPointF p(a % cw, a / cw);
            // Merge straight runs: keep a corner only where the direction turns
            if (loop.size() >= 2) {
                const QPointF &p1 = loop[loop.size() - 2], &p2 = loop.last();
                if ((p1.x() == p2.x() && p2.x() == p.x()) || (p1.y() == p2.y() && p2.y() == p.y())) loop.last() = p;
                else loop << p;
            } else {
                loop << p;
            }
            const int b = edges[e].second;
            int next = -1;
            auto range = from.equal_range(b);
            for (auto it = range.first; it != range.second; ++it) {
                if (!used[it->second]) { next = it->second; break; }
            }
            e = next;
        }
        if (loop.size() >= 3) {
            loop << loop.first();
            path.addPolygon(loop);
            path.closeSubpath();
        }
    }
    return path;
}

inline QRgb over(QRgb dst, int r, int g, int b, int a)
{
    if (a <= 0) return dst;
    const int inv = 255 - a;
    return qRgba((r * a + 127) / 255 + (qRed(dst) * inv + 127) / 255, (g * a + 127) / 255 + (qGreen(dst) * inv + 127) / 255,
                 (b * a + 127) / 255 + (qBlue(dst) * inv + 127) / 255, a + (qAlpha(dst) * inv + 127) / 255);
}
}

qint64 Change::bytes() const
{
    qint64 n = before.sizeInBytes() + after.sizeInBytes() + whole.image.sizeInBytes();
    for (const Layer &l : layersBefore) n += l.image.sizeInBytes();
    for (const Layer &l : layersAfter) n += l.image.sizeInBytes();
    return n;
}

QString shapeKindId(ShapeKind k)
{
    switch (k) {
    case ShapeKind::Rectangle: return QStringLiteral("rectangle");
    case ShapeKind::Ellipse: return QStringLiteral("ellipse");
    case ShapeKind::Line: return QStringLiteral("line");
    case ShapeKind::Arrow: return QStringLiteral("arrow");
    case ShapeKind::Triangle: return QStringLiteral("triangle");
    case ShapeKind::Diamond: return QStringLiteral("diamond");
    }
    return QStringLiteral("rectangle");
}

ShapeKind shapeKindFromId(const QString &id)
{
    for (ShapeKind k : {ShapeKind::Rectangle, ShapeKind::Ellipse, ShapeKind::Line, ShapeKind::Arrow, ShapeKind::Triangle, ShapeKind::Diamond})
        if (shapeKindId(k) == id) return k;
    return ShapeKind::Rectangle;
}

QString shapeFillId(ShapeFill f)
{
    return f == ShapeFill::Filled ? QStringLiteral("filled") : f == ShapeFill::Both ? QStringLiteral("both") : QStringLiteral("outline");
}

ShapeFill shapeFillFromId(const QString &id)
{
    return id == QLatin1String("filled") ? ShapeFill::Filled : id == QLatin1String("both") ? ShapeFill::Both : ShapeFill::Outline;
}

Document::Document(QObject *parent) : QObject(parent) {}

// ---- the picture ---------------------------------------------------------------------------

int Document::indexOf(quint32 id) const
{
    for (int i = 0; i < m_layers.size(); ++i) if (m_layers[i].id == id) return i;
    return -1;
}

const Layer *Document::layerById(quint32 id) const
{
    const int i = indexOf(id);
    return i >= 0 ? &m_layers[i] : nullptr;
}

Layer *Document::layerPtr(quint32 id)
{
    const int i = indexOf(id);
    return i >= 0 ? &m_layers[i] : nullptr;
}

void Document::setCurrent(int index)
{
    if (index < 0 || index >= m_layers.size() || index == m_current) return;
    if (m_stroking || m_shaping || floating()) return;
    clearPreview();
    m_current = index;
    emit layersChanged();
}

void Document::reset(QSize size, const QColor &background, const QString &layerName)
{
    QList<Layer> list;
    Layer l;
    l.id = newId();
    l.name = layerName;
    l.image = blankLayer(size);
    if (background.isValid() && background.alpha() > 0) l.image.fill(background);
    list << l;
    load(size, list, 0);
}

void Document::load(QSize size, QList<Layer> layers, int current)
{
    m_stroking = m_shaping = m_tidied = false;
    m_float = QImage();
    m_preview = QImage();
    m_before = QImage();
    m_size = size;
    for (Layer &l : layers) {
        if (!l.id) l.id = newId();
        m_nextId = std::max(m_nextId, l.id);
        if (l.image.format() != QImage::Format_ARGB32_Premultiplied) l.image = l.image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    m_layers = layers;
    m_current = std::clamp(current, 0, int(m_layers.size()) - 1);
    m_selHard = m_selMask = QImage();
    m_selOutline = QPainterPath();
    m_selBounds = QRect();
    m_strokeBase = m_strokeMask = m_fillMask = QImage();
    m_composite = QImage();
    m_dirty = QRect(QPoint(), size);
    clearHistory();
    setModified(false);
    emit sizeChanged();
    emit layersChanged();
    emit thumbnailsChanged();
    emit selectionChanged();
    emit floatChanged();
    emit pixelsChanged(QRect(QPoint(), size));
}

void Document::setPath(const QString &path)
{
    if (m_path == path) return;
    m_path = path;
    emit pathChanged();
}

void Document::setModified(bool on)
{
    if (m_modified == on) return;
    m_modified = on;
    emit modifiedChanged();
}

// ---- the picture as shown ----------------------------------------------------------------------

void Document::invalidate(const QRect &rect) { m_dirty |= rect & QRect(QPoint(), m_size); }

void Document::touched(const QRect &rect)
{
    const QRect r = rect & QRect(QPoint(), m_size);
    if (r.isEmpty()) return;
    m_dirty |= r;
    emit pixelsChanged(r);
}

const QImage &Document::composite()
{
    if (m_composite.size() != m_size) {
        m_composite = blankLayer(m_size);
        m_dirty = QRect(QPoint(), m_size);
    }
    const QRect r = m_dirty & m_composite.rect();
    m_dirty = QRect();
    if (r.isEmpty()) return m_composite;
    clearRect(m_composite, r);
    for (const Layer &l : m_layers) {
        if (!l.visible || l.opacity <= 0) continue;
        const QImage &img = (!m_preview.isNull() && l.id == m_previewLayer) ? m_preview : l.image;
        blendLayer(m_composite, img, r, l.blend, float(l.opacity));
    }
    return m_composite;
}

QImage Document::flattened() const
{
    QImage out = blankLayer(m_size);
    for (const Layer &l : m_layers)
        if (l.visible && l.opacity > 0) blendLayer(out, l.image, out.rect(), l.blend, float(l.opacity));
    return out;
}

const QImage &Document::compositeBefore()
{
    if (m_before.isNull()) return composite();
    return m_before;
}

// ---- history -----------------------------------------------------------------------------------

void Document::push(Step step)
{
    if (step.changes.isEmpty()) return;
    m_undo << step;
    m_redo.clear();
    trimHistory();
    setModified(true);
    emit historyChanged();
    emit thumbnailsChanged();
}

qint64 Document::historyBytes() const
{
    qint64 n = 0;
    for (const QList<Step> *list : {&m_undo, &m_redo})
        for (const Step &s : *list) for (const Change &c : s.changes) n += c.bytes();
    return n;
}

void Document::clearHistory()
{
    m_undo.clear();
    m_redo.clear();
    emit historyChanged();
}

void Document::trimHistory()
{
    qint64 total = 0;
    for (const Step &s : m_undo) for (const Change &c : s.changes) total += c.bytes();
    while (m_undo.size() > 1 && (total > kHistoryBytes || m_undo.size() > kHistorySteps)) {
        for (const Change &c : m_undo.first().changes) total -= c.bytes();
        m_undo.removeFirst();
    }
}

void Document::undo()
{
    if (m_undo.isEmpty() || m_stroking || m_shaping || floating()) return;
    clearPreview();
    Step s = m_undo.takeLast();
    for (int i = s.changes.size() - 1; i >= 0; --i) applyChange(s.changes[i], false);
    m_redo << s;
    setModified(true);
    emit historyChanged();
    emit thumbnailsChanged();
}

void Document::redo()
{
    if (m_redo.isEmpty() || m_stroking || m_shaping || floating()) return;
    clearPreview();
    Step s = m_redo.takeLast();
    for (const Change &c : s.changes) applyChange(c, true);
    m_undo << s;
    setModified(true);
    emit historyChanged();
    emit thumbnailsChanged();
}

void Document::putPixels(quint32 id, const QRect &rect, const QImage &pixels)
{
    Layer *l = layerPtr(id);
    if (!l) return;
    copyRect(l->image, pixels, rect, rect.topLeft());
    touched(rect);
}

void Document::applyChange(const Change &c, bool forward)
{
    const QRect all(QPoint(), m_size);
    switch (c.type) {
    case Change::Type::Pixels:
        putPixels(c.layer, c.rect, forward ? c.after : c.before);
        break;
    case Change::Type::Props: {
        Layer *l = layerPtr(c.layer);
        if (!l) break;
        const LayerProps &p = forward ? c.propsAfter : c.propsBefore;
        l->name = p.name; l->visible = p.visible; l->locked = p.locked; l->opacity = p.opacity; l->blend = p.blend;
        touched(all);
        emit layersChanged();
        break;
    }
    case Change::Type::Add:
    case Change::Type::Remove: {
        const bool insert = (c.type == Change::Type::Add) == forward;
        if (insert) {
            m_layers.insert(std::clamp(c.index, 0, int(m_layers.size())), c.whole);
            m_current = std::clamp(c.index, 0, int(m_layers.size()) - 1);
        } else {
            const int i = indexOf(c.whole.id);
            if (i >= 0) m_layers.removeAt(i);
            m_current = std::clamp(c.index - (c.type == Change::Type::Add ? 1 : 0), 0, int(m_layers.size()) - 1);
        }
        touched(all);
        emit layersChanged();
        break;
    }
    case Change::Type::Move: {
        const int from = forward ? c.index : c.toIndex, to = forward ? c.toIndex : c.index;
        if (from >= 0 && from < m_layers.size() && to >= 0 && to < m_layers.size()) {
            m_layers.move(from, to);
            m_current = to;
        }
        touched(all);
        emit layersChanged();
        break;
    }
    case Change::Type::Canvas: {
        m_size = forward ? c.sizeAfter : c.sizeBefore;
        m_layers = forward ? c.layersAfter : c.layersBefore;
        m_current = std::clamp(c.index, 0, int(m_layers.size()) - 1);
        setSelectionRaw(QImage(), QPainterPath());
        m_composite = QImage();
        emit sizeChanged();
        emit layersChanged();
        emit selectionChanged();
        touched(QRect(QPoint(), m_size));
        break;
    }
    case Change::Type::Selection: {
        const bool has = forward ? c.hasSelection : c.hadSelection;
        QImage hard;
        if (has) {
            hard = m_selHard.isNull() ? emptyMask(m_size) : m_selHard.copy();
            if (!c.rect.isEmpty()) copyRect(hard, forward ? c.after : c.before, c.rect, c.rect.topLeft());
        }
        setSelectionRaw(hard, forward ? c.outlineAfter : c.outlineBefore);
        break;
    }
    }
}

// ---- layers ------------------------------------------------------------------------------------

LayerProps Document::propsOf(const Layer &l) { return {l.name, l.visible, l.locked, l.opacity, l.blend}; }

void Document::addLayerWith(const Layer &layer, int index, const QString &label)
{
    Layer l = layer;
    if (!l.id) l.id = newId();
    index = std::clamp(index, 0, int(m_layers.size()));
    Change c;
    c.type = Change::Type::Add;
    c.index = index;
    c.whole = l;
    applyChange(c, true);
    push({label, {c}});
}

void Document::addLayer(const QString &name)
{
    if (m_stroking || floating()) return;
    clearPreview();
    Layer l;
    l.name = name;
    l.image = blankLayer(m_size);
    addLayerWith(l, m_current + 1, tr("New layer"));
}

void Document::copyLayer(const QString &copyName)
{
    const Layer *cur = current();
    if (!cur || m_stroking || floating()) return;
    clearPreview();
    Layer l = *cur;
    l.id = 0;
    l.name = copyName;
    l.locked = false;
    l.image = cur->image.copy();
    addLayerWith(l, m_current + 1, tr("Copy the layer"));
}

bool Document::joinDown()
{
    if (m_current <= 0 || m_stroking || floating()) return false;
    clearPreview();
    const int lowerIndex = m_current - 1;
    const Layer upper = m_layers[m_current];
    const Layer &lower = m_layers[m_current - 1];
    QRect r = alphaBounds(upper.image);
    Step s{tr("Join with the layer below"), {}};
    if (!r.isEmpty() && upper.visible) {
        QImage after = lower.image.copy();
        blendLayer(after, upper.image, r, upper.blend, float(upper.opacity));
        Change px;
        px.type = Change::Type::Pixels;
        px.layer = lower.id;
        px.rect = r;
        px.before = lower.image.copy(r);
        px.after = after.copy(r);
        s.changes << px;
    }
    Change rm;
    rm.type = Change::Type::Remove;
    rm.index = m_current;
    rm.whole = upper;
    s.changes << rm;
    for (const Change &c : s.changes) applyChange(c, true);
    m_current = lowerIndex;
    push(s);
    emit layersChanged();
    return true;
}

bool Document::deleteLayer()
{
    if (m_layers.size() < 2 || m_current < 0 || m_stroking || floating()) return false;
    clearPreview();
    Change c;
    c.type = Change::Type::Remove;
    c.index = m_current;
    c.whole = m_layers[m_current];
    applyChange(c, true);
    m_current = std::clamp(c.index - 1, 0, int(m_layers.size()) - 1);
    push({tr("Delete the layer"), {c}});
    emit layersChanged();
    return true;
}

void Document::moveLayer(int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= m_layers.size() || to >= m_layers.size() || m_stroking || floating()) return;
    clearPreview();
    Change c;
    c.type = Change::Type::Move;
    c.index = from;
    c.toIndex = to;
    applyChange(c, true);
    push({tr("Move the layer"), {c}});
}

void Document::setProps(int index, const LayerProps &props, const QString &label)
{
    if (index < 0 || index >= m_layers.size()) return;
    const LayerProps before = propsOf(m_layers[index]);
    if (before == props) return;
    Change c;
    c.type = Change::Type::Props;
    c.layer = m_layers[index].id;
    c.propsBefore = before;
    c.propsAfter = props;
    applyChange(c, true);
    push({label, {c}});
}

void Document::dragOpacity(int index, qreal opacity, bool done)
{
    if (index < 0 || index >= m_layers.size()) return;
    Layer &l = m_layers[index];
    if (m_dragStartOpacity < 0) m_dragStartOpacity = l.opacity;
    l.opacity = std::clamp(opacity, 0.0, 1.0);
    touched(QRect(QPoint(), m_size));
    emit layersChanged();
    if (!done) return;
    LayerProps after = propsOf(l);
    LayerProps before = after;
    before.opacity = m_dragStartOpacity;
    m_dragStartOpacity = -1;
    if (qFuzzyCompare(before.opacity, after.opacity)) return;
    Change c;
    c.type = Change::Type::Props;
    c.layer = l.id;
    c.propsBefore = before;
    c.propsAfter = after;
    push({tr("Opacity"), {c}});
}

// ---- selection -----------------------------------------------------------------------------------

void Document::setSelectionRaw(const QImage &hard, const QPainterPath &outline)
{
    m_selHard = hard;
    m_selOutline = outline;
    m_selMask = hard.isNull() ? QImage() : featherMask(hard, m_feather);
    m_selBounds = maskBounds(m_selMask);
    m_selHardBounds = hard.isNull() ? QRect() : maskBounds(hard);
    if (!hard.isNull() && m_selBounds.isEmpty()) {
        // Nothing in it: no selection at all
        m_selHard = m_selMask = QImage();
        m_selOutline = QPainterPath();
    }
    emit selectionChanged();
}

Change Document::selectionChange(const QImage &newHard, const QPainterPath &newOutline) const
{
    Change c;
    c.type = Change::Type::Selection;
    c.hadSelection = hasSelection();
    c.hasSelection = !newHard.isNull();
    const QRect oldBounds = m_selHard.isNull() ? QRect() : maskBounds(m_selHard);
    c.rect = oldBounds | maskBounds(newHard);
    if (!c.rect.isEmpty()) {
        c.before = m_selHard.isNull() ? emptyMask(c.rect.size()) : m_selHard.copy(c.rect);
        c.after = newHard.isNull() ? emptyMask(c.rect.size()) : newHard.copy(c.rect);
    }
    c.outlineBefore = m_selOutline;
    c.outlineAfter = newOutline;
    return c;
}

void Document::setFeather(int px)
{
    px = std::clamp(px, 0, 200);
    if (px == m_feather) return;
    m_feather = px;
    if (!m_selHard.isNull()) setSelectionRaw(m_selHard, m_selOutline);
}

void Document::selectRect(const QRect &rect)
{
    const QRect r = rect.normalized() & QRect(QPoint(), m_size);
    if (r.isEmpty()) { deselect(); return; }
    QImage hard = emptyMask(m_size);
    QPainter p(&hard);
    p.fillRect(r, QColor(0, 0, 0, 255));
    p.end();
    QPainterPath outline;
    outline.addRect(r);
    const Change c = selectionChange(hard, outline);
    setSelectionRaw(hard, outline);
    push({tr("Select"), {c}});
}

void Document::selectPolygon(const QPolygonF &polygon)
{
    if (polygon.size() < 3) { deselect(); return; }
    QImage hard = emptyMask(m_size);
    QPainter p(&hard);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 255));
    p.drawPolygon(polygon, Qt::OddEvenFill);
    p.end();
    QPainterPath outline;
    outline.addPolygon(polygon);
    outline.closeSubpath();
    const Change c = selectionChange(hard, outline);
    setSelectionRaw(hard, outline);
    push({tr("Select"), {c}});
}

void Document::selectMask(const QImage &hard, const QString &label)
{
    if (maskBounds(hard).isEmpty()) { deselect(); return; }
    const QPainterPath outline = traceOutline(hard);
    const Change c = selectionChange(hard, outline);
    setSelectionRaw(hard, outline);
    push({label, {c}});
}

void Document::selectAll() { selectRect(QRect(QPoint(), m_size)); }

void Document::deselect()
{
    if (!hasSelection()) return;
    const Change c = selectionChange(QImage(), QPainterPath());
    setSelectionRaw(QImage(), QPainterPath());
    push({tr("Select nothing"), {c}});
}

void Document::invertSelection()
{
    QImage hard;
    QPainterPath outline;
    outline.setFillRule(Qt::OddEvenFill);
    outline.addRect(QRect(QPoint(), m_size));
    if (m_selHard.isNull()) {
        hard = emptyMask(m_size);
        hard.fill(255);
    } else {
        hard = m_selHard.copy();
        invertMask(hard);
        outline.addPath(m_selOutline);
    }
    const Change c = selectionChange(hard, outline);
    setSelectionRaw(hard, outline);
    push({tr("Everything else"), {c}});
}

// ---- painting ------------------------------------------------------------------------------------

QString Document::paintBlocker() const
{
    const Layer *l = current();
    if (!l) return QStringLiteral("none");
    if (l->locked) return QStringLiteral("locked");
    if (!l->visible) return QStringLiteral("hidden");
    return {};
}

void Document::layStroke(const QRect &rect)
{
    Layer &l = m_layers[m_current];
    const QRect r = rect & l.image.rect();
    if (r.isEmpty()) return;
    const int cr = m_strokeColour.red(), cg = m_strokeColour.green(), cb = m_strokeColour.blue();
    const int fr = m_fillColour.red(), fg = m_fillColour.green(), fb = m_fillColour.blue();
    const int op = int(std::clamp(m_strokeOpacity, 0.0, 1.0) * 255 + 0.5);
    const bool hasFill = !m_fillMask.isNull();
    for (int y = r.top(); y <= r.bottom(); ++y) {
        const QRgb *base = reinterpret_cast<const QRgb *>(m_strokeBase.constScanLine(y));
        QRgb *out = reinterpret_cast<QRgb *>(l.image.scanLine(y));
        const uchar *ms = m_strokeMask.constScanLine(y);
        const uchar *mf = hasFill ? m_fillMask.constScanLine(y) : nullptr;
        const uchar *sel = m_selMask.isNull() ? nullptr : m_selMask.constScanLine(y);
        for (int x = r.left(); x <= r.right(); ++x) {
            QRgb px = base[x];
            const int s = sel ? sel[x] : 255;
            if (s) {
                if (m_eraser) {
                    const int k = ms[x] * op / 255 * s / 255;
                    if (k) {
                        const int keep = 255 - k;
                        px = qRgba(qRed(px) * keep / 255, qGreen(px) * keep / 255, qBlue(px) * keep / 255, qAlpha(px) * keep / 255);
                    }
                } else {
                    if (mf && mf[x]) px = over(px, fr, fg, fb, mf[x] * op / 255 * s / 255 * m_fillColour.alpha() / 255);
                    if (ms[x]) px = over(px, cr, cg, cb, ms[x] * op / 255 * s / 255 * m_strokeColour.alpha() / 255);
                }
            }
            out[x] = px;
        }
    }
}

bool Document::beginStroke(const BrushSettings &brush, const QColor &colour, bool eraser, QPointF at, qreal pressure, bool hasPressure)
{
    if (m_stroking || m_shaping || floating() || !paintBlocker().isEmpty()) return false;
    clearPreview();
    m_stroking = true;
    m_tidied = false;
    m_brush = brush;
    m_strokeColour = colour;
    m_fillColour = colour;
    m_strokeOpacity = brush.opacity;
    m_eraser = eraser;
    m_strokeBase = m_layers[m_current].image.copy();
    if (m_strokeMask.size() != m_size) m_strokeMask = emptyMask(m_size);
    else m_strokeMask.fill(0);
    m_fillMask = QImage();
    m_engine.begin(&m_strokeMask, brush, at, pressure, hasPressure);
    const QRect r = m_engine.dirty();
    layStroke(r);
    touched(r);
    return true;
}

void Document::strokeTo(QPointF at, qreal pressure)
{
    if (!m_stroking || m_tidied) return;
    const QRect r = m_engine.moveTo(at, pressure);
    layStroke(r);
    touched(r);
}

void Document::endStroke()
{
    if (!m_stroking) return;
    Layer &l = m_layers[m_current];
    Step steps[2];
    int count = 0;
    if (m_tidied) {
        // Two steps: the rough stroke, then its tidying, so one undo brings the rough one back
        Change rough;
        rough.type = Change::Type::Pixels;
        rough.layer = l.id;
        rough.rect = m_roughRect;
        rough.before = m_strokeBase.copy(m_roughRect);
        rough.after = m_rough;
        steps[count++] = {m_eraser ? tr("Erase") : tr("Brush stroke"), {rough}};
        const QRect u = (m_roughRect | m_shapeRect) & l.image.rect();
        QImage roughLayer = m_strokeBase.copy(u);
        copyRect(roughLayer, m_rough, m_roughRect.translated(-u.topLeft()), m_roughRect.topLeft() - u.topLeft());
        Change tidy;
        tidy.type = Change::Type::Pixels;
        tidy.layer = l.id;
        tidy.rect = u;
        tidy.before = roughLayer;
        tidy.after = l.image.copy(u);
        steps[count++] = {tr("Tidy shape"), {tidy}};
    } else {
        const QRect r = m_engine.finish();
        layStroke(r);
        touched(r);
        const QRect all = m_engine.dirty() & l.image.rect();
        if (!all.isEmpty()) {
            Change c;
            c.type = Change::Type::Pixels;
            c.layer = l.id;
            c.rect = all;
            c.before = m_strokeBase.copy(all);
            c.after = l.image.copy(all);
            steps[count++] = {m_eraser ? tr("Erase") : tr("Brush stroke"), {c}};
        }
    }
    m_stroking = false;
    m_tidied = false;
    m_strokeBase = QImage();
    m_rough = QImage();
    m_fillMask = QImage();
    for (int i = 0; i < count; ++i) push(steps[i]);
}

QRect Document::shapeIntoMasks(const QPainterPath &path, bool closed, const BrushSettings &brush, ShapeFill fill, qreal pressure)
{
    QRect r;
    if (closed && fill != ShapeFill::Outline) {
        if (m_fillMask.size() != m_size) m_fillMask = emptyMask(m_size);
        QPainter p(&m_fillMask);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 255));
        p.drawPath(path);
        p.end();
        r |= path.boundingRect().toAlignedRect().adjusted(-2, -2, 2, 2);
    }
    if (fill != ShapeFill::Filled || !closed) {
        StrokeEngine e;
        const QList<QPolygonF> parts = path.toSubpathPolygons();
        for (const QPolygonF &part : parts) {
            if (part.isEmpty()) continue;
            e.begin(&m_strokeMask, brush, part.first(), pressure, false);
            QList<QPointF> pts(part.begin(), part.end());
            r |= e.stampPath(pts, pressure);
            r |= e.dirty();
        }
    }
    return r & QRect(QPoint(), m_size);
}

bool Document::tidyStroke(const ZirahDraw::Shapes::Result &shape, ShapeFill fill, const QColor &fillColour)
{
    if (!m_stroking || m_tidied || !shape.recognized || m_eraser) return false;
    Layer &l = m_layers[m_current];
    // Finish the rough stroke and keep it, for the first undo step
    const QRect last = m_engine.finish();
    layStroke(last);
    m_roughRect = m_engine.dirty() & l.image.rect();
    if (m_roughRect.isEmpty()) return false;
    m_rough = l.image.copy(m_roughRect);
    // The clean shape, in the same brush and colour
    bool closed = false;
    const QPainterPath path = tidyPath(shape, m_brush.size, &closed);
    m_strokeMask.fill(0);
    m_fillMask = QImage();
    if (fill == ShapeFill::Filled) m_fillColour = m_strokeColour;
    else m_fillColour = fillColour.isValid() ? fillColour : m_strokeColour;
    // Filled alone has no outline: the fill takes the brush's colour
    m_shapeRect = shapeIntoMasks(path, closed, m_brush, closed ? fill : ShapeFill::Outline, m_engine.meanPressure());
    const QRect u = m_roughRect | m_shapeRect;
    layStroke(u);
    touched(u);
    m_tidied = true;
    return true;
}

void Document::previewShape(ShapeKind kind, QPointF from, QPointF to, const BrushSettings &brush, ShapeFill fill, const QColor &stroke,
                            const QColor &fillColour)
{
    if (!m_shaping) {
        if (m_stroking || floating() || !paintBlocker().isEmpty()) return;
        clearPreview();
        m_shaping = true;
        m_strokeBase = m_layers[m_current].image.copy();
        m_strokeMask = emptyMask(m_size);
        m_fillMask = QImage();
        m_roughRect = QRect();   // the union of every preview, for the undo patch
        m_shapeRect = QRect();
        m_eraser = false;
    }
    m_brush = brush;
    m_strokeColour = stroke;
    m_fillColour = fill == ShapeFill::Filled ? stroke : fillColour;
    m_strokeOpacity = brush.opacity;
    const QRect old = m_shapeRect;
    clearRect(m_strokeMask, old);
    if (!m_fillMask.isNull()) clearRect(m_fillMask, old);
    bool closed = false;
    const QPainterPath path = shapePath(kind, from, to, brush.size, &closed);
    m_shapeRect = shapeIntoMasks(path, closed, brush, fill, 1.0);
    m_roughRect |= m_shapeRect;
    layStroke(old | m_shapeRect);
    touched(old | m_shapeRect);
}

void Document::commitShape()
{
    if (!m_shaping) return;
    Layer &l = m_layers[m_current];
    const QRect r = m_roughRect & l.image.rect();
    m_shaping = false;
    if (!r.isEmpty()) {
        Change c;
        c.type = Change::Type::Pixels;
        c.layer = l.id;
        c.rect = r;
        c.before = m_strokeBase.copy(r);
        c.after = l.image.copy(r);
        push({tr("Shape"), {c}});
    }
    m_strokeBase = QImage();
    m_fillMask = QImage();
}

void Document::cancelShape()
{
    if (!m_shaping) return;
    Layer &l = m_layers[m_current];
    copyRect(l.image, m_strokeBase, m_roughRect);
    touched(m_roughRect);
    m_shaping = false;
    m_strokeBase = QImage();
    m_fillMask = QImage();
}

namespace
{
Change pixelsChange(quint32 id, const QRect &r, const QImage &before, const QImage &after)
{
    Change c;
    c.type = Change::Type::Pixels;
    c.layer = id;
    c.rect = r;
    c.before = before.copy(r);
    c.after = after.copy(r);
    return c;
}
}

bool Document::fillAt(QPoint at, const QColor &colour, int tolerance, qreal opacity)
{
    if (m_stroking || m_shaping || floating() || !paintBlocker().isEmpty()) return false;
    if (!QRect(QPoint(), m_size).contains(at)) return false;
    if (hasSelection() && m_selMask.constScanLine(at.y())[at.x()] == 0) return false;   // outside the selection
    clearPreview();
    // The area you see: the picture as shown decides where the paint runs
    const QImage area = floodMask(composite(), at, tolerance, Reach::Contiguous);
    const QRect r = maskBounds(area);
    if (r.isEmpty()) return false;
    Layer &l = m_layers[m_current];
    m_strokeBase = l.image.copy();
    m_strokeMask = area;
    m_fillMask = QImage();
    m_strokeColour = colour;
    m_strokeOpacity = opacity;
    m_eraser = false;
    layStroke(r);
    touched(r);
    push({tr("Fill"), {pixelsChange(l.id, r, m_strokeBase, l.image)}});
    m_strokeBase = QImage();
    m_strokeMask = emptyMask(m_size);
    return true;
}

bool Document::drawText(QPointF topLeft, const QString &text, const QFont &font, const QColor &colour)
{
    if (text.trimmed().isEmpty() || m_stroking || m_shaping || floating() || !paintBlocker().isEmpty()) return false;
    clearPreview();
    Layer &l = m_layers[m_current];
    m_strokeBase = l.image.copy();
    m_strokeMask = emptyMask(m_size);
    m_fillMask = QImage();
    QPainter p(&m_strokeMask);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setRenderHint(QPainter::Antialiasing);
    p.setFont(font);
    p.setPen(QColor(0, 0, 0, 255));
    const QFontMetricsF fm(font);
    QRectF bounds;
    const QStringList lines = text.split(QLatin1Char('\n'));
    qreal y = topLeft.y();
    for (const QString &line : lines) {
        const QRectF lineRect(topLeft.x(), y, std::max(1.0, fm.horizontalAdvance(line)) + fm.averageCharWidth(), fm.height());
        p.drawText(lineRect, Qt::AlignLeft | Qt::AlignTop, line);
        bounds |= lineRect;
        y += fm.lineSpacing();
    }
    p.end();
    const QRect r = bounds.toAlignedRect().adjusted(-2, -2, 2, 2) & l.image.rect();
    m_strokeColour = colour;
    m_strokeOpacity = 1;
    m_eraser = false;
    layStroke(r);
    touched(r);
    push({tr("Text"), {pixelsChange(l.id, r, m_strokeBase, l.image)}});
    m_strokeBase = QImage();
    return true;
}

bool Document::fillSelection(const QColor &colour)
{
    if (!hasSelection() || m_stroking || m_shaping || floating() || !paintBlocker().isEmpty()) return false;
    clearPreview();
    Layer &l = m_layers[m_current];
    const QRect r = m_selBounds;
    m_strokeBase = l.image.copy();
    m_strokeMask = emptyMask(m_size);
    QPainter p(&m_strokeMask);
    p.fillRect(r, QColor(0, 0, 0, 255));
    p.end();
    m_fillMask = QImage();
    m_strokeColour = colour;
    m_strokeOpacity = 1;
    m_eraser = false;
    layStroke(r);
    touched(r);
    push({tr("Fill"), {pixelsChange(l.id, r, m_strokeBase, l.image)}});
    m_strokeBase = QImage();
    return true;
}

bool Document::clearSelection()
{
    if (!hasSelection() || m_stroking || m_shaping || floating() || !paintBlocker().isEmpty()) return false;
    clearPreview();
    Layer &l = m_layers[m_current];
    const QRect r = m_selBounds;
    m_strokeBase = l.image.copy();
    m_strokeMask = emptyMask(m_size);
    QPainter p(&m_strokeMask);
    p.fillRect(r, QColor(0, 0, 0, 255));
    p.end();
    m_fillMask = QImage();
    m_strokeOpacity = 1;
    m_eraser = true;
    layStroke(r);
    touched(r);
    m_eraser = false;
    push({tr("Clear"), {pixelsChange(l.id, r, m_strokeBase, l.image)}});
    m_strokeBase = QImage();
    return true;
}

QImage Document::copySelection() const
{
    const Layer *l = current();
    if (!l) return {};
    if (!hasSelection()) return l->image.copy();
    const QRect r = m_selBounds;
    QImage out = l->image.copy(r);
    for (int y = 0; y < r.height(); ++y) {
        QRgb *o = reinterpret_cast<QRgb *>(out.scanLine(y));
        const uchar *m = m_selMask.constScanLine(y + r.top()) + r.left();
        for (int x = 0; x < r.width(); ++x) {
            const int k = m[x];
            if (k == 255) continue;
            o[x] = qRgba(qRed(o[x]) * k / 255, qGreen(o[x]) * k / 255, qBlue(o[x]) * k / 255, qAlpha(o[x]) * k / 255);
        }
    }
    return out;
}

QPoint Document::copyOrigin() const { return hasSelection() ? m_selBounds.topLeft() : QPoint(); }

void Document::pasteAsLayer(const QImage &picture, QPoint at, const QString &name)
{
    if (picture.isNull() || m_stroking || floating()) return;
    clearPreview();
    Layer l;
    l.name = name;
    l.image = blankLayer(m_size);
    QPainter p(&l.image);
    p.drawImage(at, picture.convertToFormat(QImage::Format_ARGB32_Premultiplied));
    p.end();
    addLayerWith(l, m_current + 1, tr("Paste"));
}

bool Document::crop(const QRect &rect)
{
    const QRect r = rect.normalized() & QRect(QPoint(), m_size);
    if (r.isEmpty() || r.size() == m_size || m_stroking || floating()) return false;
    clearPreview();
    Change c;
    c.type = Change::Type::Canvas;
    c.sizeBefore = m_size;
    c.sizeAfter = r.size();
    c.layersBefore = m_layers;
    c.index = m_current;
    for (Layer l : m_layers) {
        l.image = l.image.copy(r);
        c.layersAfter << l;
    }
    Step s{tr("Crop"), {}};
    if (hasSelection()) s.changes << selectionChange(QImage(), QPainterPath());
    for (const Change &ch : s.changes) applyChange(ch, true);
    applyChange(c, true);
    s.changes << c;
    push(s);
    return true;
}

QColor Document::colourAt(QPoint at, bool allLayers)
{
    if (!QRect(QPoint(), m_size).contains(at)) return {};
    QRgb p;
    if (allLayers) {
        p = composite().pixel(at);
    } else {
        const Layer *l = current();
        if (!l) return {};
        p = l->image.pixel(at);
    }
    const QRgb u = unpremultiplied(p);
    return QColor(qRed(u), qGreen(u), qBlue(u), qAlpha(u));
}

// ---- floating pixels ------------------------------------------------------------------------------

bool Document::lift()
{
    if (floating()) return true;
    if (m_stroking || m_shaping || !paintBlocker().isEmpty()) return false;
    clearPreview();
    Layer &l = m_layers[m_current];
    const QRect src = hasSelection() ? m_selBounds : alphaBounds(l.image);
    if (src.isEmpty()) return false;
    m_floatBase = l.image.copy();
    m_float = QImage(src.size(), QImage::Format_ARGB32_Premultiplied);
    for (int y = src.top(); y <= src.bottom(); ++y) {
        QRgb *px = reinterpret_cast<QRgb *>(l.image.scanLine(y));
        QRgb *f = reinterpret_cast<QRgb *>(m_float.scanLine(y - src.top()));
        const uchar *m = m_selMask.isNull() ? nullptr : m_selMask.constScanLine(y);
        for (int x = src.left(); x <= src.right(); ++x) {
            const int k = m ? m[x] : 255;
            const QRgb p = px[x];
            f[x - src.left()] = k == 255 ? p : qRgba(qRed(p) * k / 255, qGreen(p) * k / 255, qBlue(p) * k / 255, qAlpha(p) * k / 255);
            const int keep = 255 - k;
            px[x] = keep == 0 ? 0 : qRgba(qRed(p) * keep / 255, qGreen(p) * keep / 255, qBlue(p) * keep / 255, qAlpha(p) * keep / 255);
        }
    }
    m_floatSource = src;
    m_floatTransform = QTransform();
    m_floatHadSelection = hasSelection();
    m_floatHard = m_selHard;
    m_floatOutline = m_selOutline;
    touched(src);
    emit floatChanged();
    return true;
}

void Document::setFloatTransform(const QTransform &t)
{
    if (!floating()) return;
    const QRect old = m_floatTransform.mapRect(QRectF(m_floatSource)).toAlignedRect();
    m_floatTransform = t;
    const QRect now = t.mapRect(QRectF(m_floatSource)).toAlignedRect();
    emit pixelsChanged((old | now).adjusted(-2, -2, 2, 2));
    emit floatChanged();
}

void Document::dropFloat(bool keep, const QString &label)
{
    if (!floating()) return;
    Layer &l = m_layers[m_current];
    if (!keep || m_floatTransform.isIdentity()) {
        l.image = m_floatBase;
        const QRect old = m_floatTransform.mapRect(QRectF(m_floatSource)).toAlignedRect();
        m_float = m_floatBase = QImage();
        touched(m_floatSource | old);
        emit floatChanged();
        return;
    }
    QPainter p(&l.image);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setRenderHint(QPainter::Antialiasing);
    p.setTransform(m_floatTransform);
    p.drawImage(m_floatSource.topLeft(), m_float);
    p.end();
    const QRect dest = m_floatTransform.mapRect(QRectF(m_floatSource)).toAlignedRect().adjusted(-1, -1, 1, 1);
    const QRect u = (m_floatSource | dest) & l.image.rect();
    Step s{label, {}};
    if (!u.isEmpty()) s.changes << pixelsChange(l.id, u, m_floatBase, l.image);
    if (m_floatHadSelection) {
        // The selection moves and turns with what it held
        QImage hard = emptyMask(m_size);
        QPainter mp(&hard);
        mp.setRenderHint(QPainter::SmoothPixmapTransform);
        mp.setTransform(m_floatTransform);
        mp.drawImage(0, 0, m_floatHard);
        mp.end();
        QPainterPath outline = m_floatTransform.map(m_floatOutline);
        s.changes << selectionChange(hard, outline);
        setSelectionRaw(hard, outline);
    }
    m_float = m_floatBase = m_floatHard = QImage();
    m_floatOutline = QPainterPath();
    touched(u);
    emit floatChanged();
    push(s);
}

// ---- adjustments and filters ------------------------------------------------------------------------

QRect Document::workRect() const { return hasSelection() ? m_selBounds : QRect(QPoint(), m_size); }

void Document::setPreview(const QImage &layerImage)
{
    const Layer *l = current();
    if (!l || layerImage.size() != m_size) return;
    if (m_preview.isNull()) {
        m_before = composite().copy();
    }
    m_preview = layerImage;
    m_previewLayer = l->id;
    touched(workRect());
}

void Document::clearPreview()
{
    if (m_preview.isNull()) return;
    m_preview = QImage();
    m_before = QImage();
    touched(workRect());
}

bool Document::applyPreview(const QString &label)
{
    if (m_preview.isNull()) return false;
    Layer *l = layerPtr(m_previewLayer);
    if (!l) { clearPreview(); return false; }
    const QRect r = workRect();
    const Change c = pixelsChange(l->id, r, l->image, m_preview);
    l->image = m_preview;
    m_preview = QImage();
    m_before = QImage();
    touched(r);
    push({label, {c}});
    return true;
}

QImage Document::adjustedLayer(const Adjust &a) const
{
    const Layer *l = current();
    if (!l) return {};
    const QRect r = workRect();
    QImage after = adjusted(l->image, a, r);
    if (!hasSelection()) return after;
    QImage out = l->image.copy();
    mixThroughMask(out, l->image, after, m_selMask, r);
    return out;
}

QImage Document::filteredLayer(Filter f, int strength) const
{
    const Layer *l = current();
    if (!l) return {};
    const QRect r = workRect();
    QImage after = filtered(l->image, f, strength, r, r.topLeft());
    if (!hasSelection()) return after;
    QImage out = l->image.copy();
    mixThroughMask(out, l->image, after, m_selMask, r);
    return out;
}

// ---- shapes --------------------------------------------------------------------------------------------

namespace
{
void addArrowHead(QPainterPath &path, QPointF tip, QPointF from, qreal width)
{
    const QPointF d = tip - from;
    const qreal len = std::hypot(d.x(), d.y());
    if (len < 1e-6) return;
    const qreal head = std::max(14.0, width * 3.2);
    const qreal a = std::atan2(d.y(), d.x());
    const qreal spread = 28 * M_PI / 180;
    path.moveTo(tip - QPointF(std::cos(a - spread), std::sin(a - spread)) * head);
    path.lineTo(tip);
    path.lineTo(tip - QPointF(std::cos(a + spread), std::sin(a + spread)) * head);
}
}

QPainterPath tidyPath(const ZirahDraw::Shapes::Result &shape, qreal width, bool *closed)
{
    using ZirahDraw::Kind;
    ZirahDraw::Mark m;
    m.kind = shape.kind;
    m.points = shape.points;
    m.rotation = shape.rotation;
    QPainterPath p;
    bool isClosed = true;
    switch (shape.kind) {
    case Kind::Rect: p.addRect(ZirahDraw::boxRect(m)); break;
    case Kind::Ellipse: p.addEllipse(ZirahDraw::boxRect(m)); break;
    case Kind::Line:
        isClosed = false;
        if (m.points.size() >= 2) { p.moveTo(m.points[0]); p.lineTo(m.points[1]); }
        break;
    case Kind::Arrow: {
        isClosed = false;
        if (m.points.size() < 2) break;
        p.moveTo(m.points[0]);
        QPointF from = m.points[0];
        if (ZirahDraw::arrowCurved(m)) {
            const QPointF c = ZirahDraw::arrowControl(m);
            p.quadTo(c, m.points[1]);
            from = c;
        } else {
            p.lineTo(m.points[1]);
        }
        addArrowHead(p, m.points[1], from, width);
        break;
    }
    case Kind::Triangle:
    case Kind::Diamond:
        if (!m.points.isEmpty()) {
            p.addPolygon(QPolygonF(m.points));
            p.closeSubpath();
        }
        break;
    default:
        isClosed = false;
        break;
    }
    if (closed) *closed = isClosed;
    return ZirahDraw::markTransform(m).map(p);
}

QPainterPath shapePath(ShapeKind kind, QPointF from, QPointF to, qreal width, bool *closed)
{
    const QRectF r = QRectF(from, to).normalized();
    QPainterPath p;
    bool isClosed = true;
    switch (kind) {
    case ShapeKind::Rectangle: p.addRect(r); break;
    case ShapeKind::Ellipse: p.addEllipse(r); break;
    case ShapeKind::Line: isClosed = false; p.moveTo(from); p.lineTo(to); break;
    case ShapeKind::Arrow: isClosed = false; p.moveTo(from); p.lineTo(to); addArrowHead(p, to, from, width); break;
    case ShapeKind::Triangle:
        p.moveTo(r.center().x(), r.top()); p.lineTo(r.right(), r.bottom()); p.lineTo(r.left(), r.bottom()); p.closeSubpath();
        break;
    case ShapeKind::Diamond:
        p.moveTo(r.center().x(), r.top()); p.lineTo(r.right(), r.center().y()); p.lineTo(r.center().x(), r.bottom());
        p.lineTo(r.left(), r.center().y()); p.closeSubpath();
        break;
    }
    if (closed) *closed = isClosed;
    return p;
}

QList<QPointF> pathPoints(const QPainterPath &path, qreal step)
{
    QList<QPointF> out;
    const qreal len = path.length();
    if (len <= 0) return out;
    const int n = std::max(2, int(len / std::max(0.5, step)));
    for (int i = 0; i <= n; ++i) out << path.pointAtPercent(path.percentAtLength(len * i / n));
    return out;
}
}
