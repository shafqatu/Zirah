#include "turner.h"

#include <QGuiApplication>
#include <QKeyEvent>
#include <QMetaProperty>
#include <QQuickTransform>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QtQuick/private/qquickimagebase_p.h>
#include <QtQuick/private/qquicktext_p.h>
#include <QtQuick/private/qquicktext_p_p.h>
#include <QtQuick/private/qquicktextedit_p.h>
#include <QtQuick/private/qquicktextinput_p.h>
#include <QtQuick/private/qquicktextinput_p_p.h>

namespace zirah::language
{
/** Mirrors an item about its own middle (the middle of its text, between the
 *  paddings), or, for a text inside a text box, puts it across from its place. */
class Upright : public QQuickTransform
{
public:
    Upright(QQuickItem *item, bool across) : QQuickTransform(item), m_item(item), m_across(across) { prependToItem(item); }
    void moved() { update(); }
    void applyTo(QMatrix4x4 *matrix) const override
    {
        if (m_across) {
            const QQuickItem *p = m_item->parentItem();
            if (p) matrix->translate(float(p->width() - 2 * m_item->x() - m_item->width()), 0);
            return;
        }
        qreal left = 0, right = 0;
        if (const auto *t = qobject_cast<const QQuickText *>(m_item)) { left = t->leftPadding(); right = t->rightPadding(); }
        else if (const auto *i = qobject_cast<const QQuickTextInput *>(m_item)) { left = i->leftPadding(); right = i->rightPadding(); }
        matrix->translate(float(left + m_item->width() - right), 0);
        matrix->scale(-1, 1);
    }

private:
    QQuickItem *m_item;
    bool m_across;
};

namespace
{
/** The C++ class under an item's QML types. Those are made while the program runs, so they
 *  have no moc function; their names don't tell ("Card_QMLTYPE_7", but a page's own
 *  `component Card: Rectangle` is just "Card"). */
const QMetaObject *cppClass(const QObject *o)
{
    const QMetaObject *m = o->metaObject();
    while (m && m->superClass() && !m->d.static_metacall) m = m->superClass();
    return m;
}

bool is(const QObject *o, const char *name)
{
    for (const QMetaObject *m = o->metaObject(); m; m = m->superClass())
        if (qstrcmp(m->className(), name) == 0) return true;
    return false;
}

/** Drawn as one picture: never mirrored unless its item says so. Shapes are
 *  parts of a drawing, so they turn round with the rest of it. */
bool isPicture(const QQuickItem *item)
{
    if (qobject_cast<const QQuickImageBase *>(item)) return true;
    if (is(item, "QQuickCanvasItem") || is(item, "QQuickPaintedItem") || is(item, "QQuickFramebufferObject") || is(item, "QQuickVideoOutput"))
        return true;
    // Zirah's own drawn items (the terminal, a picture, a film, a machine's screen)
    return item->flags().testFlag(QQuickItem::ItemHasContents) && !QByteArray(cppClass(item)->className()).startsWith("QQuick")
        && qstrcmp(cppClass(item)->className(), "QQuickItem") != 0;
}

int uprightOf(const QQuickItem *item, QMetaProperty *property = nullptr)
{
    const QMetaObject *m = item->metaObject();
    const int i = m->indexOfProperty("upright");
    if (i < 0) return -1;
    const QMetaProperty p = m->property(i);
    if (property) *property = p;
    const QVariant v = p.read(item);
    return v.typeId() == QMetaType::Bool ? (v.toBool() ? 1 : 0) : -1;
}

/** A tick drawn as a line ("M5 12l5 5 9-10", an icon's `path`), alone or with
 *  a circle or a shield around it: mirrored it looks like a menu's arrow, so
 *  it stays as it is. Three points, the middle one lowest and the arm on the
 *  right longer (both the same is the arrow down). */
bool isTick(const QString &path)
{
    if (!path.startsWith(u'M')) return false;
    static const QRegularExpression part(QStringLiteral("([A-Za-z])([^A-Za-z]*)")), number(QStringLiteral("[-+]?(?:\\d*\\.\\d+|\\d+)"));
    QList<QPointF> line;
    bool straight = false;      // only lines since the last M
    const auto tick = [&line, &straight] {
        return straight && line.size() == 3 && line[0].x() < line[1].x() && line[1].y() > line[0].y() && line[1].y() > line[2].y()
            && line[2].x() - line[1].x() > 1.2 * (line[1].x() - line[0].x());
    };
    for (auto parts = part.globalMatch(path); parts.hasNext();) {
        const QRegularExpressionMatch m = parts.next();
        const QChar c = m.captured(1).at(0);
        QList<qreal> n;
        for (auto numbers = number.globalMatch(m.captured(2)); numbers.hasNext();) n << numbers.next().captured(0).toDouble();
        if (c.toLower() == u'm') {
            if (tick()) return true;
            line.clear();
            straight = c == u'M' && n.size() == 2;   // (from a place of its own: what's drawn before doesn't matter)
            if (straight) line << QPointF(n[0], n[1]);
        } else if (c.toLower() == u'l' && n.size() % 2 == 0 && !line.isEmpty()) {
            for (int i = 0; i + 1 < n.size(); i += 2)
                line << (c == u'l' ? line.last() + QPointF(n[i], n[i + 1]) : QPointF(n[i], n[i + 1]));
        } else {
            straight = false;
        }
    }
    return tick();
}

/** An item's `path`, when it has one that's written (PathIcon.qml), or the `d` of a page's
 *  own drawing (Control Panel's `component Glyph: Shape`). */
QMetaProperty pathOf(const QQuickItem *item)
{
    int i = item->metaObject()->indexOfProperty("path");
    if (i < 0 && is(item, "QQuickShape")) i = item->metaObject()->indexOfProperty("d");
    const QMetaProperty p = i < 0 ? QMetaProperty() : item->metaObject()->property(i);
    return p.metaType().id() == QMetaType::QString ? p : QMetaProperty();
}

/** The part of the window with the keyboard reads and writes by itself, or is upright. */
bool keepsArrows(const QQuickItem *item)
{
    for (const QQuickItem *i = item; i; i = i->parentItem()) {
        if (qobject_cast<const QQuickTextInput *>(i) || qobject_cast<const QQuickTextEdit *>(i)) return true;
        if (uprightOf(i) == 1) return true;
        if (i == item && isPicture(i)) return true;
    }
    return false;
}
}

Turner::Turner(QObject *parent) : QObject(parent) {}

void Turner::start()
{
    qApp->installEventFilter(this);
    for (QWindow *w : QGuiApplication::allWindows())
        if (auto *q = qobject_cast<QQuickWindow *>(w)) window(q);
}

bool Turner::eventFilter(QObject *object, QEvent *event)
{
    switch (event->type()) {
    case QEvent::PlatformSurface:
    case QEvent::Show:
        if (object->isWindowType())
            if (auto *w = qobject_cast<QQuickWindow *>(object)) window(w);
        break;
    case QEvent::KeyPress:
    case QEvent::KeyRelease: {
        // The arrow keys go where they point: right is back in a mirrored row.
        auto *key = static_cast<QKeyEvent *>(event);
        if (m_swapping || !object->isWindowType() || (key->key() != Qt::Key_Left && key->key() != Qt::Key_Right)) break;
        auto *w = qobject_cast<QQuickWindow *>(object);
        if (!w || !m_windows.value(w) || (w->activeFocusItem() && keepsArrows(w->activeFocusItem()))) break;
        QKeyEvent other(event->type(), key->key() == Qt::Key_Left ? Qt::Key_Right : Qt::Key_Left, key->modifiers(),
                        key->text(), key->isAutoRepeat(), key->count());
        m_swapping = true;
        QCoreApplication::sendEvent(object, &other);
        m_swapping = false;
        event->setAccepted(other.isAccepted());
        return true;
    }
    default: break;
    }
    return false;
}

void Turner::window(QQuickWindow *w)
{
    if (m_windows.contains(w)) return;
    QQuickItem *root = w->contentItem();
    const bool upright = uprightOf(root) == 1 || w->property("upright").toBool();   // a window that's never mirrored
    m_windows.insert(w, !upright);     // (its arrow keys are left as they are, too)
    connect(w, &QObject::destroyed, this, [this](QObject *o) { m_windows.remove(o); });
    if (upright) return;
    Entry e;
    e.up = new Upright(root, false);
    e.heard = QQuickItemPrivate::ChangeTypes(QQuickItemPrivate::Children | QQuickItemPrivate::Destroyed | QQuickItemPrivate::Geometry);
    m_items.insert(root, e);
    QQuickItemPrivate::get(root)->addItemChangeListener(this, e.heard);
    const auto children = root->childItems();
    for (QQuickItem *c : children) take(c, Turned);
}

void Turner::take(QQuickItem *item, Space outside)
{
    if (const auto it = m_items.constFind(item); it != m_items.constEnd()) {
        if (it->outside == outside) return;
        drop(item);
    }
    Entry e;
    e.outside = outside;
    e.inside = outside;
    bool flip = false, across = false;
    QMetaProperty p;
    const int own = uprightOf(item, &p);
    e.declares = p.isValid();
    const QMetaProperty path = outside == Turned && own < 0 ? pathOf(item) : QMetaProperty();
    e.tick = path.isValid() && isTick(path.read(item).toString());
    auto *text = qobject_cast<QQuickText *>(item);
    auto *input = qobject_cast<QQuickTextInput *>(item);
    auto *edit = qobject_cast<QQuickTextEdit *>(item);
    if (outside == InText) {
        if (text) across = true;
        e.inside = Straight;
    } else if (outside == Straight) {
        e.inside = Straight;
    } else if (own == 1) {
        flip = true;
        e.inside = Straight;
    } else if ((text || input || edit) && own != 0) {
        flip = true;
        e.inside = text ? Straight : InText;
    } else if (own == 0) {          // (a text too: an arrow drawn as a letter, "‹", turns)
        e.inside = Bare;
    } else if (outside == Turned && (e.tick || isPicture(item))) {
        flip = true;
        e.inside = Straight;
    }
    e.text = (text || input) && outside != Straight;
    if (flip || across) e.up = new Upright(item, across);
    e.heard = QQuickItemPrivate::ChangeTypes(QQuickItemPrivate::Destroyed | QQuickItemPrivate::Children);
    if (e.up) e.heard |= QQuickItemPrivate::Geometry;
    const bool follow = e.inside != Straight || e.up || e.declares || path.isValid();
    if (!follow) return;
    m_items.insert(item, e);
    QQuickItemPrivate::get(item)->addItemChangeListener(this, e.heard);
    if (e.declares && p.hasNotifySignal()) {
        static const QMetaMethod slot = staticMetaObject.method(staticMetaObject.indexOfSlot("uprightChanged()"));
        connect(item, p.notifySignal(), this, slot);
    }
    if (path.isValid() && path.hasNotifySignal()) {
        static const QMetaMethod slot = staticMetaObject.method(staticMetaObject.indexOfSlot("pathChanged()"));
        connect(item, path.notifySignal(), this, slot);
    }
    if (e.text) {
        align(item);
        if (text) connect(text, &QQuickText::horizontalAlignmentChanged, this, &Turner::alignmentChanged);
        else connect(input, &QQuickTextInput::horizontalAlignmentChanged, this, &Turner::alignmentChanged);
    }
    if (text) {
        connect(text, &QQuickText::leftPaddingChanged, this, &Turner::paddingChanged);
        connect(text, &QQuickText::rightPaddingChanged, this, &Turner::paddingChanged);
    }
    if (e.inside != Straight) {
        const auto children = item->childItems();
        for (QQuickItem *c : children) take(c, e.inside);
    }
}

void Turner::drop(QQuickItem *item)
{
    const auto it = m_items.constFind(item);
    if (it == m_items.constEnd()) return;
    const Entry e = *it;
    m_items.erase(it);
    QQuickItemPrivate::get(item)->removeItemChangeListener(this, e.heard);
    disconnect(item, nullptr, this, nullptr);
    delete e.up;
    if (e.text && qobject_cast<QQuickText *>(item)) align(item);   // ... and its words back where they were
    const auto children = item->childItems();
    for (QQuickItem *c : children) drop(c);
}

/** Left is right in a mirrored window, for texts that fill a row too: what
 *  isn't centred stands at the other side. (A long text someone writes keeps
 *  to its own language's side.) */
void Turner::align(QQuickItem *item)
{
    m_aligning = true;
    if (auto *t = qobject_cast<QQuickText *>(item)) {
        if (QQuickTextPrivate::get(t)->hAlignImplicit || t->hAlign() == QQuickText::AlignLeft) t->setHAlign(QQuickText::AlignRight);
        else if (t->hAlign() == QQuickText::AlignRight) t->setHAlign(QQuickText::AlignLeft);
    } else if (auto *i = qobject_cast<QQuickTextInput *>(item)) {
        if (QQuickTextInputPrivate::get(i)->hAlignImplicit || i->hAlign() == QQuickTextInput::AlignLeft) i->setHAlign(QQuickTextInput::AlignRight);
        else if (i->hAlign() == QQuickTextInput::AlignRight) i->setHAlign(QQuickTextInput::AlignLeft);
    }
    m_aligning = false;
}

void Turner::alignmentChanged()
{
    if (!m_aligning) align(qobject_cast<QQuickItem *>(sender()));
}

void Turner::paddingChanged()
{
    if (const auto it = m_items.constFind(static_cast<QQuickItem *>(sender())); it != m_items.constEnd() && it->up) it->up->moved();
}

void Turner::uprightChanged()
{
    auto *item = qobject_cast<QQuickItem *>(sender());
    const auto it = m_items.constFind(item);
    if (it == m_items.constEnd()) return;
    const Space outside = it->outside;
    drop(item);
    take(item, outside);
}

/** An icon that turns into a tick, or from one into something else. */
void Turner::pathChanged()
{
    auto *item = qobject_cast<QQuickItem *>(sender());
    const auto it = m_items.constFind(item);
    if (it == m_items.constEnd() || isTick(pathOf(item).read(item).toString()) == it->tick) return;
    const Space outside = it->outside;
    drop(item);
    take(item, outside);
}

void Turner::itemGeometryChanged(QQuickItem *item, QQuickGeometryChange change, const QRectF &)
{
    if (!change.horizontalChange()) return;
    if (const auto it = m_items.constFind(item); it != m_items.constEnd() && it->up) it->up->moved();
}

void Turner::itemChildAdded(QQuickItem *parent, QQuickItem *child)
{
    if (const auto it = m_items.constFind(parent); it != m_items.constEnd() && it->inside != Straight) take(child, it->inside);
}

void Turner::itemChildRemoved(QQuickItem *, QQuickItem *child)
{
    drop(child);
}

void Turner::itemDestroyed(QQuickItem *item)
{
    m_items.remove(item);   // its Upright goes with it
}
}
