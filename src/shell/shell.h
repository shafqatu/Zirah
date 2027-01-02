#pragma once
#include "kernelnews.h"
#include "minuteclock.h"
#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QHash>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QRect>
#include <QSet>
#include <functional>

class Apps;
class ActivityMonitor;
class PrivacyMonitor;
class WayfireIpc;
class QProcess;
class SessionSettings;
class OnBattery;
class QFileSystemWatcher;

// Everything the shell's QML needs from the system, in one place.
// Exposed to QML as the singleton "Shell".
class ShellController : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Shell)
    QML_SINGLETON

    // Look
    Q_PROPERTY(QString themeName READ themeName WRITE setThemeName NOTIFY settingsChanged)
    Q_PROPERTY(QString accent READ accent WRITE setAccent NOTIFY settingsChanged)
    Q_PROPERTY(QString effects READ effects WRITE setEffects NOTIFY settingsChanged)
    Q_PROPERTY(QString level READ level NOTIFY settingsChanged)      // Full, Balanced or Basic
    Q_PROPERTY(bool reduceMotion READ reduceMotion WRITE setReduceMotion NOTIFY settingsChanged)
    // The theme's dark version (Frosted Night, Glass Midnight…)
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY settingsChanged)
    Q_PROPERTY(QString dockPosition READ dockPosition WRITE setDockPosition NOTIFY settingsChanged)   // bottom, left, right
    Q_PROPERTY(QString uiFont READ uiFont NOTIFY settingsChanged)        // "" = the theme's own
    Q_PROPERTY(QString monoFont READ monoFont NOTIFY settingsChanged)
    Q_PROPERTY(QString textSize READ textSize WRITE setTextSize NOTIFY settingsChanged)   // Small, Default, Large, Larger
    Q_PROPERTY(bool nightLight READ nightLight WRITE setNightLight NOTIFY settingsChanged)
    // The screen the top bar, the dock and the desktop's icons are on (its
    // port name, as QScreen::name gives it); the others show their wallpaper
    Q_PROPERTY(QString mainScreen READ mainScreen NOTIFY screensChanged)
    Q_PROPERTY(QString wallpaper READ wallpaper NOTIFY settingsChanged)   // the current theme's picture: id, path or ""
    Q_PROPERTY(QString gpuName READ gpuName CONSTANT)
    Q_PROPERTY(bool gpuAccelerated READ gpuAccelerated CONSTANT)
    // Apps and windows
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
    Q_PROPERTY(QStringList pinned READ pinned WRITE setPinned NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList windows READ windows NOTIFY windowsChanged)
    Q_PROPERTY(QVariantMap focused READ focused NOTIFY windowsChanged)
    // The window menu (WindowMenu.qml): which window, and where on the main screen
    // it opens ({id, x, y}: x, y on that screen, y under the bar; -1 for its spot)
    Q_PROPERTY(QVariantMap windowMenu READ windowMenu NOTIFY windowMenuChanged)
    Q_PROPERTY(QVariantMap arrange READ arrange NOTIFY arrangeChanged)
    Q_PROPERTY(QVariantList screensHere READ screensHere NOTIFY screensHereChanged)
    Q_PROPERTY(bool dockCovered READ dockCovered NOTIFY windowsChanged)
    Q_PROPERTY(QStringList launching READ launching NOTIFY launchingChanged)
    Q_PROPERTY(int workspace READ workspace NOTIFY workspaceChanged)
    Q_PROPERTY(int workspaceCount READ workspaceCount NOTIFY workspaceChanged)
    Q_PROPERTY(bool compositorConnected READ compositorConnected NOTIFY compositorChanged)
    // Panels
    Q_PROPERTY(QString openPanel READ openPanel WRITE setOpenPanel NOTIFY openPanelChanged)
    // Facts
    Q_PROPERTY(QString timeText READ timeText NOTIFY clockChanged)
    Q_PROPERTY(QString dateText READ dateText NOTIFY clockChanged)
    Q_PROPERTY(QString longDateText READ longDateText NOTIFY clockChanged)
    Q_PROPERTY(QString weekText READ weekText NOTIFY clockChanged)          // "W49", or "" when it's switched off
    Q_PROPERTY(QString longWeekText READ longWeekText NOTIFY clockChanged)  // "Week 49", always
    Q_PROPERTY(QVariantMap network READ network NOTIFY factsChanged)
    Q_PROPERTY(QVariantMap battery READ battery NOTIFY factsChanged)
    Q_PROPERTY(QVariantMap sound READ sound NOTIFY factsChanged)
    Q_PROPERTY(QVariantMap brightness READ brightness NOTIFY factsChanged)
    Q_PROPERTY(QVariantMap security READ security NOTIFY factsChanged)
    Q_PROPERTY(QVariantMap bluetooth READ bluetooth NOTIFY factsChanged)
    // The top bar: {style: symbols|readings|island|custom, activity: off|bars|graphs|numbers,
    //  size: compact|standard|large, meters: {cpu, gpu, mem, swap: bool}, custom: {item: symbol|reading|hidden}}
    // "activity" is what the bar shows; what was chosen (auto by default) is in shell.json
    // and in "activityChoice": auto is graphs with a GPU and off without one (barActivity())
    Q_PROPERTY(QVariantMap topBar READ topBar NOTIFY settingsChanged)
    // The top bar is being arranged on the bar itself (ArrangeBar.qml): right-click › Arrange the top bar…
    Q_PROPERTY(bool arrangingBar READ arrangingBar NOTIFY arrangingBarChanged)
    // Control Panel › Desktop & Dock, Accessibility, Language & Region: flat keys
    // ("dock.size", "corner.tl", "a11y.invert"…), see prefSpecs() in shell.cpp
    Q_PROPERTY(QVariantMap prefs READ prefs NOTIFY settingsChanged)
    Q_PROPERTY(int barHeight READ barHeight NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap activity READ activity NOTIFY activityChanged)
    Q_PROPERTY(QVariantMap privacy READ privacy NOTIFY privacyChanged)
    Q_PROPERTY(QString userName READ userName CONSTANT)
    Q_PROPERTY(QString fullName READ fullName CONSTANT)
    Q_PROPERTY(bool isAdmin READ isAdmin CONSTANT)        // in the administrators' group (sudo)
    // The power menu's question: "" | "logout" | "restart" | "shutdown", and
    // the seconds until it happens by itself
    Q_PROPERTY(QString powerAsk READ powerAsk NOTIFY powerChanged)
    Q_PROPERTY(int powerSeconds READ powerSeconds NOTIFY powerChanged)
    // "asking" (the question), "closing" (apps were asked to close) or
    // "waiting" (an app is still open, maybe asking about unsaved work)
    Q_PROPERTY(QString powerStage READ powerStage NOTIFY powerChanged)
    // Logging out now: every app has closed, and Zirah's lit steel covers the
    // screen until the session ends (GoodbyeScreen.qml)
    Q_PROPERTY(bool leaving READ leaving NOTIFY leavingChanged)
    Q_PROPERTY(QString hostName READ hostName CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString keyboardLayout READ keyboardLayout CONSTANT)

