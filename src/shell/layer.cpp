#include "layer.h"
#include "language.h"
#include <QQuickItem>
#include <QQuickWindow>
#include <LayerShellQt/Window>
#include <QGuiApplication>
#include <QHash>
#include <QPointer>
#include <QRegion>
#include <QScreen>
#include <QWindow>

using LW = LayerShellQt::Window;

// A layer-shell window goes on the screen it was made for: its host's (the
// screen's wallpaper window, its transient parent), else its own. LayerShellQt
// reads QWindow::screen() when the window is shown, but Qt picks a window's
// screen again from its position whenever its size changes, and a layer
// window's position means nothing (its anchors place it). So the screen is
// put back each time Qt moves it.
static QHash<QWindow *, QPointer<QScreen>> s_pinned;

static void pinToScreen(QWindow *w)
{
    QScreen *want = w->transientParent() ? w->transientParent()->screen() : w->screen();
    if (!want) return;
    const bool known = s_pinned.contains(w);
    s_pinned.insert(w, want);
    if (w->screen() != want) w->setScreen(want);
    if (known) return;
    QObject::connect(w, &QObject::destroyed, [w] { s_pinned.remove(w); });
    QObject::connect(w, &QWindow::screenChanged, w, [w](QScreen *now) {
        QScreen *want = s_pinned.value(w);
        if (want && now != want && QGuiApplication::screens().contains(want)) w->setScreen(want);
    });
}

// In a language read from the right the shell is turned round (src/language):
// what hangs from the bar's right end hangs from its left one, so left and
// right swap in anchors and margins. Not for a window placed where something
// is on the screen (property bool keepSides: true), nor the dock, whose side
// is the person's choice. An input rect is in the window's own (unturned)
// terms: turned too, unless the window is "upright".
static bool swapSides(const QWindow *w)
{
    return zirah::language::rightToLeft() && !w->property("keepSides").toBool();
}

static int swapped(const QWindow *w, int anchors)
{
    if (!swapSides(w)) return anchors;
    const int sides = anchors & (Layer::AnchorLeft | Layer::AnchorRight);
    return (anchors & ~sides) | (sides & Layer::AnchorLeft ? Layer::AnchorRight : 0) | (sides & Layer::AnchorRight ? Layer::AnchorLeft : 0);
}

static QMargins margins(const QWindow *w, int top, int right, int bottom, int left)
{
    return swapSides(w) ? QMargins(right, top, left, bottom) : QMargins(left, top, right, bottom);
}

void Layer::setup(QObject *window, int layer, int anchors, int exclusiveZone, int keyboard,
                  const QString &scope, int top, int right, int bottom, int left)
{
    auto *w = qobject_cast<QWindow *>(window);
    if (!w) return;
    pinToScreen(w);
    LW *lw = LW::get(w);
    lw->setScope(scope);
    lw->setLayer(static_cast<LW::Layer>(layer));
    lw->setAnchors(LW::Anchors(swapped(w, anchors)));
    lw->setExclusiveZone(exclusiveZone);
    lw->setKeyboardInteractivity(static_cast<LW::KeyboardInteractivity>(keyboard));
    lw->setMargins(margins(w, top, right, bottom, left));
    lw->setScreenConfiguration(LW::ScreenFromQWindow);
    pinToScreen(w);   // making the window (LW::get) may have moved it
}

// What's asked here reaches the compositor with the window's next picture, which a still
// window never draws: a new one, so it happens now
static void drawn(QWindow *w)
{
    if (auto *quick = qobject_cast<QQuickWindow *>(w); quick && quick->isVisible()) quick->update();
}

void Layer::setMargins(QObject *window, int top, int right, int bottom, int left)
{
    if (auto *w = qobject_cast<QWindow *>(window)) {
        LW::get(w)->setMargins(margins(w, top, right, bottom, left));
        drawn(w);
    }
}

void Layer::setExclusiveZone(QObject *window, int zone)
{
    if (auto *w = qobject_cast<QWindow *>(window)) LW::get(w)->setExclusiveZone(zone);
}

void Layer::setLayer(QObject *window, int layer)
{
    if (auto *w = qobject_cast<QWindow *>(window)) LW::get(w)->setLayer(static_cast<LW::Layer>(layer));
}

void Layer::setKeyboard(QObject *window, int keyboard)
{
    if (auto *w = qobject_cast<QWindow *>(window)) {
        LW::get(w)->setKeyboardInteractivity(static_cast<LW::KeyboardInteractivity>(keyboard));
        drawn(w);
    }
}

void Layer::setInputRect(QObject *window, int x, int y, int w, int h)
{
    auto *win = qobject_cast<QWindow *>(window);
    if (!win) return;
    if (zirah::language::rightToLeft() && !win->property("upright").toBool()) x = win->width() - x - w;
    win->setMask(QRegion(x, y, w, h));
}

void Layer::setInputRects(QObject *window, const QVariantList &rects)
{
    auto *win = qobject_cast<QWindow *>(window);
    if (!win) return;
    const bool turned = zirah::language::rightToLeft() && !win->property("upright").toBool();
    QRegion region;
    for (const QVariant &v : rects) {
        QRect r = v.toRectF().toAlignedRect();
        if (turned) r.moveLeft(win->width() - r.x() - r.width());
        if (r.isValid()) region += r;
    }
    // (never nothing at all: an empty mask takes every click)
    win->setMask(region.isEmpty() ? QRegion(0, 0, 1, 1) : region);
}
