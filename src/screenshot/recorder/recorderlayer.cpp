#include "recorderlayer.h"
#include "fullframes.h"

#include <LayerShellQt/Window>
#include <QGuiApplication>
#include <QRegion>
#include <QScreen>
#include <QWindow>

using LW = LayerShellQt::Window;

static bool wayland()
{
    return QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
}

static QScreen *screenNamed(const QString &name)
{
    for (QScreen *s : QGuiApplication::screens())
        if (s->name() == name) return s;
    return QGuiApplication::primaryScreen();
}

void RecorderLayer::setup(QObject *window, const QString &scope, const QString &screen, int x, int y, int layer, int keyboard)
{
    auto *w = qobject_cast<QWindow *>(window);
    if (!w) return;
    paintWhole(w);
    if (QScreen *s = screenNamed(screen)) w->setScreen(s);
    // Layer shell is Wayland's; elsewhere (tests on the offscreen platform)
    // the window stays an ordinary one.
    if (!wayland()) return;
    // Before the window has a surface: LayerShellQt turns this one window
    // (only it) into a layer surface.
    LW *lw = LW::get(w);
    lw->setScope(scope);
    lw->setLayer(layer == Top ? LW::LayerTop : LW::LayerOverlay);
    lw->setAnchors(LW::Anchors(LW::AnchorTop | LW::AnchorLeft));
    lw->setExclusiveZone(-1);
    lw->setKeyboardInteractivity(static_cast<LW::KeyboardInteractivity>(keyboard));
    lw->setMargins(QMargins(x, y, 0, 0));
    lw->setScreenConfiguration(LW::ScreenFromQWindow);
}

void RecorderLayer::paintWhole(QObject *window)
{
    // Same guard as the app's ScreenshotApp::paintWhole, so the two never both hook a window.
    auto *w = qobject_cast<QQuickWindow *>(window);
    if (!w || w->property("_zirahWhole").toBool()) return;
    w->setProperty("_zirahWhole", true);
    zirah::paintWholeFrames(w);
}

void RecorderLayer::moveTo(QObject *window, int x, int y)
{
    if (auto *w = qobject_cast<QWindow *>(window); w && wayland()) LW::get(w)->setMargins(QMargins(x, y, 0, 0));
}

void RecorderLayer::setKeyboard(QObject *window, int keyboard)
{
    if (auto *w = qobject_cast<QWindow *>(window); w && wayland())
        LW::get(w)->setKeyboardInteractivity(static_cast<LW::KeyboardInteractivity>(keyboard));
}

void RecorderLayer::setInputRect(QObject *window, int x, int y, int w, int h)
{
    // An empty mask would mean "everywhere": keep at least one pixel.
    if (auto *win = qobject_cast<QWindow *>(window)) win->setMask(QRegion(x, y, qMax(1, w), qMax(1, h)));
}

QString RecorderLayer::screenAt(int x, int y) const
{
    for (QScreen *s : QGuiApplication::screens())
        if (s->geometry().contains(x, y)) return s->name();
    return QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->name() : QString();
}

QRect RecorderLayer::screenRect(const QString &name) const
{
    QScreen *s = screenNamed(name);
    return s ? s->geometry() : QRect();
}
