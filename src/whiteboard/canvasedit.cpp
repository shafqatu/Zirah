// The canvas's editing commands: style, order, group, lock, align, the
// clipboard, words, mind maps, pictures, library shapes and frames.
#include "canvas.h"
#include "oldnames.h"
#include "clippicture.h"

#include "mermaidboard.h"
#include "roughpen.h"

#include <QBuffer>
#include <QClipboard>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QLineF>
#include <QMimeData>
#include <QPainter>
#include <QUrl>
#include <algorithm>
#include <cmath>

namespace Wb
{
namespace
{
const char *kMime = "application/x-zirah-board";

QColor colourOf(const QVariant &v, const QColor &fallback)
{
    const QColor c = QColor::fromString(v.toString());
    return c.isValid() ? c : fallback;
}

// The mind map's first-level colours, in turn
const QList<QColor> &branchColours()
{
    static const QList<QColor> c = {QColor(0xBF, 0xDB, 0xFE), QColor(0xBB, 0xF7, 0xD0), QColor(0xFE, 0xCA, 0xCA),
                                    QColor(0xE9, 0xD5, 0xFF), QColor(0xFD, 0xE6, 0x8A), QColor(0xE2, 0xE8, 0xF0)};
    return c;
}
}

// ---- style ------------------------------------------------------------------------------

void Canvas::setStyle(const QString &key, const QVariant &value)
{
    if (!m_board) return;
    // The next shapes take it too
    if (m_defaults.contains(key)) {
        QVariantMap d = m_defaults;
        QString k = key;
        // Pens keep their own colour and width
        if (m_sel.isEmpty() && (m_tool == "pen" || m_tool == "highlighter")) {
            if (key == "stroke") k = m_tool == "pen" ? "penColour" : "hlColour";
            if (key == "width") k = m_tool == "pen" ? "penWidth" : "hlWidth";
        }
        d.insert(k, value);
        setDefaults(d);
    }
    if (m_sel.isEmpty()) return;
    m_board->begin();
    for (int id : m_sel) {
        const Element *cur = m_board->find(id);
        if (!cur || cur->locked) continue;
        const Type t = cur->type;
        Element *e = m_board->edit(id);
        const QString v = value.toString();
        if (key == "style") e->sketchy = v != "normal";
        else if (key == "rough") e->rough = roughFor(v);
        else if (key == "stroke" && t != Type::Picture && t != Type::Frame) {
            if (t == Type::Sticky) continue;
            e->stroke = colourOf(value, e->stroke);
        } else if (key == "fill" && (canFill(t) || t == Type::Sticky)) {
            e->fill = colourOf(value, e->fill);
            if (t == Type::Sticky) e->stroke = Renderer::ink(e->fill, false).lightnessF() < 0.5 ? QColor(Qt::white) : QColor(0x3F, 0x2D, 0x00);
            if (t == Type::Sticky && (e->fill.lightnessF() > 0.97)) e->stroke = QColor(Qt::black);
        } else if (key == "stickyColour" && t == Type::Sticky) {
            e->fill = colourOf(value, e->fill);
            e->stroke = e->fill.lightnessF() > 0.97 ? QColor(Qt::black)
                      : (e->fill.lightnessF() < 0.3 ? QColor(Qt::white) : QColor(0x3F, 0x2D, 0x00));
        } else if (key == "fillKind" && canFill(t)) {
            e->fillKind = v == "solid" ? Fill::Solid : v == "hatched" ? Fill::Hatched : Fill::None;
        } else if (key == "width") {
            if (t == Type::Pen) e->width = penWidthFor(v);
            else if (t == Type::Highlighter) e->width = penWidthFor(v) * 5;
            else if (t != Type::Text && t != Type::Picture && t != Type::Frame && t != Type::Sticky) e->width = widthFor(v);
        } else if (key == "dash") e->dash = v == "dashed" ? Dash::Dashed : v == "dotted" ? Dash::Dotted : Dash::Solid;
        else if (key == "corners") e->round = v == "round";
        else if (key == "opacity") e->opacity = std::clamp(value.toDouble() / 100.0, 0.05, 1.0);
        else if (key == "text" && takesLabel(t)) { e->hand = v != "normal"; fitText(*e); }
        else if (key == "size" && takesLabel(t)) { e->fontSize = sizeFor(v); fitText(*e); }
        else if (key == "ends" && t == Type::Arrow) e->ends = v == "none" ? Ends::None : v == "both" ? Ends::Both : Ends::End;
        else if (key == "jumps" && isLinear(t)) e->jumps = v == "on";
        else if (key == "path" && isLinear(t)) {
            e->curved = v == "curved";
            e->elbow = v == "elbow";
            if (e->elbow) e->bend = 0;
            if (!e->curved) e->bend = 0;   // Straight takes out a bow from the middle handle too
        }
    }
    m_board->commit();
    emit selectionChanged();
    update();
}

// ---- undo, delete, duplicate ------------------------------------------------------------------

void Canvas::undo()
{
    if (!m_board) return;
    if (m_editingId) cancelEdit();
    if (m_cropId) endCrop();
    m_board->undo();
    pruneSelection();
}

void Canvas::keepAsDrawn()
{
    // Only while the tidying is still the last thing done
    if (!m_board || m_detectedStep < 0 || m_board->undoDepth() != m_detectedStep) return;
    m_detectedStep = -1;
    m_recentLine = Recent();
    undo();
}

void Canvas::redo()
{
    if (!m_board) return;
    if (m_editingId) cancelEdit();
    m_board->redo();
    pruneSelection();
}

void Canvas::deleteSelected()
{
    if (!m_board || m_sel.isEmpty()) return;
    QList<int> gone;
    for (int id : m_sel) {
        const Element *e = m_board->find(id);
        if (!e || e->locked) continue;
        gone << id;
        // A mind map idea takes its branches with it
        gone << m_board->descendants(id);
    }
    if (gone.isEmpty()) return;
    if (m_cropId) endCrop();
    m_board->begin();
    m_board->remove(removeWithText(gone));
    m_board->commit();
    setSelection({});
}

void Canvas::duplicate()
{
    if (!m_board || m_sel.isEmpty()) return;
    const QList<int> copies = m_board->paste(m_board->toJson(QSet<int>(m_sel.begin(), m_sel.end())), QPointF(16, 16));
    setSelection(copies);
}

// ---- group, lock, order, align -----------------------------------------------------------------

void Canvas::group()
{
    if (!m_board || m_sel.size() < 2) return;
    const int g = m_board->newGroupId();
    m_board->begin();
    for (int id : m_sel) m_board->edit(id)->group = g;
    m_board->commit();
    emitSelection();
}

void Canvas::ungroup()
{
    if (!m_board || m_sel.isEmpty()) return;
    m_board->begin();
    for (int id : m_sel)
        if (const Element *e = m_board->find(id); e && e->group) m_board->edit(id)->group = 0;
    m_board->commit();
    emitSelection();
}

void Canvas::toggleLock()
{
    if (!m_board || m_sel.isEmpty()) return;
    const bool lock = !selectionLocked();
    m_board->begin();
    for (int id : m_sel) m_board->edit(id)->locked = lock;
    m_board->commit();
    if (m_cropId) endCrop();
    emitSelection();
    update();
}

void Canvas::bringToFront() { if (m_board && !m_sel.isEmpty()) { m_board->begin(); m_board->toFront(m_sel); m_board->commit(); pruneSelection(); } }
void Canvas::sendToBack() { if (m_board && !m_sel.isEmpty()) { m_board->begin(); m_board->toBack(m_sel); m_board->commit(); pruneSelection(); } }
void Canvas::bringForward() { if (m_board && !m_sel.isEmpty()) { m_board->begin(); m_board->forward(m_sel); m_board->commit(); pruneSelection(); } }
void Canvas::sendBackward() { if (m_board && !m_sel.isEmpty()) { m_board->begin(); m_board->backward(m_sel); m_board->commit(); pruneSelection(); } }

void Canvas::align(const QString &how)
{
    if (!m_board || m_sel.size() < 2) return;
    // Groups move as one
    struct Unit { QList<int> ids; QRectF r; };
    QList<Unit> units;
    QHash<int, int> byGroup;     // a group's id, or minus a whole diagram's
    for (int id : m_sel) {
        const Element *e = m_board->find(id);
        if (!e || e->locked) continue;
        QRectF r = isLinear(e->type) ? QPolygonF(linearPath(*e)).boundingRect() : corners(*e).boundingRect();
        const int d = diagramOf(id);
        const int key = d && m_sel.contains(d) ? -d : e->group;
        if (e->type == Type::Mermaid) r = QRectF();   // its shapes say where it is
        if (key && byGroup.contains(key)) {
            Unit &u = units[byGroup.value(key)];
            u.ids << id;
            if (!r.isNull()) u.r = u.r.isNull() ? r : u.r.united(r);
        } else {
            if (key) byGroup.insert(key, units.size());
            units << Unit{{id}, r};
        }
    }
    if (units.size() < 2) return;
    QRectF all;
    for (const Unit &u : units) all = all.isNull() ? u.r : all.united(u.r);
    QHash<int, QPointF> shift;   // unit index → how far
    if (how == "hspread" || how == "vspread") {
        if (units.size() < 3) return;
        const bool h = how == "hspread";
        QList<int> order;
        for (int i = 0; i < units.size(); ++i) order << i;
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            return h ? units[a].r.center().x() < units[b].r.center().x() : units[a].r.center().y() < units[b].r.center().y();
        });
        qreal used = 0;
        for (const Unit &u : units) used += h ? u.r.width() : u.r.height();
        const qreal gap = ((h ? all.width() : all.height()) - used) / (units.size() - 1);
        qreal at = h ? all.left() : all.top();
        for (int i : order) {
            const QRectF &r = units[i].r;
            shift.insert(i, h ? QPointF(at - r.left(), 0) : QPointF(0, at - r.top()));
            at += (h ? r.width() : r.height()) + gap;
        }
    } else {
        for (int i = 0; i < units.size(); ++i) {
            const QRectF &r = units[i].r;
            QPointF d;
            if (how == "left") d.setX(all.left() - r.left());
            else if (how == "right") d.setX(all.right() - r.right());
            else if (how == "hcentre") d.setX(all.center().x() - r.center().x());
            else if (how == "top") d.setY(all.top() - r.top());
            else if (how == "bottom") d.setY(all.bottom() - r.bottom());
            else if (how == "vcentre") d.setY(all.center().y() - r.center().y());
            shift.insert(i, d);
        }
    }
    m_board->begin();
    for (int i = 0; i < units.size(); ++i) {
        const QPointF d = shift.value(i);
        if (d.isNull()) continue;
        for (int id : units[i].ids) {
            Element *e = m_board->edit(id);
            if (isBoxType(e->type)) e->box.translate(d);
            else {
                for (QPointF &p : e->points) p += d;
                fitBoxToPoints(*e);
            }
            if (e->type == Type::Mermaid) shiftDiagram(*e, d);
        }
    }
    rememberMoves(*m_board, m_sel);
    m_board->commit();
    emitSelection();
}