public:
    explicit ShellController(QObject *parent = nullptr);
    static ShellController *instance();

    QString themeName() const { return m_theme; }
    void setThemeName(const QString &t);
    QString accent() const { return m_accent; }
    void setAccent(const QString &a);
    QString effects() const { return m_effects; }
    void setEffects(const QString &e);
    QString level() const;
    bool reduceMotion() const { return m_reduceMotion; }
    void setReduceMotion(bool r);
    bool dark() const { return m_dark; }
    void setDark(bool on);
    QString dockPosition() const { return m_dockPosition; }
    void setDockPosition(const QString &p);
    QString uiFont() const { return m_uiFont; }
    QString monoFont() const { return m_monoFont; }
    void setFonts(const QString &ui, const QString &mono);
    QString textSize() const { return m_textSize; }
    void setTextSize(const QString &s);
    bool nightLight() const { return m_nightLight; }
    void setNightLight(bool on);
    /** Night light's hours and warmth: mode "sun" (sunset to sunrise where the time zone is) or "hours"
        (from → to, "HH:MM"); temperature in kelvin at night (3000–5500). */
    void setNightLightOptions(const QString &mode, const QString &from, const QString &to, int temperature);
    QString mainScreen() const { return m_mainScreen; }
    // Zirah Remote's covered screen (remotecover.h): while covered, the bar
    // and the rest of the main screen's parts are on its twin (twin: "" when
    // uncovered); this computer's own main screen meanwhile
    void coverMain(const QString &twin);
    QString ownMainScreen() const { return m_ownMain.isEmpty() ? m_mainScreen : m_ownMain; }
    /** Screens as ~/.config/zirah/displays.json has them: sizes, places, the main screen, mirroring. */
    void applyDisplays();
    /** A window made after start-up (another screen's wallpaper, the bar on a new main screen):
        keep its frames complete like the others (see fullframes.h). */
    Q_INVOKABLE void prepareWindow(QObject *window);
    /** The same for a screen's desktop window (ScreenDesktop.qml), before it's first shown, and
        drawn without a depth and stencil buffer: nothing in it needs them, and at the screen's
        size they took about 20 MB of the graphics card's memory each (docs/design.md, "Less power
        and less memory"). */
    Q_INVOKABLE void prepareDesktopWindow(QObject *window);
    /** Size and lay out a hidden window's items now (Qt does it only as it shows it and
        draws a frame), so a panel about to be shown knows its real size first (Presence.qml). */
    Q_INVOKABLE void polishNow(QObject *window);
    /** Give back what a hidden window drew with: its drawing thread, its part of the graphics
        card's memory and its pictures there. It makes them again when it's next shown (Presence.qml). */
    Q_INVOKABLE void letGo(QObject *window);
    /** A window left one pixel wide or high by going on the screen gets the size it had before (Presence.qml). */
    Q_INVOKABLE void unsquash(QObject *window, int width, int height);
    /** Give memory the shell has freed back to the system, once things have settled. */
    void trimSoon(int ms = 3000);
    QString wallpaper() const;
    /** A theme's wallpaper: a Zirah wallpaper id, a picture's path, "pattern" for the theme's own, or "" for the default. */
    Q_INVOKABLE void setWallpaper(const QString &theme, const QString &value);
    /** Copy a picture into your wallpapers and show it on the current theme; "" or why not. */
    Q_INVOKABLE QString setWallpaperFromFile(const QString &path);
    /** Change the wallpaper by itself: interval "", "hour" or "day"; source "mine" or "all". */
    Q_INVOKABLE void setSlideshow(const QString &interval, const QString &source);
    /** "off", "on", or "unsupported" when the screen refuses colour changes (many VMs). */
    QString nightLightStatus() const;
    QString gpuName() const { return m_gpuName; }
    bool gpuAccelerated() const { return m_gpuAccelerated; }

    QVariantList apps() const;
    QStringList pinned() const { return m_pinned; }
    void setPinned(const QStringList &p);
    QVariantList windows() const { return m_windows; }
    QVariantMap focused() const { return m_focused; }
    bool dockCovered() const { return m_dockCovered; }
    QStringList launching() const { return m_launching.keys(); }
    int workspace() const { return m_workspace; }
    int workspaceCount() const { return m_workspaceCount; }
    bool compositorConnected() const;
    QString openPanel() const { return m_openPanel; }
    void setOpenPanel(const QString &p);

    QString timeText() const { return m_timeText; }
    QString dateText() const { return m_dateText; }
    QString longDateText() const { return m_longDateText; }
    QString weekText() const { return m_weekText; }
    QString longWeekText() const { return m_longWeekText; }
    QVariantMap network() const { return m_network; }
    QVariantMap battery() const { return m_battery; }
    QVariantMap sound() const { return m_sound; }
    QVariantMap brightness() const { return m_brightness; }
    QVariantMap security() const { return m_security; }
    QVariantMap bluetooth() const { return m_bluetooth; }
    QVariantMap topBar() const;
    QVariantMap prefs() const { return m_prefs; }
    // "" or why not
    Q_INVOKABLE QString setPref(const QString &key, const QVariant &value);
    /** The home folders were renamed (Guide.renameFolders): old path → new, for the wallpapers */
    Q_INVOKABLE void foldersMoved(const QVariantMap &moved);
    // A hot corner was reached (tl, bl, br): do what it was set to, on the screen it's on
    // (Wayfire's output ID; -1: the one in front)
    Q_INVOKABLE void corner(const QString &which, int screen = -1);
    Q_INVOKABLE void toggleInvert();
    // A Mac keyboard's key or a touchpad gesture (src/input-plugin), or a sound/brightness key
    Q_INVOKABLE void inputAction(const QString &what);
    // Super+V and Super+.: clipboard history and the emoji picker (ClipboardPanel.qml, EmojiPicker.qml)
    Q_INVOKABLE void openClipboard() { closePanels(); emit clipboardRequested(); }
    Q_INVOKABLE void openEmoji() { closePanels(); emit emojiRequested(); }
    // The pointer's size changed (Keyboard & Mouse, Accessibility): apps opened from now on, and the next login
    void pointerChanged();
    int barHeight() const;
    QVariantMap activity() const;
    QVariantMap privacy() const { return m_privacyView; }
    /** Change one top-bar setting: style, activity, size, meter.NAME (on/off), item.NAME (symbol/reading),
        layout (JSON: {start, middle, end}), preset (own, clock, basics), show.ITEM (on/off), light.NAME (on/off)
        or keyboard (flag, letters). */
    Q_INVOKABLE void setTopBar(const QString &key, const QString &value);
    bool arrangingBar() const { return m_arrangingBar; }
    Q_INVOKABLE void arrangeBar(bool on);
    // Where a top-bar item that opens a panel is, so the panel opens under it
    // (Popup.qml): {x, w, zone} in the bar's own terms; set before the panel opens
    Q_INVOKABLE void setBarPlace(const QString &panel, const QVariantMap &place) { m_barPlaces.insert(panel, place); }
    Q_INVOKABLE QVariantMap barPlace(const QString &panel) const { return m_barPlaces.value(panel).toMap(); }
    QString userName() const;
    QString fullName() const;
    QString hostName() const;
    QString version() const;
    QString keyboardLayout() const;

    // Apps and windows
    Q_INVOKABLE bool launch(const QString &appId);
    Q_INVOKABLE void launchOrFocus(const QString &appId);
    // An app with arguments (the Look up card's "Open in Dictionary": the word)
    Q_INVOKABLE bool launchArgs(const QString &appId, const QStringList &args);
    // A web app's own menu (org.zirah.Site.*): back, forward, reload, open (in Firefox), home
    Q_INVOKABLE void siteCommand(const QString &appId, const QString &what);
    Q_INVOKABLE QVariantMap app(const QString &appId) const;
    Q_INVOKABLE QString appIdForWindow(const QString &waylandAppId) const;
    Q_INVOKABLE void focusWindow(int viewId);
    Q_INVOKABLE void minimizeWindow(int viewId, bool minimized);
    Q_INVOKABLE void closeWindow(int viewId);
    Q_INVOKABLE void toggleMaximize(int viewId);
    Q_INVOKABLE void toggleFullscreen(int viewId);
    /**
     * The window's menu, the shell's Window card: from its frame's Window word or
     * a right click on its row (x, y on the whole desktop, `output` the screen it's
     * on), a right click on a Zirah app's own row (x from the window's left, y -1)
     * or Alt+Space (x, y -1: at the window's top-left corner).
     */
    Q_INVOKABLE void openWindowMenu(int viewId, int x = -1, int y = -1, const QString &output = QString());
    QVariantMap windowMenu() const { return m_windowMenu; }
    Q_INVOKABLE void toggleOnTop(int viewId);   // pinned above other windows, or not
    Q_INVOKABLE void snapWindow(int viewId, const QString &slot);   // l, r, c, tl, tr, bl, br, restore
    /**
     * Arrange (ArrangeScreen.qml, the board SnapLayoutsA): the card under a
     * window's maximize button. The desktop asks for it (src/desktop-plugin/
     * arrange.hpp: a frame's button, or an app's own after its checks);
     * openArrange is Super+Shift+M's, for the window in front. `arrange` is
     * {id, output, x, y, width, height (the button, on that screen), how:
     * "pointer" | "key" | "rest", layout, part, at}; empty while closed.
     */
    QVariantMap arrange() const { return m_arrange; }
    QVariantList screensHere() const { return m_screens; }   // {name, x, y, width, height, area}
    Q_INVOKABLE void openArrange(int viewId);
    /** A part picked on the Window card's little screens: Fill the rest of that screen next */
    Q_INVOKABLE void arrangeRest(int viewId, const QString &layout, int part);
    Q_INVOKABLE void closeArrange();
    /** Fill the rest is up: a pointer resting on another button doesn't take it away */
    Q_INVOKABLE void arrangeFills() { m_arrangeFills = true; }
    /**
     * The window to a part of its screen's free area, in fractions of that area,
     * beside the snapped windows there (the desktop makes room: src/desktop-plugin/
     * sizes.hpp); `slot`: grid's name for the part, when it has one (l, r, tl…)
     */
    Q_INVOKABLE void placeWindow(int viewId, double x, double y, double width, double height,
                                 const QString &slot = QString());
    /** The window to the screen of that name, in the same part of it */
    Q_INVOKABLE void windowToScreen(int viewId, const QString &output);
    /** The windows on that screen's desktop now, the one used last first (Fill the rest) */
    Q_INVOKABLE QVariantList windowsHere(const QString &output) const;
    Q_INVOKABLE void toggleOverview();
    Q_INVOKABLE void toggleWindowsOverview();
    Q_INVOKABLE void showDesktop();
    Q_INVOKABLE void setWorkspace(int index);
    Q_INVOKABLE void togglePinned(const QString &appId);
    /** Read the installed apps again (after an install or uninstall). */
    Q_INVOKABLE void reloadApps();
    Q_INVOKABLE void openTrash();
    Q_INVOKABLE void openFolder(const QString &path);
    /** Open a file in its app; refuses programs. Returns why not, or "". */
    Q_INVOKABLE QString openFile(const QString &path);
    Q_INVOKABLE void openSettingsPage(const QString &page);
    Q_INVOKABLE void openTaskManager();
    /** A software package dropped on the launcher button: the installer asks the rest. */
    Q_INVOKABLE void installPackage(const QString &path);
    Q_INVOKABLE void setDockRect(int x, int y, int w, int h);
    Q_INVOKABLE void togglePanel(const QString &name);
    SessionSettings *session() const { return m_session; }
    WayfireIpc *ipc() const { return m_ipc; }
    Q_INVOKABLE void closePanels();
    // The emoji picker, clipboard history and the Look up card close when they
    // lose the keyboard; a click on the shell's own windows (the desktop, the
    // top bar) doesn't always take it, so the desktop's click and any panel
    // that opens close them too. Not part of closePanels(): Super+. and
    // Super+V call that before they toggle.
    Q_INVOKABLE void closeCards();
    // System
    Q_INVOKABLE void setVolume(int percent);
    Q_INVOKABLE void toggleMute();
    Q_INVOKABLE void setBrightness(int percent);
    Q_INVOKABLE void lock();
    Q_INVOKABLE void logOut();
    Q_INVOKABLE void restart();
    Q_INVOKABLE void shutDown();
    Q_INVOKABLE void suspend();
    // Log out, restart or shut down after one question (with a minute's countdown)
    Q_INVOKABLE void askPower(const QString &what);
    // The same, for Restart or Shut down without the update that's ready, this once (updates.cpp)
    Q_INVOKABLE void askPowerKeeping(const QString &what);
    Q_INVOKABLE void confirmPower();
    Q_INVOKABLE void cancelPower();
    // Off without the question; apps get limitSeconds to close (0: as long as they need)
    void turnOffNow(int limitSeconds);
    bool isAdmin() const;
    QString powerAsk() const { return m_powerAsk; }
    int powerSeconds() const { return m_powerSeconds; }
    QString powerStage() const { return m_powerStage; }
    bool leaving() const { return m_leaving; }
    /** The goodbye screen's first frame is on the screen: the session can end in a moment. */
    Q_INVOKABLE void goodbyeShown();
    Q_INVOKABLE void goodbyeFrame();
    void sampleLeaving() { m_leaving = true; emit leavingChanged(); }   // (pictures of the shell only)
    Q_INVOKABLE QString initials(const QString &name) const;
    Q_INVOKABLE QVariantList calendarDays(int year, int month) const;
    void dump() const;

