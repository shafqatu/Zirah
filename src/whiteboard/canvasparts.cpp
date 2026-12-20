// The Shapes library and parts on the canvas (canvas.h): placing items,
// numbering parts (U1, R2…), putting a part into a wire, turning and flipping,
// and a part's settings.
#include "canvas.h"
#include "chiptemplates.h"
#include "parts.h"
#include "waves.h"

#include <QCoreApplication>
#include <QJsonValue>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace Wb
{
namespace
{
qreal dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

QPointF nearestOnPath(const QList<QPointF> &path, QPointF p, qreal *along = nullptr, qreal *total = nullptr)
{
    QPointF best = path.value(0);
    qreal bestD = 1e18, walked = 0, at = 0;
    for (int i = 1; i < path.size(); ++i) {
        const QPointF a = path[i - 1], ab = path[i] - a;
        const qreal l2 = ab.x() * ab.x() + ab.y() * ab.y();
        const qreal t = l2 < 1e-12 ? 0 : std::clamp(((p - a).x() * ab.x() + (p - a).y() * ab.y()) / l2, 0.0, 1.0);
        const QPointF q = a + ab * t;
        if (dist(q, p) < bestD) {
            bestD = dist(q, p);
            best = q;
            at = walked + std::sqrt(l2) * t;
        }
        walked += std::sqrt(l2);
    }
    if (along) *along = at;
    if (total) *total = walked;
    return best;
}

bool isPartElement(const Element *e) { return e && e->type == Type::Symbol && Parts::isPart(e->symbol); }
}

QVariantList Canvas::shapeItems(const QString &query) const
{
    QVariantList out;
    const QString q = query.trimmed().toLower();
    const QList<Parts::Item> items = q.isEmpty() ? Parts::catalog() : Parts::search(query, 60);
    // The chip templates, before the architecture blocks (or among the matches)
    QVariantList chips;
    for (const ChipTemplates::Info &c : ChipTemplates::list()) {
        const QString name = QCoreApplication::translate("Whiteboard", c.name.toUtf8().constData());
        bool fits = q.isEmpty();
        if (!fits) {
            fits = true;
            for (const QString &w : q.split(' ', Qt::SkipEmptyParts))
                fits = fits && (name.toLower().contains(w) || c.keywords.contains(w) || QStringLiteral("template").startsWith(w));
        }
        if (fits) chips << QVariantMap{{"id", c.id}, {"part", c.id}, {"name", c.name}, {"category", QStringLiteral("Chip templates")},
                                       {"settings", QVariantMap()}, {"template", true}};
    }
    bool placed = false;
    for (const Parts::Item &it : items) {
        if (!placed && q.isEmpty() && it.category == QLatin1String("Processors and memory")) {
            out << chips;
            placed = true;
        }
        out << QVariantMap{{"id", it.id}, {"part", it.part}, {"name", it.name}, {"category", it.category},
                           {"settings", it.settings.toVariantMap()}};
    }
    if (!placed) out << chips;
    return out;
}

QStringList Canvas::shapeCategories() const { return Parts::categories(); }

QString Canvas::nextRef(const QString &prefix) const
{
    int most = 0;
    const QRegularExpression re(QStringLiteral("^%1(\\d+)").arg(QRegularExpression::escape(prefix)));
    for (const Element &e : m_board->elements()) {
        const QRegularExpressionMatch m = re.match(e.extra.value(QStringLiteral("ref")).toString());
        if (m.hasMatch()) most = std::max(most, m.captured(1).toInt());
    }
    return prefix + QString::number(most + 1);
}

int Canvas::addItem(const QString &id, qreal x, qreal y, const QVariantMap &settings)
{
    if (!m_board) return 0;
    // A chip template: all of it, centred there, selected
    if (ChipTemplates::isTemplate(id)) {
        Board made;
        made.applyTemplate(id, styled(Type::Rect));
        QPointF c;
        m_board->begin();
        const QList<int> ids = m_board->paste(made.toJson(), QPointF(), &c);
        const QPointF at = x >= 0 && y >= 0 ? boardAt(QPointF(x, y)) : boardAt(QPointF(width() / 2, height() / 2));
        const QPointF d = at - c;
        for (int nid : ids) {
            Element *e = m_board->edit(nid);
            if (isBoxType(e->type)) e->box.translate(d);
            else {
                for (QPointF &p : e->points) p += d;
                fitBoxToPoints(*e);
            }
        }
        m_board->refresh();
        m_board->commit();
        setTool(QStringLiteral("select"));
        setSelection(ids);
        return ids.isEmpty() ? 0 : ids.first();
    }
    Parts::Item it;
    if (const Parts::Item *known = Parts::item(id)) it = *known;
    else it = Parts::quick(id);
    if (it.id.isEmpty()) return 0;
    for (auto i = settings.begin(); i != settings.end(); ++i) it.settings.insert(i.key(), QJsonValue::fromVariant(i.value()));
    const bool dropped = x >= 0 && y >= 0;
    const QPointF at = dropped ? boardAt(QPointF(x, y)) : boardAt(QPointF(width() / 2, height() / 2));
    Element e = Parts::make(it, at, styled(Type::Rect));
    if (e.type == Type::Symbol && Parts::isPart(e.symbol)) {
        const QString prefix = Parts::refPrefix(e.symbol);
        if (!prefix.isEmpty()) e.extra.insert(QStringLiteral("ref"), nextRef(prefix));
    }
    m_board->begin();
    const int nid = m_board->add(e);
    if (dropped) insertIntoWire(nid);
    m_board->commit();
    setTool(QStringLiteral("select"));
    setSelection({nid});
    return nid;
}

bool Canvas::insertIntoWire(int partId)
{
    const Element *part = m_board->find(partId);
    if (!isPartElement(part)) return false;
    const int in = Parts::inputPin(*part), out = Parts::outputPin(*part);
    if (in < 0 || out < 0) return false;
    const QPointF c = part->box.center();
    const qreal reach = 14 / m_zoom;
    const QList<Element> &all = m_board->elements();
    for (int i = all.size() - 1; i >= 0; --i) {
        const Element &w = all[i];
        if (!isLinear(w.type) || w.owner || w.locked || !m_board->onPage(w) || w.id == partId) continue;
        const QList<QPointF> path = linearPath(w, 24);
        qreal along = 0, total = 0;
        const QPointF q = nearestOnPath(path, c, &along, &total);
        if (dist(q, c) > reach || along < 24 || total - along < 24) continue;
        const Element wire = w;
        // The part's input towards the wire's start
        Element *pe = m_board->edit(partId);
        QList<Parts::Pin> pins = Parts::pins(*pe);
        const QPointF dir = path.size() >= 2 ? path.last() - path.first() : QPointF(1, 0);
        if ((pins[out].at.x() - pins[in].at.x()) * (std::abs(dir.x()) >= std::abs(dir.y()) ? dir.x() : 0) < 0) {
            pe->extra.insert(QStringLiteral("flipH"), !pe->extra.value(QStringLiteral("flipH")).toBool());
            pins = Parts::pins(*pe);
        }
        // Its in and out pins on the wire
        const QPointF mid = (anchorPoint(*pe, pins[in].at) + anchorPoint(*pe, pins[out].at)) / 2;
        pe->box.translate(q - mid);
        pe->rev++;
        const QPointF pin = anchorPoint(*pe, pins[in].at), pout = anchorPoint(*pe, pins[out].at);
        Element *we = m_board->edit(wire.id);
        we->points.last() = pin;
        we->end = Bind{partId, pins[in].at};
        if (we->type == Type::Arrow && we->ends == Ends::End) we->type = Type::Line;
        fitBoxToPoints(*we);
        Element rest = wire;
        rest.id = 0;
        rest.seed = 0;
        rest.points = {pout, wire.points.last()};
        rest.start = Bind{partId, pins[out].at};
        rest.text.clear();
        fitBoxToPoints(rest);
        m_board->add(rest);
        return true;
    }
    return false;
}

// What hides the things under it: a picture, a note, a shape filled in
static bool covers(const Element &e)
{
    if (e.type == Type::Picture || e.type == Type::Sticky) return true;
    return (e.type == Type::Rect || e.type == Type::Ellipse || e.type == Type::Diamond || e.type == Type::Triangle) && e.fillKind == Fill::Solid;
}

Canvas::Target Canvas::pinTarget(QPointF board) const
{
    Target t;
    if (!m_board) return t;
    const QList<Element> &all = m_board->elements();
    for (int i = all.size() - 1; i >= 0; --i) {
        const Element &e = all[i];
        if (!isPartElement(&e) || e.locked || !m_board->onPage(e)) continue;
        const int k = Parts::pinNear(e, board, 8 / m_zoom);
        if (k < 0) continue;
        const QList<Parts::Pin> pins = Parts::pins(e);
        // Out of sight under something (a screenshot over the part): the press is for that
        for (int j = i + 1; j < all.size(); ++j)
            if (covers(all[j]) && m_board->onPage(all[j]) && hits(all[j], board, 0)) return t;
        t.id = e.id;
        t.at = pins[k].at;
        t.point = anchorPoint(e, t.at);
        return t;
    }
    return t;
}

void Canvas::rotateSelection(qreal degrees)
{
    if (!m_board || m_sel.isEmpty()) return;
    m_board->begin();
    for (int id : m_sel) {
        const Element *cur = m_board->find(id);
        if (!cur || cur->locked || !canRotate(cur->type)) continue;
        Element *e = m_board->edit(id);
        e->angle = std::fmod(e->angle + degrees + 720, 360);
        if (std::abs(e->angle) < 0.01) e->angle = 0;
    }
    m_board->commit();
    emit selectionBoxChanged();
    update();
}

void Canvas::flipSelection(bool horizontal)
{
    if (!m_board || m_sel.isEmpty()) return;
    const QPointF c = selectionBounds().center();
    auto mirror = [&](QPointF p) { return horizontal ? QPointF(2 * c.x() - p.x(), p.y()) : QPointF(p.x(), 2 * c.y() - p.y()); };
    m_board->begin();
    for (int id : m_sel) {
        const Element *cur = m_board->find(id);
        if (!cur || cur->locked || cur->type == Type::Mermaid) continue;
        Element *e = m_board->edit(id);
        if (isLinear(e->type) || isFreehand(e->type)) {
            for (QPointF &p : e->points) p = mirror(p);
            fitBoxToPoints(*e);
            continue;
        }
        e->box.moveCenter(mirror(e->box.center()));
        if (e->angle != 0) e->angle = std::fmod(360 - e->angle, 360);
        if (isPartElement(e)) {
            const QString key = horizontal ? QStringLiteral("flipH") : QStringLiteral("flipV");
            e->extra.insert(key, !e->extra.value(key).toBool());
        } else if (e->type == Type::Polygon || e->type == Type::Triangle || e->type == Type::Diamond) {
            if (e->points.isEmpty()) e->points = unitPolygon(*e);
            for (QPointF &p : e->points) p = horizontal ? QPointF(1 - p.x(), p.y()) : QPointF(p.x(), 1 - p.y());
        }
    }
    m_board->commit();
    emit selectionBoxChanged();
    update();
}

void Canvas::setPartSetting(const QString &key, const QVariant &value)
{
    if (!m_board || m_sel.isEmpty()) return;
    m_board->begin();
    for (int id : m_sel) {
        const Element *cur = m_board->find(id);
        if (!cur || cur->locked) continue;
        if (isLinear(cur->type) && key == QLatin1String("name")) {
            // A net's name, on the wire; a bus's (D[7:0]) sets how wide it is
            Element *e = m_board->edit(id);
            e->text = value.toString().trimmed();
            static const QRegularExpression range(QStringLiteral("\\[(\\d+)\\s*:\\s*(\\d+)\\]"));
            const QRegularExpressionMatch m = range.match(e->text);
            if (m.hasMatch()) {
                const int bits = std::abs(m.captured(1).toInt() - m.captured(2).toInt()) + 1;
                if (bits > 1) {
                    e->extra.insert(QStringLiteral("bus"), std::min(bits, 1024));
                    if (e->width < 3) e->width = 3.5;
                }
            }
            if (e->fontSize > 16) e->fontSize = 14;
            continue;
        }
        if (isLinear(cur->type) && key == QLatin1String("bus")) {
            Element *e = m_board->edit(id);
            const int bits = std::clamp(value.toInt(), 0, 1024);
            if (bits > 1) e->extra.insert(QStringLiteral("bus"), bits);
            else e->extra.remove(QStringLiteral("bus"));
            if (bits > 1 && e->width < 3) e->width = 3.5;
            if (bits <= 1 && e->width > 3) e->width = 2;
            continue;
        }
        if (!isPartElement(cur)) continue;
        if (key != QLatin1String("ref") && key != QLatin1String("flipH") && key != QLatin1String("flipV")
            && !Parts::settingKeys(cur->symbol).contains(key))
            continue;
        Element *e = m_board->edit(id);
        const QSizeF before = Parts::sizeFor(e->symbol, Parts::settingsOf(*e));
        e->extra.insert(key, QJsonValue::fromVariant(value));
        const QSizeF after = Parts::sizeFor(e->symbol, Parts::settingsOf(*e));
        // Grown or shrunk with its settings, in proportion to how it was sized, about its middle
        if (before != after && before.width() > 0 && before.height() > 0) {
            const QPointF mid = e->box.center();
            e->box.setSize(QSizeF(e->box.width() * after.width() / before.width(), e->box.height() * after.height() / before.height()));
            e->box.moveCenter(mid);
        }
    }
    m_board->commit();
    emit selectionChanged();
    emit selectionBoxChanged();
    update();
}

void Canvas::setPartText(const QString &text)
{
    if (!m_board || m_sel.size() != 1) return;
    const Element *cur = m_board->find(m_sel.first());
    if (!cur || cur->locked || cur->type != Type::Symbol || cur->symbol != QLatin1String("timing") || cur->text == text) return;
    // Typing is one step, not one a key
    m_board->mergeWithLast(QStringLiteral("partText:%1").arg(cur->id));
    m_board->begin();
    Element *e = m_board->edit(cur->id);
    e->text = text;
    if (Waves::timingProblem(text).isEmpty()) {
        // Wider with more steps, taller with more lanes; where it was
        const QSizeF want = Waves::timingSize(text);
        e->box.setSize(want);
    }
    m_board->refresh();
    m_board->commit();
    emit selectionChanged();
    emit selectionBoxChanged();
    update();
}

QVariantMap Canvas::partInfo() const
{
    if (!m_board || m_sel.size() != 1) return {};
    const Element *e = m_board->find(m_sel.first());
    if (!e) return {};
    if (isLinear(e->type)) return {{"wire", true}, {"bus", e->extra.value(QStringLiteral("bus")).toInt()}, {"name", e->text}};
    if (!isPartElement(e)) return {};
    const QJsonObject s = Parts::settingsOf(*e);
    QVariantMap info{{"part", e->symbol}, {"name", Parts::partName(e->symbol)}, {"keys", Parts::settingKeys(e->symbol)},
                     {"settings", s.toVariantMap()}, {"ref", s.value(QStringLiteral("ref")).toString()},
                     {"pins", int(Parts::pins(*e).size())}};
    if (e->symbol == QLatin1String("timing")) {
        info.insert("text", e->text);
        info.insert("problem", Waves::timingProblem(e->text));
    }
    return info;
}
}