// ---- clipboard --------------------------------------------------------------------------------

QImage Canvas::renderSelection(qreal scale) const
{
    if (!m_board) return {};
    const QSet<int> only(m_sel.begin(), m_sel.end());
    QRectF area = m_board->contentBounds(only);
    if (area.isNull()) return {};
    area.adjust(-16, -16, 16, 16);
    const QSize size(int(std::ceil(area.width() * scale)), int(std::ceil(area.height() * scale)));
    if (size.isEmpty() || qint64(size.width()) * size.height() > 120LL * 1000 * 1000) return {};
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Renderer::paperColour(m_look.darkPaper));
    QPainter p(&img);
    p.scale(scale, scale);
    p.translate(-area.topLeft());
    Look look = m_look;
    look.exporting = true;
    look.only = only;
    look.visible = QRectF();
    look.faded.clear();
    look.hideTextOf = 0;
    look.zoom = 1;
    Renderer r;
    r.paint(&p, *m_board, look);
    p.end();
    return img;
}

// A guest may copy only when the host lets guests keep a copy (share.h)
bool Canvas::mayCopy()
{
    if (!m_board || m_board->mayCopy()) return true;
    emit message(tr("The person sharing this board hasn't let guests copy it"));
    return false;
}

void Canvas::copy()
{
    if (!m_board || m_sel.isEmpty() || !mayCopy()) return;
    auto *mime = new QMimeData;
    mime->setData(kMime, m_board->toJson(QSet<int>(m_sel.begin(), m_sel.end())));
    const QImage img = renderSelection(2);
    if (!img.isNull()) mime->setImageData(img);
    QStringList words;
    if (diagramWhole()) words << diagramText(diagramId());
    else
        for (int id : m_sel)
            if (const Element *e = m_board->find(id); e && !e->text.isEmpty() && e->type != Type::Mermaid) words << e->text;
    if (!words.isEmpty()) mime->setText(words.join("\n"));
    QGuiApplication::clipboard()->setMimeData(mime);
}