public slots:
    void toggleLauncher();
    // iwd or BlueZ said something changed (system bus signals): look again at the next facts tick
    void wifiMayHaveChanged() { m_wifiAt = 0; factsSoonOnBattery(); }
    void zoneMayHaveChanged();
    void bluetoothMayHaveChanged() { m_btAt = 0; factsSoonOnBattery(); }
    // The security service answered for the first time (security.cpp): the
    // top bar's count, at once (refreshFacts may not follow its signal yet)
    void securityMayHaveChanged() { if (!m_factsSoon.isActive() || m_factsSoon.remainingTime() > 100) m_factsSoon.start(100); }
    // Super+Space, Super+S: the launcher opens straight into search, or closes
    // when it's already searching (Launcher.qml decides, on searchRequested)
    void openSearch() { emit searchRequested(); }
    // The search box with a file in it, for others like it ("Find Similar" in Files and Pictures)
    void findSimilar(const QString &path) { emit similarRequested(path); }
    // Ask every shell window for one full repaint (see Main.qml).
    void requestRepaint() { emit repaintRequested(); }

signals:
    void settingsChanged();
    void arrangingBarChanged();
    void powerChanged();
    void leavingChanged();
    void appsChanged();
    void windowsChanged();
    void windowMenuChanged();
    void arrangeChanged();
    void screensHereChanged();
    void arrangePointer(bool inside, bool pressed);   // on the button or not, a press anywhere
    void arrangeEsc();
    void launchingChanged();
    void workspaceChanged();
    void compositorChanged();
    void openPanelChanged();
    void clockChanged();
    void factsChanged();
    void activityChanged();
    void privacyChanged();
    void launcherToggled();
    void searchRequested();
    void similarRequested(const QString &path);
    void clipboardRequested();
    void emojiRequested();
    void repaintRequested();
    void screensChanged();

