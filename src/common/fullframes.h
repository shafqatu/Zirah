#pragma once
// Whole-frame painting for Qt Quick's software renderer on Wayland, for the
// frames that need it.
//
// The software renderer repaints only the parts of a window that changed and
// relies on the buffer it draws into holding the previous frame. When the
// compositor still holds the last buffer, Qt Wayland 6.8 draws into another
// one: into one it has used before, it first copies what changed since
// (qwaylandshmbackingstore.cpp, recreateBackBufferIfNeeded), but a buffer it
// has just made starts empty and nothing is copied into it, so the unchanged
// parts come out transparent: panels appear in pieces, more often on slow
// machines. So a frame drawn into a buffer Qt has just made is painted whole.
//
// Every other frame is painted in part, and the compositor is told only that
// part changed. Until 9 Dec 2026 every frame was whole: a blinking text
// cursor, a hover highlight or Task Manager's tick redrew the whole window,
// and Wayfire, drawing in software on one core without a GPU, then redrew the
// whole window too (30-45 ms a frame; Wayfire at half a core with the pointer
// over Task Manager's list). Wayfire there keeps a window's last buffer until
// it has drawn it (some 30 ms), so a second frame soon after lands in the
// other buffer: that switch is copied by Qt, not painted whole.
//
// Only used with the software renderer (machines without a usable GPU); with
// a GPU, Qt renders every frame in full anyway.
//
// Shapes (10 Dec 2026). Qt 6.8's software renderer draws a QSGRenderNode -
// every Shape, so every PathIcon - when it is new or has moved, even when it
// lies wholly outside its clip: it then hands the node an empty clip
// (qsgsoftwarerenderablenode.cpp, renderNode), which QQuickShape reads as no
// clip at all (qquickshapesoftwarerenderer.cpp), so the shape is painted at
// its place over whatever is there, and nothing notes that it was. Cards
// scrolled out of the Store's lists left their badges and stars above and
// below the list. When every frame was whole the next frame wiped them; now
// a frame in which that happened is followed by one painted whole.
//
// A screen's scale (24 Dec 2026). Qt Wayland 6.8 takes any free buffer of the
// right size in pixels (getBuffer), whatever scale it was made for, and the
// renderer paints at the scale of the picture it is given. A window as big as
// its screen keeps its size in pixels when the scale changes (1440x900 points
// at 200% is the 2880x1800 it was at 100%), so a buffer made before the change
// can come back after it: the frame drawn there is half size, in the top-left
// quarter. The desktop's wallpaper did that now and then after a login at
// 200% without a GPU (the shell starts at 100% and sets the screen's size
// after: applyDisplays) whenever its newer buffer was still the compositor's.
// So a buffer made for another scale is given the window's before it is drawn
// into, and that frame is painted whole.

#include <QBackingStore>
#include <QGuiApplication>
#include <QImage>
#include <QList>
#include <QQuickWindow>
#include <memory>
#include <QtQuick/private/qquickwindow_p.h>
#include <QHash>
#include <QSGRenderNode>
#include <QTimer>
#include <QTransform>
#include <QtQuick/private/qsgabstractsoftwarerenderer_p.h>
#include <QtQuick/private/qsgsoftwarerenderablenode_p.h>
#include <QtQuick/private/qsgsoftwarerenderloop_p.h>