void Canvas::cut()
{
    if (!mayCopy()) return;
    copy();
    deleteSelected();
}

bool Canvas::copyAsPicture()
{
    if (!m_board || !mayCopy()) return false;
    const QList<int> keep = m_sel;
    if (m_sel.isEmpty()) m_sel = m_board->idsOn();
    const QImage img = renderSelection(2);
    auto *mime = new QMimeData;
    mime->setImageData(img);
    mime->setData(kMime, m_board->toJson(QSet<int>(m_sel.begin(), m_sel.end())));
    m_sel = keep;
    if (img.isNull()) {
        delete mime;
        return false;
    }
    QGuiApplication::clipboard()->setMimeData(mime);
    emit message(tr("Copied as a picture"));
    return true;
}

void Canvas::paste()
{
    if (!m_board) return;
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    if (!mime) return;
    QPointF at = m_pointerInside ? boardAt(m_pointer) : boardAt(QPointF(width() / 2, height() / 2));
    // Pasted again in the same place: a step aside, or it would lie exactly on
    // the last one and look as if nothing had happened
    const auto taken = [this](QPointF p) {
        return std::any_of(m_board->elements().begin(), m_board->elements().end(),
                           [p](const Element &e) { return isBoxType(e.type) && QLineF(e.box.center(), p).length() < 2; });
    };
    for (int i = 0; i < 40 && taken(at); ++i) at += QPointF(24, 24) / std::min(1.0, m_zoom);
    // (Copied in a Whiteboard from before Ferrix became Zirah: the old name)
    const char *format = mime->hasFormat(kMime) ? kMime : mime->hasFormat(OldNames::kMime) ? OldNames::kMime : nullptr;
    if (format) {
        m_board->begin();
        QPointF c;
        const QList<int> ids = m_board->paste(mime->data(format), QPointF(), &c);
        // Centred where the pointer is
        const QPointF d = at - c;
        for (int id : ids) {
            Element *e = m_board->edit(id);
            if (e->type == Type::Mermaid) shiftDiagram(*e, d);
            if (isBoxType(e->type)) e->box.translate(d);
            else {
                for (QPointF &p : e->points) p += d;
                fitBoxToPoints(*e);
            }
        }
        m_board->commit();
        setTool("select");
        setSelection(ids);
        return;
    }
    if (mime->hasImage()) {
        addPictureImage(zirah::clipboardPicture(mime), itemAt(at).x(), itemAt(at).y());
        return;
    }
    if (mime->hasUrls()) {
        bool any = false;
        QPointF p = itemAt(at);
        for (const QUrl &u : mime->urls()) {
            if (!u.isLocalFile()) continue;
            if (addPictureFile(u.toLocalFile(), p.x(), p.y())) {
                any = true;
                p += QPointF(24, 24);
            }
        }
        if (any) return;
    }
    if (mime->hasText() && Mermaid::looksLikeMermaid(mime->text())) {
        const QPointF p = itemAt(at);
        const int id = addDiagram(mime->text(), p.x(), p.y());
        if (id) {
            m_pastedDiagram = id;
            m_pastedText = mime->text();
            emit diagramPasted(id);
            return;
        }
    }
    if (mime->hasText() && !mime->text().trimmed().isEmpty()) {
        Element t = styled(Type::Text);
        t.text = mime->text().left(20000);
        fitText(t);
        t.box.moveCenter(at);
        m_board->begin();
        const int id = m_board->add(t);
        m_board->commit();
        setTool("select");
        setSelection({id});
    }
}

