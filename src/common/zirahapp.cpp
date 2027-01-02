#include "zirahapp.h"
#include "caretrest.h"
#include "commandbridge.h"
#include "drawingcard.h"
#include "helpmark.h"
#include "nvidiaout.h"
#include "passwordboxes.h"
#include "snapshotcheck.h"
#include "surroundingcap.h"
#include "themeicon.h"
#include "texturesheets.h"
#include "tipwatch.h"
#include "windowlevel.h"
#include <algorithm>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QStandardPaths>
#include <QWindow>
#include <QClipboard>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QImage>
#include <QPixmap>
#include <QScreen>
#include <QtQml>
#include <cmath>
#if __has_include(<malloc.h>)   // glibc's; not on the Mac (the Mac Whiteboard builds this file too)
#include <malloc.h>
#endif
// (only in programs that have the bus: the keyring's prompt, for one, keeps away from it)
#if __has_include(<QDBusConnection>)
#include <QDBusConnection>
#include <QDBusMessage>
#define ZIRAH_APP_HAS_DBUS 1
#endif

namespace zirah
{
bool gpuAccelerated()
{
#ifdef Q_OS_MACOS
    return true;   // the Mac Whiteboard (src/whiteboard/files.cmake): Metal always draws
#endif
    // The same answer as /usr/bin/zirah-gpu-accelerated and the shell (drawingcard.h)
    return drawingcard::accelerated();
}

void prepareRendering()
{
    if (!gpuAccelerated() && !qEnvironmentVariableIsSet("QT_QUICK_BACKEND"))
        qputenv("QT_QUICK_BACKEND", "software");
    // A walled app that may not use the NVIDIA card never loads NVIDIA's
    // drivers, whose failed tries made a crash report each (nvidiaout.h)
    keepNvidiaOut();
    // Qt keeps the graphics driver's compiled programs in one folder for every
    // app (~/.cache/qtshadercache-<abi>), which any app can write. A walled
    // app takes no compiled code from there: no wall lets one write in it,
    // and those that may read the home folder would have run what others
    // wrote. Each try was refused, two DENIED lines in the journal for every
    // start (Chat and Scan on the Acer, 29 Dec 2026). Qt compiles the few
    // programs a window needs as it starts instead.
#ifdef __linux__
    if (nvidiaout::walled() && !qEnvironmentVariableIsSet("QT_DISABLE_SHADER_DISK_CACHE"))
        qputenv("QT_DISABLE_SHADER_DISK_CACHE", "1");
#endif
    smallTextureSheets();
    // Two of the C library's memory pools instead of one for each thread that
    // allocates (up to 8 per processor), which keep what was freed in them for
    // later: with a graphics card an app's drawing threads filled 11 to 16
    // pools, and Files, Control Panel and Notes were 3 to 18 MB bigger in
    // their first minute (measured 25 Dec 2026; docs/design.md, "Less power and
    // less memory"). Before the application object: no other thread yet.
#ifdef M_ARENA_MAX
    mallopt(M_ARENA_MAX, 2);
#endif
}
// Every app's text carets rest 10 s after the last key or click (caretrest.h)
Q_COREAPP_STARTUP_FUNCTION(restCaretsSoon)
// Every app's tips go away on a click or a key, and words cut short show in full (tipwatch.h)
Q_COREAPP_STARTUP_FUNCTION(watchTipsSoon)
// Every app's long lines stay typable: what the input method is told of them is cut short (surroundingcap.h)
Q_COREAPP_STARTUP_FUNCTION(keepSurroundingTextShort)

Appearance::Appearance(QObject *parent) : QObject(parent)
{
    m_gpu = gpuAccelerated();
    m_path = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/zirah/shell.json";
    // The shell replaces the file when it saves, so the folder is watched
    // too, and reads are batched.
    m_reload.setSingleShot(true);
    m_reload.setInterval(150);
    connect(&m_reload, &QTimer::timeout, this, [this] { load(); watch(); emit folderRead(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_reload, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_reload, qOverload<>(&QTimer::start));
    load();
    watch();
}

void Appearance::watch()
{
    const QString dir = QFileInfo(m_path).path();
    QDir().mkpath(dir);
    if (!m_watcher.directories().contains(dir)) m_watcher.addPath(dir);
    if (QFile::exists(m_path) && !m_watcher.files().contains(m_path)) m_watcher.addPath(m_path);
}

void Appearance::openHelp(const QString &about) { zirah::openHelp(about); }

// A right click on a Zirah app's title row: the shell's Window card, as for
// every window (src/shell, WindowMenu.qml). Only for the window in front; a
// sealed app may not reach the shell, nor a program without the bus, and
// then it has its own Window menu.
bool Appearance::windowMenu(QWindow *window, qreal x)
{
#ifndef ZIRAH_APP_HAS_DBUS
    Q_UNUSED(window) Q_UNUSED(x)
    return false;
#else
    if (!window || !window->isActive()) return false;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                    QStringLiteral("org.zirah.Shell"), QStringLiteral("WindowMenu"));
    m.setArguments({int(std::lround(qBound<qreal>(0, x, 100000)))});
    return QDBusConnection::sessionBus().call(m, QDBus::Block, 400).type() == QDBusMessage::ReplyMessage;
#endif
}

void Appearance::reportProblem() { zirah::openProblemReport(QGuiApplication::desktopFileName()); }

void Appearance::load()
{
    QFile f(m_path);
    QJsonObject o;
    if (f.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(f.read(64 * 1024)).object();

    static const QStringList themes{"Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"};
    const QString theme = o.value("theme").toString("Frosted");
    const QString effects = o.value("effects").toString("Auto");
    // Accessibility › Reduce transparency makes everything solid (the Basic look)
    const bool solid = o.value("prefs").toObject().value("a11y.solid").toBool(false);
    const QString level = solid ? QStringLiteral("Basic")
                        : effects == "Auto" ? (!m_gpu ? "Basic" : o.value("plain").toBool(false) ? "Balanced" : "Full")   // plain: no blur now, on battery (the shell)
                        : (QStringList{"Full", "Balanced", "Basic"}.contains(effects) ? effects : "Basic");
    const QString accent = o.value("accent").toString();
    const bool reduce = o.value("reduceMotion").toBool(false);
    const bool dark = o.value("dark").toBool(false);

    const QString t = themes.contains(theme) ? theme : "Frosted";
    const QString dock = o.value("dock").toString("bottom");
    const QString uiFont = o.value("uiFont").toString();
    const QString monoFont = o.value("monoFont").toString();
    const QString size = o.value("textSize").toString("Default");
    const bool night = o.value("nightLight").toBool(false);
    const QVariantMap walls = o.value("wallpapers").toObject().toVariantMap();
    const QVariantMap wallLight = o.value("wallpaperLight").toObject().toVariantMap();
    const QJsonObject slideObject = o.value("slideshow").toObject();
    const QVariantMap slide{{"interval", slideObject.value("interval").toString()},
                            {"source", slideObject.value("source").toString("mine")}};
    const QVariantMap topBar = o.value("topBar").toObject().toVariantMap();
    QVariantMap prefs = o.value("prefs").toObject().toVariantMap();
    zirah::windowlevel::migrate(prefs);             // 0.9.13's one window level, if the shell hasn't moved it yet
    if (prefs == m_prefs && t == m_theme && accent == m_accent && level == m_level && reduce == m_reduceMotion && dark == m_dark && effects == m_effects
        && dock == m_dock && uiFont == m_uiFont && monoFont == m_monoFont && size == m_textSize && night == m_nightLight
        && walls == m_wallpapers && wallLight == m_wallpaperLight && slide == m_slideshow && topBar == m_topBar)
        return;
    m_wallpapers = walls;
    m_wallpaperLight = wallLight;
    m_slideshow = slide;
    m_topBar = topBar;
    m_prefs = prefs;
    m_theme = t;
    m_accent = accent;
    m_level = level;
    m_reduceMotion = reduce;
    m_dark = dark;
    m_effects = effects;
    m_dock = dock;
    m_uiFont = uiFont;
    m_monoFont = monoFont;
    m_textSize = size;
    m_nightLight = night;
    emit changed();
}

void WindowControl::startMove(QWindow *window)
{
    if (window) window->startSystemMove();
}

void WindowControl::toggleMaximize(QWindow *window)
{
    if (!window) return;
    if (window->visibility() == QWindow::Maximized) window->showNormal();
    else window->showMaximized();
}

void WindowControl::minimize(QWindow *window)
{
    if (window) window->showMinimized();
}

void Clipboard::copy(const QString &text)
{
    QGuiApplication::clipboard()->setText(text);
}

// The app's own window: the one with a command list (CommandList.qml), not a
// thumbnail or an overlay that came up before it (Screenshot); else the first one shown
static QQuickWindow *snapshotWindow()
{
    QQuickWindow *pick = nullptr;
    for (QWindow *w : QGuiApplication::topLevelWindows()) {
        auto *qw = qobject_cast<QQuickWindow *>(w);
        if (!qw || !qw->isVisible()) continue;
        if (!pick) pick = qw;
        const auto objects = qw->findChildren<QObject *>();
        if (std::any_of(objects.begin(), objects.end(), [](QObject *o) { return o->property("zirahCommands").toBool(); })) return qw;
    }
    return pick;
}

void snapshotIfAsked()
{
    const QString path = qEnvironmentVariable("ZIRAH_SNAPSHOT");
    if (path.isEmpty()) return;
    const int delay = qEnvironmentVariableIntValue("ZIRAH_SNAPSHOT_DELAY");
    // ZIRAH_SNAPSHOT_SIZE=WxH: the window is made that size first, never under
    // its own minimum (the compositor keeps it there too), to see how it holds
    // together when it's made small
    const QStringList size = qEnvironmentVariable("ZIRAH_SNAPSHOT_SIZE").split(QLatin1Char('x'));
    if (size.size() == 2 && size[0].toInt() > 0 && size[1].toInt() > 0) {
        const QSize want(size[0].toInt(), size[1].toInt());
        QTimer::singleShot(400, [want] {
            if (QQuickWindow *w = snapshotWindow()) w->resize(want.expandedTo(w->minimumSize()));
        });
    }
    // ZIRAH_SNAPSHOT_HOVER=X,Y (in the window) or an item's objectName: the
    // pointer rests there first, and the picture shows its tip
    const QString hover = qEnvironmentVariable("ZIRAH_SNAPSHOT_HOVER");
    if (!hover.isEmpty()) {
        QTimer::singleShot(delay > 0 ? delay : 2500, [hover] {
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                auto *qw = qobject_cast<QQuickWindow *>(w);
                if (!qw || !qw->isVisible()) continue;
                QPointF at;
                const QStringList xy = hover.split(QLatin1Char(','));
                if (xy.size() == 2) {
                    at = QPointF(xy[0].toDouble(), xy[1].toDouble());
                } else if (auto *item = qw->contentItem()->findChild<QQuickItem *>(hover)) {
                    at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
                } else {
                    continue;
                }
                QEnterEvent enter(at, at, qw->mapToGlobal(at));
                QCoreApplication::sendEvent(qw, &enter);
                QMouseEvent move(QEvent::MouseMove, at, at, qw->mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(qw, &move);
                break;
            }
        });
    }
    // ZIRAH_SNAPSHOT_CLICK=X,Y (in the window) or an item's objectName: a click
    // there first, and the picture shows what it opened (a narrow window's sidebar:
    // its button is "sideButton", src/ui/SideButton.qml)
    const QString click = qEnvironmentVariable("ZIRAH_SNAPSHOT_CLICK");
    if (!click.isEmpty()) {
        QTimer::singleShot(delay > 0 ? delay : 2500, [click] {
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                auto *qw = qobject_cast<QQuickWindow *>(w);
                if (!qw || !qw->isVisible()) continue;
                QPointF at;
                const QStringList xy = click.split(QLatin1Char(','));
                if (xy.size() == 2) {
                    at = QPointF(xy[0].toDouble(), xy[1].toDouble());
                } else if (auto *item = qw->findChild<QQuickItem *>(click)) {   // (the window holds every item, some not under its contentItem)
                    at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
                } else {
                    continue;
                }
                QMouseEvent press(QEvent::MouseButtonPress, at, at, qw->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(qw, &press);
                QMouseEvent release(QEvent::MouseButtonRelease, at, at, qw->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(qw, &release);
                break;
            }
        });
    }
    QTimer::singleShot((delay > 0 ? delay : 2500) + (hover.isEmpty() && click.isEmpty() ? 0 : 1500), [path] {
        // ZIRAH_SNAPSHOT_SCREEN=1: what the screen got (the software renderer's own
        // drawing, read back from the window's screen) instead of a fresh drawing of it
        if (QQuickWindow *pick = snapshotWindow()) {
            // ZIRAH_SNAPSHOT_OVERLAPS=FILE: what collides in it, for a script (snapshotcheck.h)
            const QString overlaps = qEnvironmentVariable("ZIRAH_SNAPSHOT_OVERLAPS");
            if (!overlaps.isEmpty()) snapshotcheck::write(pick, overlaps);
            if (qEnvironmentVariableIntValue("ZIRAH_SNAPSHOT_SCREEN") == 1 && pick->screen())
                pick->screen()->grabWindow(pick->winId()).save(path);
            else
                pick->grabWindow().save(path);
        }
        QCoreApplication::exit(0);   // not quit(): a window that refuses to close would keep it running
    });
}

void registerAppTypes(QQmlApplicationEngine &engine)
{
    // Password boxes reach the typing service as password boxes (passwordboxes.h)
    keepPasswordBoxesPrivate();
    auto *appearance = new Appearance(&engine);
    auto *control = new WindowControl(&engine);
    qmlRegisterSingletonInstance("Zirah.App", 1, 0, "Appearance", appearance);
    qmlRegisterSingletonInstance("Zirah.App", 1, 0, "WindowControl", control);
    qmlRegisterSingletonInstance("Zirah.App", 1, 0, "Clipboard", new Clipboard(&engine));
    if (auto *theme = engine.singletonInstance<QObject *>("Zirah.Ui", "Theme")) {
        // Opened just this once (src/once/CONTRACT.md): the title bars leave room for the compositor's chip
        if (qEnvironmentVariableIsSet("ZIRAH_ONCE")) theme->setProperty("once", true);
        // Drawn without a graphics card (prepareRendering): PathIcon draws on a Canvas there
        if (qEnvironmentVariable("QT_QUICK_BACKEND").startsWith(QLatin1String("software"))
            || QQuickWindow::sceneGraphBackend().startsWith(QLatin1String("software")))
            theme->setProperty("softwareDrawing", true);
        // How see-through the windows are (Control Panel › Appearance › See-through
        // windows): every app's Theme follows it here, not in each app's Main.qml.
        // Since 0.9.14 every look opens (Gel's gel, the classic looks' slats,
        // Mono's dither) and each keeps its own level (prefs "look.window.glass"
        // and so on, 0..100, -1 Zirah's own; windowlevel.h), so a look switched
        // to brings back its own. Reduce transparency sets it to Solid, and
        // makes Glass's pane solid enamel (Theme.solid). How light each look's
        // wallpaper is, which the shell measures: Glass's pane and panels are
        // as strong as their words need over it (panetint.js).
        auto see = [appearance, theme] {
            theme->setProperty("winSee", zirah::windowlevel::see(appearance->prefs(), appearance->theme()));
            theme->setProperty("solid", appearance->prefs().value(QStringLiteral("a11y.solid")).toBool());
            theme->setProperty("wallLights", appearance->wallpaperLight());
        };
        see();
        QObject::connect(appearance, &Appearance::changed, theme, see);
    }
    // F1, and the professor's ring around a button (helpmark.h)
    auto *mark = new HelpMark(&engine);
    QObject::connect(appearance, &Appearance::folderRead, mark, &HelpMark::read);
    QObject::connect(appearance, &Appearance::pointAsked, mark, [mark](const QStringList &words) { mark->point(words); });
    // The windows' command lists, for the top bar and the check (commandbridge.h)
    new CommandBridge(&engine, appearance);
    // The app's own icon on its menu button (MenuButton's AppIcon, 0.9.7's slim
    // window rows) is an image://themeicon/ picture: most apps had no such
    // provider, so the button showed an empty tile and logged "Invalid image
    // provider" (Notes, 24 Dec 2026). An app that has its own keeps it.
    if (!engine.imageProvider(QStringLiteral("themeicon")))
        engine.addImageProvider(QStringLiteral("themeicon"), new ThemeIconProvider);
}
}
