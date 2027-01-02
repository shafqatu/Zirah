#pragma once
// Shared by the Zirah apps (Files and those to come): the desktop's look,
// window controls for apps that draw their own title bars, and start-up.
#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantMap>

class QWindow;
class QQmlApplicationEngine;

namespace zirah
{
/** True when a real GPU driver drives the first graphics card. */
bool gpuAccelerated();

/** Call before the QGuiApplication: software rendering without a GPU. */
void prepareRendering();

/**
 * The desktop's look as the shell saved it (~/.config/zirah/shell.json):
 * theme, accent, effects level, motion, fonts and text size. Follows changes live.
 */
class Appearance : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString theme READ theme NOTIFY changed)
    Q_PROPERTY(QString accent READ accent NOTIFY changed)
    Q_PROPERTY(QString level READ level NOTIFY changed)
    Q_PROPERTY(bool reduceMotion READ reduceMotion NOTIFY changed)
    Q_PROPERTY(bool dark READ dark NOTIFY changed)            // the theme's dark version
    Q_PROPERTY(QString effects READ effects NOTIFY changed)          // as chosen: Auto, Full, Balanced, Basic
    Q_PROPERTY(bool gpu READ gpu CONSTANT)                           // a real GPU draws (what the Auto choices follow)
    Q_PROPERTY(QString dockPosition READ dockPosition NOTIFY changed)
    Q_PROPERTY(QString uiFont READ uiFont NOTIFY changed)            // "" = the theme's
    Q_PROPERTY(QString monoFont READ monoFont NOTIFY changed)
    Q_PROPERTY(QString textSize READ textSize NOTIFY changed)        // Small, Default, Large, Larger
    Q_PROPERTY(bool nightLight READ nightLight NOTIFY changed)
    Q_PROPERTY(QVariantMap wallpapers READ wallpapers NOTIFY changed)   // theme → chosen wallpaper (see the shell)
    Q_PROPERTY(QVariantMap slideshow READ slideshow NOTIFY changed)     // {interval: "", "hour" or "day"; source: "mine", "all", "theme", "modern", "classic" or "technology"}
    Q_PROPERTY(QVariantMap topBar READ topBar NOTIFY changed)          // the top bar's settings as the shell keeps them (see the shell)
    Q_PROPERTY(QVariantMap prefs READ prefs NOTIFY changed)            // Desktop & Dock, Accessibility, Language & Region (see the shell)

  public:
    explicit Appearance(QObject *parent = nullptr);
    QString theme() const { return m_theme; }
    QString accent() const { return m_accent; }
    QString level() const { return m_level; }
    bool reduceMotion() const { return m_reduceMotion; }
    bool dark() const { return m_dark; }
    QString effects() const { return m_effects; }
    bool gpu() const { return m_gpu; }
    QString dockPosition() const { return m_dock; }
    QString uiFont() const { return m_uiFont; }
    QString monoFont() const { return m_monoFont; }
    QString textSize() const { return m_textSize; }
    bool nightLight() const { return m_nightLight; }
    QVariantMap wallpapers() const { return m_wallpapers; }
    QVariantMap slideshow() const { return m_slideshow; }
    QVariantMap topBar() const { return m_topBar; }
    QVariantMap prefs() const { return m_prefs; }
    /** How light each look's wallpaper is, {top, dark, light} by its name (the shell measures it: Theme.wallLights) */
    QVariantMap wallpaperLight() const { return m_wallpaperLight; }

    /** The professor's ring around the first of these words in this app's own windows
     *  (helpmark.h, Files' guide), for a minute at most; an empty list takes it away. */
    Q_INVOKABLE void point(const QStringList &words) { emit pointAsked(words); }
    /** Zirah Help: "app:org.zirah.Files", "page:displays", "find:rename", or "". */
    Q_INVOKABLE void openHelp(const QString &about);
    /** Help › Report a Problem… (CommandList.qml): the problem report about this app. */
    Q_INVOKABLE void reportProblem();
    /** The shell's Window card for `window` (the one in front), under its row at `x` on the screen. */
    Q_INVOKABLE bool windowMenu(QWindow *window, qreal x);

  signals:
    void changed();
    void pointAsked(const QStringList &words);
    void folderRead();   // something in ~/.config/zirah changed (helpmark.h follows it too)

  private:
    void load();
    void watch();
    QString m_path;
    QString m_theme = "Frosted";
    QString m_accent;
    QString m_level = "Basic";
    bool m_reduceMotion = false;
    bool m_dark = false;
    QString m_effects = "Auto", m_dock = "bottom", m_uiFont, m_monoFont, m_textSize = "Default";
    bool m_nightLight = false;
    QVariantMap m_wallpapers;
    QVariantMap m_wallpaperLight;
    QVariantMap m_slideshow;
    QVariantMap m_topBar;
    QVariantMap m_prefs;
    bool m_gpu = false;
    QFileSystemWatcher m_watcher;
    QTimer m_reload;
};

/** Window actions for apps that draw their own title bar. */
class WindowControl : public QObject
{
    Q_OBJECT

  public:
    using QObject::QObject;
    Q_INVOKABLE void startMove(QWindow *window);
    Q_INVOKABLE void toggleMaximize(QWindow *window);
    Q_INVOKABLE void minimize(QWindow *window);
};

/** The clipboard, for QML: Clipboard.copy(text). */
class Clipboard : public QObject
{
    Q_OBJECT

  public:
    using QObject::QObject;
    Q_INVOKABLE void copy(const QString &text);
};

/**
 * For tests: with ZIRAH_SNAPSHOT=/path/shot.png set, save the app's window
 * as a picture after ZIRAH_SNAPSHOT_DELAY ms (2500) and quit; ZIRAH_SNAPSHOT_SIZE=WxH
 * makes the window that size first (never under its minimum).
 */
void snapshotIfAsked();

/** Make Appearance, WindowControl and Clipboard available to QML as module Zirah.App;
 *  F1 and the rings of "Show me on my screen" come with it (helpmark.h), and
 *  the top bar's way to the windows' command lists (commandbridge.h). */
void registerAppTypes(QQmlApplicationEngine &engine);
}