// ---- words ------------------------------------------------------------------------------------

void Canvas::fitText(Element &e) const
{
    const QFont f = Renderer::font(e, m_look);
    if (e.type == Type::Text) {
        const QSizeF s = Renderer::measure(e.text, f, 0);
        e.box.setSize(QSizeF(std::max<qreal>(12, s.width()), s.height()));
        return;
    }
    if (e.type == Type::Sticky) {
        const QSizeF s = Renderer::measure(e.text, f, e.box.width() - 32);
        if (s.height() + 28 > e.box.height()) e.box.setHeight(s.height() + 28);
        return;
    }
    // Mind map ideas fit their words
    if (m_board && (e.parent || !m_board->children(e.id).isEmpty()) && (e.type == Type::Rect || e.type == Type::Ellipse)) {
        const QSizeF s = Renderer::measure(e.text, f, 0);
        const qreal extra = e.type == Type::Ellipse ? 64 : 36;
        const qreal w = std::clamp(s.width() + extra, 100.0, 440.0);
        const qreal cy = e.box.center().y();
        const bool leftSide = e.parent && m_board->find(m_board->mindRoot(e.id))
                           && e.box.center().x() < m_board->find(m_board->mindRoot(e.id))->box.center().x();
        if (leftSide) e.box.setLeft(e.box.right() - w);
        else e.box.setWidth(w);
        const QSizeF wrapped = Renderer::measure(e.text, f, w - extra);
        const qreal h = std::max(e.box.height(), wrapped.height() + 14);
        e.box.setHeight(h);
        e.box.moveTop(cy - h / 2);
    }
}

void Canvas::editText(int id)
{
    if (!m_board || m_board->readOnly()) return;
    if (!id) id = m_sel.size() == 1 ? m_sel.first() : 0;
    const Element *e = m_board->find(id);
    if (!e || e->locked || (!takesLabel(e->type) && e->type != Type::Frame)) return;
    // A timing diagram's words are its text, edited beside it
    if (e->type == Type::Symbol && e->symbol == QLatin1String("timing")) {
        if (m_sel != QList<int>{id}) setSelection({id});
        emit waveTextRequested();
        return;
    }
    m_board->begin();
    startEdit(id, false);
}

