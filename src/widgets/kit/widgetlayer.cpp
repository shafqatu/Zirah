#include "widgetlayer.h"
#include <LayerShellQt/Window>
#include <QRectF>
#include <QRegion>
#include <QVariantMap>
#include <QWindow>
#include <atomic>

using LW = LayerShellQt::Window;

namespace
{
std::atomic_bool s_frozen{false};
}

void WidgetLayer::freeze() { s_frozen = true; }
bool WidgetLayer::frozen() { return s_frozen; }

void WidgetLayer::setup(QObject *window, int layer, int anchors, int exclusiveZone, int keyboard,
                        const QString &scope, int top, int right, int bottom, int left)
{
    if (s_frozen) return;
    auto *w = qobject_cast<QWindow *>(window);
    if (!w) return;
    LW *lw = LW::get(w);
    if (!lw) return;
    lw->setScope(scope);
    lw->setLayer(static_cast<LW::Layer>(layer));
    lw->setAnchors(LW::Anchors(static_cast<int>(anchors)));
    lw->setExclusiveZone(exclusiveZone);
    lw->setKeyboardInteractivity(static_cast<LW::KeyboardInteractivity>(keyboard));
    lw->setMargins(QMargins(left, top, right, bottom));
    lw->setScreenConfiguration(LW::ScreenFromQWindow);
    // A screen that goes away takes its widgets with it; the host places them again
    lw->setCloseOnDismissed(true);
}

void WidgetLayer::setMargins(QObject *window, int top, int right, int bottom, int left)
{
    if (auto *w = qobject_cast<QWindow *>(window)) LW::get(w)->setMargins(QMargins(left, top, right, bottom));
}

void WidgetLayer::setExclusiveZone(QObject *window, int zone)
{
    if (s_frozen) return;
    if (auto *w = qobject_cast<QWindow *>(window)) LW::get(w)->setExclusiveZone(zone);
}

void WidgetLayer::setKeyboard(QObject *window, int keyboard)
{
    if (s_frozen) return;
    if (auto *w = qobject_cast<QWindow *>(window))
        LW::get(w)->setKeyboardInteractivity(static_cast<LW::KeyboardInteractivity>(keyboard));
}

void WidgetLayer::setInputRect(QObject *window, int x, int y, int w, int h)
{
    if (auto *win = qobject_cast<QWindow *>(window)) win->setMask(QRegion(x, y, w, h));
}

void WidgetLayer::setInputRects(QObject *window, const QVariantList &rects)
{
    auto *win = qobject_cast<QWindow *>(window);
    if (!win) return;
    QRegion region;
    for (const QVariant &v : rects) {
        QRectF r = v.toRectF();
        if (r.isNull() && v.canConvert<QVariantMap>()) {
            const QVariantMap m = v.toMap();
            r = QRectF(m.value("x").toReal(), m.value("y").toReal(), m.value("width").toReal(), m.value("height").toReal());
        }
        if (r.width() > 0 && r.height() > 0) region += r.toAlignedRect();
    }
    // An empty mask means "everything" to Qt, so "nothing" is the window's one corner pixel
    if (region.isEmpty()) region = QRegion(0, 0, 1, 1);
    win->setMask(region);
}