namespace zirah {

/** The buffer the window's next frame will be drawn into, as a number that is
    new for each buffer Qt makes; 0 if it can't be told (then paint it whole).
    A buffer made for another scale than the window's now gets the window's,
    and `rescaled` says so (then paint it whole too). */
// (no_sanitize "vptr": in a memory checker build, UBSan's check of the cast
// below needs the type information of Qt's private render loop, which Qt
// doesn't export, and no program using this would link; 0.9.8)
__attribute__((no_sanitize("vptr")))
inline quint64 nextFrameBuffer(QQuickWindow *window, bool *rescaled = nullptr)
{
    if (rescaled) *rescaled = false;
    // The software render loop (the only one used here: QSG_RENDER_LOOP isn't set)
    // keeps each window's backing store
    QSGRenderLoop *loop = QSGRenderLoop::instance();
    if (!loop || !loop->inherits("QSGSoftwareRenderLoop")) return 0;
    QBackingStore *store = static_cast<QSGSoftwareRenderLoop *>(loop)->m_backingStores.value(window);
    if (!store) return 0;
    // What the renderer itself does first: this picks the buffer, making a new
    // one if the compositor holds all the others
    store->beginPaint(QRegion());
    QPaintDevice *device = store->paintDevice();
    store->endPaint();
    if (!device || device->devType() != QInternal::Image) return 0;
    auto *image = static_cast<QImage *>(device);
    // Made before the screen's scale changed (see above). The picture is the
    // buffer's own memory, held by nothing else (isDetached), so this changes
    // only the scale it is painted at, not where it is painted.
    const qreal scale = window->devicePixelRatio();
    if (!qFuzzyCompare(image->devicePixelRatio(), scale) && image->isDetached()) {
        image->setDevicePixelRatio(scale);
        if (rescaled) *rescaled = true;
    }
    // The image's serial number: new for a new buffer even at a reused address
    // (the low half counts writes to the same image)
    return quint64(image->cacheKey()) >> 32;
}

// The renderer's list of what it draws (protected; read through a member pointer)
struct RenderListAccess : QSGAbstractSoftwareRenderer
{
    using QSGAbstractSoftwareRenderer::renderableNodes;
};

/** Whether the frame just drawn painted a Shape (any render node) that lies
    wholly outside its clip: one new since the last frame, or moved. `seen`
    keeps where each was, for the next frame. */
inline bool drewOutsideClip(QSGAbstractSoftwareRenderer *renderer, QHash<const void *, QTransform> *seen)
{
    const QVector<QSGSoftwareRenderableNode *> &nodes = (renderer->*(&RenderListAccess::renderableNodes))();
    QHash<const void *, QTransform> now;
    bool drew = false;
    for (const QSGSoftwareRenderableNode *n : nodes) {
        if (n->type() != QSGSoftwareRenderableNode::RenderNode) continue;
        now.insert(n, n->transform());
        // Clipped away entirely (its bounds meet nothing of its clip), yet
        // something to paint and seen at all
        if (!n->boundingRectMax().isEmpty() || qFuzzyIsNull(n->opacity())) continue;
        const auto *node = static_cast<const QSGRenderNode *>(n->handle());
        if ((node->flags() & QSGRenderNode::BoundedRectRendering) && node->rect().isEmpty()) continue;
        const auto was = seen->constFind(n);
        if (was == seen->cend() || *was != n->transform()) drew = true;
    }
    seen->swap(now);
    return drew;
}

inline void paintWholeFrames(QQuickWindow *window)
{
    if (!window || QQuickWindow::sceneGraphBackend() != QLatin1String("software"))
        return;
    // Once per window (the shell also asks for windows it makes later)
    if (window->property("zirahWholeFrames").toBool()) return;
    window->setProperty("zirahWholeFrames", true);
    // The buffers already drawn into (Qt keeps at most five a window)
    auto known = std::make_shared<QList<quint64>>();
    // Shapes painted outside their clip in the last frame: this one is whole
    auto wipe = std::make_shared<bool>(false);
    auto shapes = std::make_shared<QHash<const void *, QTransform>>();
    QObject::connect(window, &QQuickWindow::beforeRendering, window, [window, known, wipe] {
        // The software render loop renders on the GUI thread, right after this signal.
        auto *renderer = dynamic_cast<QSGAbstractSoftwareRenderer *>(QQuickWindowPrivate::get(window)->renderer);
        if (!renderer) return;
        bool rescaled = false;
        const quint64 buffer = nextFrameBuffer(window, &rescaled);
        const bool newBuffer = buffer == 0 || !known->contains(buffer);
        if (!newBuffer && !*wipe && !rescaled) return;
        *wipe = false;
        renderer->markDirty();
        if (!newBuffer || buffer == 0) return;
        known->append(buffer);
        if (known->size() > 8) known->removeFirst();
    }, Qt::DirectConnection);
    QObject::connect(window, &QQuickWindow::afterRendering, window, [window, wipe, shapes] {
        auto *renderer = dynamic_cast<QSGAbstractSoftwareRenderer *>(QQuickWindowPrivate::get(window)->renderer);
        if (!renderer || !drewOutsideClip(renderer, shapes.get()) || *wipe) return;
        // One more frame, painted whole, once this one is out (it changes
        // nothing that moves, so it asks for no further one)
        *wipe = true;
        QTimer::singleShot(0, window, [window] { window->update(); });
    }, Qt::DirectConnection);
}

inline void paintWholeFramesForAllWindows()
{
    for (QWindow *w : QGuiApplication::topLevelWindows())
        if (auto *qw = qobject_cast<QQuickWindow *>(w))
            paintWholeFrames(qw);
}

} // namespace zirah