void Canvas::startEdit(int id, bool fresh)
{
    m_editingId = id;
    m_editFresh = fresh;
    if (m_tool != "select") {
        m_tool = QStringLiteral("select");
        emit toolChanged();
    }
    emit editingChanged();
    update();
}

QVariantMap Canvas::editInfo() const
{
    const Element *e = m_board ? m_board->find(m_editingId) : nullptr;
    if (!e) return {};
    QVariantMap m;
    m["id"] = e->id;
    m["type"] = typeName(e->type);
    if (e->type == Type::Frame) {
        const QPointF tl = itemAt(e->box.topLeft());
        m["boxX"] = tl.x();
        m["boxY"] = tl.y() - 30;
        m["boxW"] = std::max<qreal>(200, e->box.width() * m_zoom * 0.6);
        m["boxH"] = 26;
        m["rotation"] = 0;
        m["textX"] = 0;
        m["textY"] = 0;
        m["textW"] = m["boxW"];
        m["textH"] = 26;
        m["family"] = m_look.normalFont;
        m["pixelSize"] = 13;
        m["bold"] = true;
        m["colour"] = Renderer::ink(QColor(0x33, 0x41, 0x55), m_look.darkPaper);
        m["align"] = "left";
        m["wrap"] = false;
        m["valign"] = "center";
        m["text"] = e->name;
        return m;
    }
    const QRectF box = e->box;
    const QRectF tr = Renderer::textRect(*e, m_look);
    const QFont f = Renderer::font(*e, m_look);
    const QPointF tl = itemAt(box.topLeft());
    m["boxX"] = tl.x();
    m["boxY"] = tl.y();
    m["boxW"] = box.width() * m_zoom;
    m["boxH"] = box.height() * m_zoom;
    m["rotation"] = e->angle;
    m["textX"] = (tr.left() - box.left()) * m_zoom;
    m["textY"] = (tr.top() - box.top()) * m_zoom;
    m["textW"] = tr.width() * m_zoom;
    m["textH"] = tr.height() * m_zoom;
    m["family"] = f.families().value(0, f.family());
    m["pixelSize"] = std::max(1.0, f.pixelSize() * m_zoom);
    m["bold"] = f.weight() >= QFont::DemiBold;
    m["colour"] = Renderer::ink(e->stroke, m_look.darkPaper);
    const int flags = Renderer::textFlags(*e);
    m["align"] = (flags & Qt::AlignHCenter) ? "center" : "left";
    m["wrap"] = bool(flags & Qt::TextWordWrap);
    m["valign"] = (flags & Qt::AlignVCenter) ? "center" : "top";
    m["text"] = e->text;
    return m;
}

void Canvas::finishEdit(const QString &text)
{
    if (!m_board || !m_editingId) return;
    const int id = m_editingId;
    const bool fresh = m_editFresh;
    m_editingId = 0;
    m_editFresh = false;
    const Element *cur = m_board->find(id);
    if (!cur) {
        if (m_board->changing()) m_board->cancel();
        emit editingChanged();
        return;
    }
    const bool empty = text.trimmed().isEmpty();
    const Type t = cur->type;
    const bool mindNode = cur->parent || !m_board->children(id).isEmpty();
    if (empty && fresh && (t == Type::Text || mindNode)) {
        // Nothing typed: the new words (or idea) go away again
        m_board->cancel();
        setSelection({});
    } else if (empty && t == Type::Text) {
        m_board->remove({id});
        m_board->commit();
        setSelection({});
    } else if (t == Type::Frame) {
        if (!empty && text.trimmed() != cur->name) m_board->edit(id)->name = text.trimmed().left(80);
        m_board->commit();
    } else if (text == cur->text && !fresh) {
        m_board->cancel();
    } else if (cur->owner && renameOwned(*m_board, id, text, mermaidOptions())) {
        m_board->commit();
    } else {
        Element *e = m_board->edit(id);
        e->text = text;
        fitText(*e);
        if (mindNode) m_board->layoutMind(id);
        m_board->commit();
    }
    emit editingChanged();
    emitSelection();
    update();
}

void Canvas::cancelEdit()
{
    if (!m_editingId) return;
    m_editingId = 0;
    m_editFresh = false;
    if (m_board && m_board->changing()) m_board->cancel();
    emit editingChanged();
    pruneSelection();
    update();
}

// ---- mind maps --------------------------------------------------------------------------------