private:
    void watchAppDirs();
    void loadSettings();
    void saveSettings();
    /** How light the current look's wallpaper is where windows' title rows sit, once for each picture (shell.json "wallpaperLight") */
    void measureWallpaper();
    /** …and written down for the looks' current pictures (LIGHT empty: not known, nothing changes) */
    void keepWallpaperLight(const QString &name, const QVariantMap &light);
    void applyThemeToCompositor();
    void detectGpu();
    /** What the top bar's activity meters show: the choice, or for "auto" graphs with a
        GPU and nothing without one (each redraw of the bar costs a VM's processor). */
    QString barActivity() const;
    void refreshViews();
    void refreshWorkspace();
    void onEvent(const QString &name, const QJsonObject &data);
    void tickClock();
    void refreshFacts();
    void paceFacts();
    // (the 5-s look picks it up otherwise)
    void factsSoonOnBattery() { if (m_facts.interval() > 5000 && !m_factsSoon.isActive()) m_factsSoon.start(2000); }
    QVariantMap readBattery() const;
    void offerInstalledPackages();
public:
    /** "Check it for viruses?", for a drive you just plugged in, when that's switched on
        (Security Center › Viruses; src/viruscheck). Off unless someone turns it on. */
    void offerStickCheck(const QString &place, const QString &name);
