#pragma once
// Turning a window round for languages read from the right (Urdu, Pashto).
//
// The whole picture of a window is mirrored about its middle, and whatever has
// to be read or recognised the right way round (words, pictures, drawings) is
// mirrored back about its own middle. So every position in the QML files holds
// for both directions: what stands 12 from the left stands 12 from the right,
// a switch or a slider fills from the right, and the mouse follows, because
// Qt takes the pointer's place through the same mirror.
//
//   property bool upright: true     on any item: this part is never mirrored
//                                   (a clock's face, a play button, a keyboard)
//   property bool upright: false    its pictures turn round with it (an arrow)
//
// Icons drawn as a line (PathIcon's `path`) turn round like the rest, except a
// tick, which is known by its shape and stays as it is.
//
// Nothing here runs when the app isn't in such a language (language.cpp).
#include <QHash>
#include <QMetaObject>
#include <QObject>
#include <QtQuick/private/qquickitem_p.h>
#include <QtQuick/private/qquickitemchangelistener_p.h>

class QQuickWindow;

namespace zirah::language
{
class Upright;

class Turner : public QObject, public QQuickItemChangeListener
{
    Q_OBJECT

public:
    explicit Turner(QObject *parent = nullptr);
    /** Turn round every window of this program, those to come included. */
    void start();
    bool eventFilter(QObject *object, QEvent *event) override;

protected:
    void itemGeometryChanged(QQuickItem *item, QQuickGeometryChange change, const QRectF &old) override;
    void itemChildAdded(QQuickItem *parent, QQuickItem *child) override;
    void itemChildRemoved(QQuickItem *parent, QQuickItem *child) override;
    void itemDestroyed(QQuickItem *item) override;

private slots:
    void uprightChanged();      // an item's own `upright`
    void alignmentChanged();    // a text's horizontalAlignment
    void paddingChanged();
    void pathChanged();         // an icon's drawing

private:
    // What an item's children stand in
    enum Space {
        Turned,    // mirrored: words and pictures are turned back
        Bare,      // mirrored, pictures too (upright: false); words still turned back
        Straight,  // turned back already
        InText     // inside a text box, turned back: only words are put across from where they were
    };
    struct Entry {
        Space outside = Turned, inside = Turned;
        Upright *up = nullptr;
        QQuickItemPrivate::ChangeTypes heard;
        bool declares = false;   // it has an `upright` of its own
        bool text = false;
        bool tick = false;       // an icon that's a tick now (its `path`)
    };
    void window(QQuickWindow *w);
    void take(QQuickItem *item, Space outside);
    void drop(QQuickItem *item);
    void align(QQuickItem *item);
    QHash<QQuickItem *, Entry> m_items;
    QHash<QObject *, bool> m_windows;      // every window seen: whether it's turned round
    bool m_aligning = false;
    bool m_swapping = false;
};
}