void Canvas::addMindIdea(bool beside)
{
    if (!m_board || m_sel.size() != 1 || m_editingId) return;
    const Element *x = m_board->find(m_sel.first());
    if (!x || x->locked || !canBind(x->type)) return;
    const int parentId = beside && x->parent ? x->parent : x->id;
    const Element *parent = m_board->find(parentId);
    const int rootId = m_board->mindRoot(parentId);
    const Element *root = m_board->find(rootId);
    const int level = m_board->mindLevel(parentId) + 1;
    bool right = true;
    if (parentId == rootId) {
        int l = 0, r = 0;
        for (int k : m_board->children(rootId)) (m_board->find(k)->box.center().x() < root->box.center().x() ? l : r)++;
        right = r <= l;
    } else {
        right = parent->box.center().x() >= root->box.center().x();
    }
    Element n = styled(Type::Rect);
    n.parent = parentId;
    n.text.clear();
    n.round = false;
    if (level == 1) {
        n.fillKind = Fill::Solid;
        n.fill = branchColours().at(m_board->children(rootId).size() % branchColours().size());
        n.width = 2;
        n.fontSize = 25;
        n.box.setSize(QSizeF(140, 44));
    } else {
        n.fillKind = Fill::None;
        n.width = 1.25;
        n.fontSize = 22;
        n.box.setSize(QSizeF(160, 34));
        n.stroke = parent->stroke;
    }
    const qreal gap = level <= 1 ? 96 : 64;
    n.box.moveTop(parent->box.center().y() - n.box.height() / 2);
    if (right) n.box.moveLeft(parent->box.right() + gap);
    else n.box.moveRight(parent->box.left() - gap);
    // Placed after the idea it sits beside, so it lands next to it
    int index = -1;
    if (beside && x->parent) {
        index = m_board->indexOf(x->id) + 1;
        for (int d : m_board->descendants(x->id)) index = std::max(index, m_board->indexOf(d) + 1);
    }
    m_board->begin();
    const int id = m_board->add(n, index);
    m_board->layoutMind(id);
    setSelection({id});
    startEdit(id, true);
}

// ---- pictures ----------------------------------------------------------------------------------

void Canvas::startCrop()
{
    if (!m_board || m_sel.size() != 1) return;
    const Element *e = m_board->find(m_sel.first());
    if (!e || e->type != Type::Picture || e->locked) return;
    m_cropId = e->id;
    emit croppingChanged();
    update();
}

void Canvas::endCrop()
{
    if (!m_cropId) return;
    m_cropId = 0;
    emit croppingChanged();
    update();
}

void Canvas::drawOnPicture()
{
    if (!m_board || m_sel.size() < 1) return;
    int pic = 0;
    for (int id : m_sel)
        if (const Element *e = m_board->find(id); e && e->type == Type::Picture) pic = id;
    if (!pic) return;
    setTool("pen");
    m_drawOnPicture = pic;
    emit message(tr("Draw on the picture: your lines move with it"));
}

bool Canvas::addPictureImage(const QImage &image, qreal x, qreal y)
{
    if (!m_board || image.isNull()) return false;
    const QString pid = m_board->addImage(image);
    if (pid.isEmpty()) return false;
    return putPicture(pid, QSizeF(m_board->pictureSize(pid)) / std::max<qreal>(1, image.devicePixelRatio()), x, y);
}

bool Canvas::putPicture(const QString &pid, QSizeF s, qreal x, qreal y)
{
    Element e = styled(Type::Picture);
    e.picture = pid;
    const QSizeF room(std::min(640.0, width() * 0.7 / m_zoom), std::min(480.0, height() * 0.7 / m_zoom));
    if (s.width() > room.width() || s.height() > room.height()) s.scale(room, Qt::KeepAspectRatio);
    const QPointF at = x < 0 ? freeSpot(s) : boardAt(QPointF(x, y));
    e.box = QRectF(at - QPointF(s.width(), s.height()) / 2, s);
    m_board->begin();
    const int id = m_board->add(e);
    m_board->commit();
    setTool("select");
    setSelection({id});
    if (x < 0 && width() > 0 && height() > 0) {
        // No clear room in sight: the view goes as far as it takes to show it
        const qreal margin = 24 / m_zoom;
        const QRectF r = e.box.adjusted(-margin, -margin, margin, margin), v = visibleArea();
        auto shift = [](qreal from, qreal to, qreal lo, qreal hi) { return from < lo ? from - lo : to > hi ? to - hi : 0.0; };
        const QPointF d(shift(r.left(), r.right(), v.left(), v.right()), shift(r.top(), r.bottom(), v.top(), v.bottom()));
        if (!v.contains(e.box)) setView(m_origin + d, m_zoom);
    }
    return true;
}