private:
    void refreshSound();
    void refreshWifiName(const QString &iface);
    void refreshBluetooth();
    void updatePrivacy();
    void normalizeTopBar();
    void normalizePrefs();
    void applyPrefs(const QStringList &keys);
    void applyPrefsToCompositor();
    void applyRegion();
    QList<QPair<QByteArray, QString>> regionEnv() const;
    void writeSessionEnv();
    int pointerSize() const;
    void runDetached(const QStringList &argv);
    void applyNightLight();
    void applyMirror(bool on, const QString &main, const QStringList &others);
    void runAutostart();

    Apps *m_apps;
    WayfireIpc *m_ipc;
    SessionSettings *m_session;          // keyboard, mouse, shortcuts, idle (session.json)
    OnBattery *m_onBattery;              // the darker, slower, plainer screen on battery (onbattery.h)
    zirah::MinuteClock m_clock;         // once a minute
    zirah::KernelNews m_news;           // the charger, the brightness and the network, as they change
    QElapsedTimer m_brightnessAt;        // when the shell itself last set the brightness
    QTimer m_factsSoon;
    QTimer m_facts, m_viewRefresh, m_appsRefresh, m_slideTimer;
    QString m_slideInterval, m_slideSource = QStringLiteral("mine");
    qint64 m_slideLast = 0;   // when the slideshow last changed the picture (seconds since 1970)
    void advanceSlideshow(bool force = false);
    static QString slideSource(const QString &source);
    QFileSystemWatcher *m_appDirs = nullptr;

    QString m_theme = "Frosted", m_accent = "#2563EB", m_effects = "Auto";
    bool m_reduceMotion = false;
    bool m_dark = false;
    QString m_dockPosition = "bottom";
    QString m_uiFont, m_monoFont, m_textSize = "Default";
    QVariantMap m_wallpapers;   // theme → choice
    // The looks' current pictures, as the apps name them (Theme.wallpaper: an
    // id or a path) → how light each is under Glass's pane, {top, dark,
    // light} 0..1 (common/windowlevel.h wallpaperLight); and each picture
    // measured since start-up, with what came out (empty: it can't be read,
    // or it's being measured), so none is read twice and one chosen again
    // comes back at once
    QVariantMap m_wallpaperLight;
    QHash<QString, QVariantMap> m_measured;
    bool m_nightLight = false;
    QString m_nightMode = "sun", m_nightFrom = "19:30", m_nightTo = "07:00";
    int m_nightTemp = 4000;
    QProcess *m_nightProcess = nullptr;
    // Screens: one wlr-randr at a time; a change while it runs asks for another round
    QProcess *m_displaysProc = nullptr;
    bool m_displaysAgain = false;
    QTimer m_displaysTimer;                // screens plugged in or out settle first
    QString m_mainScreen;
    QString m_ownMain;   // this computer's own main screen while the twin of it has the bar (coverMain)
    QStringList m_mirrored;                // screens showing the main screen's picture
    bool m_mirrorChecked = false;          // asked Wayfire once whether a screen still mirrors (a restarted shell)
    QStringList m_unmirror;                // screens that stop mirroring: given their own picture again, whatever wlr-randr says
    bool m_nightUnsupported = false;
    bool m_autostarted = false;
    QStringList m_pinned;
    QString m_gpuName; bool m_gpuAccelerated = false;

    QVariantList m_windows; QVariantMap m_focused; bool m_dockCovered = false;
    QVariantMap m_windowMenu;
    QVariantMap m_arrange;
    bool m_arrangeFills = false;
    QVariantList m_screens;
    QList<int> m_recent;                   // windows, the one in front last: Wayfire's list doesn't say
    void showArrange(QVariantMap what);
    void refreshScreens(std::function<void()> then = {});
    QSet<int> m_onTop;                     // windows pinned on top: Wayfire's window list doesn't say
    QRect m_dockRect; QMap<QString, qint64> m_launching;
    int m_workspace = 0, m_workspaceCount = 1, m_outputId = -1;
    QString m_openPanel;

    QString m_timeText, m_dateText, m_longDateText, m_weekText, m_longWeekText;
    QVariantMap m_network, m_battery, m_sound, m_brightness, m_security, m_bluetooth;
    bool m_securityHooked = false;   // following the security service's status (security.h)
    QTimer m_offerTimer;               // offering to Trash installed packages
    QTimer m_powerTimer;               // the power question's countdown
    QTimer m_trimTimer;                // freed memory goes back to the system (trimSoon)
    QString m_powerAsk, m_powerStage;
    bool m_leaving = false;     // (logOut: the goodbye screen is up)
    bool m_leaveSent = false;   // (and the session was asked to end)
    bool m_goodbyeUp = false;   // (the goodbye screen said it's whole on the screen)
    bool m_leaveWanted = false; // (leaveNow came: the goodbye screen has done its part)
    bool m_typingGone = false;  // (Fcitx quit, or was given its time)
    bool m_pictureIn = false;   // (the login screen's picture is on the kernel's screen, or was given its time)
    QTimer *m_goodbyeWatch = nullptr;   // (logOut: the goodbye screen got no further)
    QElapsedTimer m_goodbyeSince;
    QStringList m_leaveArgv;
    void leaveNow();
    bool m_powerKeep = false;   // (askPowerKeeping: today's version starts next)
    int m_powerSeconds = 0;
    QTimer m_closeTimer;               // waiting for apps to close first
    int m_closeTicks = 0, m_closeLimit = 0;
    uint m_powerNote = 0;              // the "waiting for an app" notification
    bool m_powerHooked = false;
    void powerNow(const QString &what);
    void checkAppsClosed();
    QHash<uint, QString> m_offers;     // notification id → package
    QHash<uint, QString> m_sticks;     // notification id → a drive's place
    bool m_offersHooked = false;
    bool m_sticksHooked = false;
    QString m_wifiName;
    // Wi-Fi's name and Bluetooth are looked up again when iwd or BlueZ says
    // something changed, or after a minute (0: at the next facts tick)
    QString m_wifiIface;
    qint64 m_wifiAt = 0, m_btAt = 0;
    QVariantMap m_topBar;
    bool m_arrangingBar = false;
    QVariantMap m_barPlaces;
    QVariantMap m_prefs;
    ActivityMonitor *m_activity = nullptr;
    PrivacyMonitor *m_privacy = nullptr;
    QVariantMap m_privacyView;
    // Control Panel › Privacy › Used today: who is using what now, since when
    // ("camera|Firefox" → start); written to the usage log when it ends
    QHash<QString, QDateTime> m_inUse;
    void logUse(const QSet<QString> &now);
    // Privacy › Microphone: mute (or unmute, `all`) every microphone (PipeWire sources)
    void muteMicrophones(bool mute, bool all);
};