// Opened from elsewhere (Screenshot, the picture list), a picture doesn't land
// on top of what's there: the clear room nearest the middle of the view, in
// sight if there is any
QPointF Canvas::freeSpot(QSizeF size) const
{
    const QRectF view = visibleArea();
    const QPointF middle = view.center();
    if (!m_board || width() <= 0 || height() <= 0) return middle;
    const qreal gap = 16 / m_zoom;
    QList<QRectF> taken;
    QRectF all;
    for (const Element &e : m_board->elements()) {
        if (e.type == Type::Frame || e.type == Type::Page || !m_board->onPage(e)) continue;
        if (isLinear(e.type)) {
            // Along the line, not all of the box it spans
            const QList<QPointF> path = linearPath(e, 24);
            for (int i = 1; i < path.size(); ++i) {
                const QPointF run = path[i] - path[i - 1];
                const int parts = std::clamp(int(std::hypot(run.x(), run.y()) / 80) + 1, 1, 40);
                for (int k = 0; k < parts; ++k)
                    taken << QRectF(path[i - 1] + run * k / parts, path[i - 1] + run * (k + 1) / parts).normalized().adjusted(-gap, -gap, gap, gap);
            }
        } else {
            taken << bounds(e).adjusted(-gap, -gap, gap, gap);
        }
        all = all.isNull() ? bounds(e) : all.united(bounds(e));
    }
    auto boxAt = [&](QPointF c) { return QRectF(c - QPointF(size.width(), size.height()) / 2, size); };
    auto clear = [&](QPointF c) {
        const QRectF r = boxAt(c);
        return std::none_of(taken.cbegin(), taken.cend(), [&](const QRectF &t) { return t.intersects(r); });
    };
    if (clear(middle)) return middle;
    const QRectF sight = view.adjusted(gap, gap, -gap, -gap);
    // Rings round the middle, outwards
    const qreal step = 24 / m_zoom;
    QPointF in, out;
    qreal inD = -1, outD = -1;
    const int inRings = int(std::max(width(), height()) / 48) + 1;
    for (int ring = 1; ring <= 80; ++ring) {
        if (inD >= 0 && ring * step > inD) break;
        if (inD < 0 && outD >= 0 && ring > inRings && ring * step > outD) break;
        for (int i = -ring; i <= ring; ++i) {
            for (int j = -ring; j <= ring; j += std::abs(i) == ring ? 1 : 2 * ring) {
                const QPointF off(i * step, j * step), c = middle + off;
                const qreal d = std::hypot(off.x(), off.y());
                const bool seen = sight.contains(boxAt(c));
                if (seen ? inD >= 0 && d >= inD : outD >= 0 && d >= outD) continue;
                if (!clear(c)) continue;
                (seen ? in : out) = c;
                (seen ? inD : outD) = d;
            }
        }
    }
    if (inD >= 0) return in;
    if (outD >= 0) return out;
    return QPointF(all.right() + gap + size.width() / 2, middle.y());
}

namespace
{
// A PNG's pixels per metre (pHYs): Zirah screenshots of a 2× screen say 2 × 3780
qreal pngScale(const QByteArray &d)
{
    if (!d.startsWith("\x89PNG\r\n\x1a\n")) return 1;
    qsizetype at = 8;
    while (at + 12 <= d.size()) {
        const quint32 len = (quint8(d[at]) << 24) | (quint8(d[at + 1]) << 16) | (quint8(d[at + 2]) << 8) | quint8(d[at + 3]);
        const QByteArray type = d.mid(at + 4, 4);
        if (type == "pHYs" && len == 9 && at + 17 <= d.size()) {
            const quint32 ppu = (quint8(d[at + 8]) << 24) | (quint8(d[at + 9]) << 16) | (quint8(d[at + 10]) << 8) | quint8(d[at + 11]);
            if (quint8(d[at + 16]) != 1) return 1;
            const qreal s = std::round(ppu / 3779.5 * 4) / 4;
            return s >= 1.25 && s <= 4 ? s : 1;
        }
        if (type == "IDAT" || type == "IEND" || qsizetype(len) > d.size()) break;
        at += 12 + len;
    }
    return 1;
}
}

bool Canvas::addPictureFile(const QString &pathOrUrl, qreal x, qreal y)
{
    const QString path = pathOrUrl.startsWith("file:") ? QUrl(pathOrUrl).toLocalFile() : pathOrUrl;
    QFile f(path);
    const QFileInfo info(path);
    if (!info.isFile() || info.size() > 64LL * 1024 * 1024 || !f.open(QIODevice::ReadOnly)) return false;
    return addPictureBytes(f.readAll(), x, y);
}

bool Canvas::addPictureBytes(const QByteArray &data, qreal x, qreal y)
{
    if (!m_board) return false;
    const QString pid = m_board->addPicture(data);
    if (pid.isEmpty()) return false;
    // Screenshots from a 2× screen come in at their on-screen size
    return putPicture(pid, QSizeF(m_board->pictureSize(pid)) / pngScale(data), x, y);
}

// ---- library shapes, frames, templates ----------------------------------------------------------

void Canvas::addSymbol(const QString &symbol, qreal x, qreal y)
{
    if (!m_board || !Rough::symbolIds().contains(symbol)) return;
    static const QHash<QString, QSizeF> sizes = {
        {"process", {160, 96}}, {"decision", {150, 110}}, {"terminal", {150, 90}}, {"data", {160, 90}}, {"document", {140, 100}},
        {"database", {110, 120}}, {"laptop", {140, 104}}, {"desktop", {130, 110}}, {"server", {110, 140}}, {"router", {120, 84}},
        {"phone", {70, 120}}, {"cloud", {160, 110}}, {"blockArrow", {150, 80}}, {"doubleArrow", {160, 80}},
        {"curvedArrow", {140, 100}}, {"speech", {150, 110}}, {"callout", {160, 110}}, {"note", {120, 120}}};
    Element e = styled(Type::Symbol);
    e.symbol = symbol;
    e.fillKind = Fill::None;
    const QSizeF s = sizes.value(symbol, QSizeF(140, 100));
    const QPointF at = x < 0 ? boardAt(QPointF(width() / 2, height() / 2)) : boardAt(QPointF(x, y));
    e.box = QRectF(at - QPointF(s.width(), s.height()) / 2, s);
    m_board->begin();
    const int id = m_board->add(e);
    m_board->commit();
    setTool("select");
    setSelection({id});
}

void Canvas::addFrame()
{
    if (!m_board) return;
    Element e = styled(Type::Frame);
    const QList<int> slides = m_board->slides();
    int order = 0;
    for (int id : slides) order = std::max(order, m_board->find(id)->order);
    e.order = order + 1;
    e.name = tr("Frame %1").arg(slides.size() + 1);
    // Around what's selected, or the middle of the view
    const QRectF sel = selectionBounds();
    if (!sel.isNull() && !m_sel.isEmpty()) e.box = sel.adjusted(-32, -32, 32, 32);
    else e.box = QRectF(boardAt(QPointF(width() / 2, height() / 2)) - QPointF(160, 100), QSizeF(320, 200));
    int index = 0;
    while (index < m_board->count() && m_board->elements()[index].type == Type::Frame) ++index;
    m_board->begin();
    const int id = m_board->add(e, index);
    m_board->commit();
    setTool("select");
    setSelection({id});
}

void Canvas::renameFrame(int id, const QString &name)
{
    if (!m_board || !m_board->find(id) || name.trimmed().isEmpty()) return;
    m_board->begin();
    m_board->edit(id)->name = name.trimmed().left(80);
    m_board->commit();
}

// Among this page's frames
void Canvas::moveFrame(int id, int toIndex)
{
    if (!m_board) return;
    QList<int> slides = m_board->slidesOn();
    const int from = slides.indexOf(id);
    if (from < 0) return;
    toIndex = std::clamp(toIndex, 0, int(slides.size()) - 1);
    if (from == toIndex) return;
    slides.move(from, toIndex);
    m_board->begin();
    for (int i = 0; i < slides.size(); ++i)
        if (m_board->find(slides[i])->order != i + 1) m_board->edit(slides[i])->order = i + 1;
    m_board->commit();
}

void Canvas::focusFrame(int id)
{
    if (!m_board) return;
    const Element *f = m_board->find(id);
    if (!f) return;
    const QRectF r = f->box.adjusted(-40, -60, 40, 40);
    const qreal z = std::clamp(std::min(width() / r.width(), height() / r.height()), 0.1, 2.0);
    setView(r.center() - QPointF(width(), height()) / (2 * z), z);
    setSelection({id});
}

void Canvas::deleteFrame(int id)
{
    if (!m_board || !m_board->find(id)) return;
    m_board->remove({id});
    pruneSelection();
}

void Canvas::applyTemplate(const QString &name)
{
    if (!m_board) return;
    // Templates are drawn in the chosen style (sketchy or normal, how sketchy,
    // hand-drawn words) with their own colours, not the last ones used
    Element style;
    const Element current = styled(Type::Rect);
    style.sketchy = current.sketchy;
    style.rough = current.rough;
    style.hand = current.hand;
    m_board->begin();
    m_board->applyTemplate(name, style);
    // Words fitted in the theme's own type
    for (const int id : m_board->ids()) {
        const Element *e = m_board->find(id);
        if (e && (e->type == Type::Text || e->type == Type::Sticky)) fitText(*m_board->edit(id));
    }
    m_board->commit();
    m_viewSet = true;
    showEverything();
}
}
