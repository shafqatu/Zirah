#include "capture.h"
#include "shell.h"
#include "barlayout.h"
#include "updates.h"
#include "homefolders.h"
#include "sessionsettings.h"
#include "onbattery.h"
#include "gamemode.h"
#include "opener.h"
#include "apps.h"
#include "wayfire.h"
#include "wallpapers.h"
#include "status.h"
#include "pwwatch.h"
#include "security.h"
#include "notifications.h"
#include "warnings.h"
#include "diary.h"
#include "once.h"
#include "viruscheck.h"
#include "clocks.h"
#include "installedpackages.h"
#include "packagekind.h"
#include "backlight.h"
#include "wifisignal.h"
#include "screens.h"
#include "sunclock.h"
#include "fullframes.h"
#include "emoji.h"
#include "clipboard.h"
#include "lookup.h"
#include "voicetyping.h"
#include "readaloud.h"
#include "keysheet.h"
#include "plugins.h"
#include "lendinfo.h"
#include "typing.h"
#include <QScreen>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QColor>
#include <QDateTime>
#include <algorithm>
#include <cmath>
#include <memory>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QLocalSocket>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include <QGuiApplication>
#include <QWindow>
#include <QQuickGraphicsConfiguration>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QSGRendererInterface>
#include <QImage>
#include <QImageReader>
#include <QPointer>
#include <QThreadPool>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include "language.h"
#include "clockrule.h"
#include "windowlevel.h"
#include "sessionlocale.h"
#include <QRegularExpression>
#include <QProcess>
#include <QStandardPaths>
#include <QSysInfo>
#include <QDebug>
#include <grp.h>
#include <locale.h>
#include <malloc.h>
#include <pwd.h>
#include <unistd.h>

static QString clockFormat(const QLocale &loc)
{
    // The locale's short time, without seconds and without a leading zero on the hour.
    QString f = loc.timeFormat(QLocale::ShortFormat);
    f.remove(QRegularExpression(":?s+"));
    f.replace("HH", "H").replace("hh", "h");
    return f.trimmed();
}

static ShellController *s_instance = nullptr;

// ---- prefs: Control Panel › Desktop & Dock, Accessibility, Language & Region --
// Kept in shell.json under "prefs", flat keys, each with its default and, for
// words, the ones allowed.
namespace {
struct PrefSpec {
    QString key;
    QVariant def;
    QStringList choices;
};
const QList<PrefSpec> &prefSpecs()
{
    static const QStringList corners{"none", "windows", "desktops", "desktop", "apps", "lock"};
    static const QList<PrefSpec> specs{
        {"dock.size", 50, {}},                                   // 0..100: tiles from 40 to 72 points
        {"dock.magnify", true, {}},
        {"dock.hide", QStringLiteral("big"), {"never", "big", "always"}},
        {"dock.running", true, {}},                              // apps open but not kept in the dock
        {"desk.home", true, {}}, {"desk.trash", true, {}}, {"desk.drives", false, {}}, {"desk.files", true, {}},
        {"corner.tl", QStringLiteral("windows"), corners},
        {"corner.bl", QStringLiteral("none"), corners},
        {"corner.br", QStringLiteral("desktop"), corners},
        // Touchpad gestures (src/input-plugin): three fingers (four with
        // three-finger drag) up and down, thumb and three fingers pinched and
        // spread; left and right always switch desktops (Wayfire's vswipe)
        {"gesture.up", QStringLiteral("desktops"), corners},
        {"gesture.down", QStringLiteral("windows"), corners},
        {"gesture.pinch", QStringLiteral("apps"), corners},
        {"gesture.spread", QStringLiteral("desktop"), corners},
        // The tour (GuideHost.qml): offered once to a person who is new here, then done
        {"tour", QStringLiteral("none"), {"none", "offer", "done"}},
        // Zirah Remote's offer of the fonts for Chinese, Japanese and Korean
        // (remotefonts.h): not asked yet, asked, and the answer
        {"remote.fonts", QStringLiteral("ask"), {"ask", "offered", "yes", "no"}},
        {"a11y.zoom", true, {}},
        {"a11y.contrast", false, {}},                            // the Mono look; a11y.contrastFrom remembers the one before
        {"a11y.invert", false, {}},
        {"a11y.solid", false, {}},                               // reduce transparency
        {"a11y.reader", false, {}},                              // the screen reader (reader.cpp); its add-on comes when first turned on
        // Typing help (src/a11y-plugin, a11ykeys.cpp): sticky, slow and bounce keys
        {"a11y.sticky", false, {}},
        {"a11y.slow", false, {}},
        {"a11y.slowDelay", 30, {}},                              // tenths of a second a key is held first (0.3 s)
        {"a11y.bounce", false, {}},
        {"a11y.bounceDelay", 25, {}},                            // twentieths of a second a repeat is ignored (0.5 s)
        {"a11y.keysShortcut", true, {}},                         // Shift five times / held 8 s asks
        // Visual alerts: flash the window that rang, the screen, or nothing
        {"a11y.alert", QStringLiteral("none"), {"none", "window", "screen"}},
        // Hearing: live captions (captions.cpp, src/captions) and mono sound
        {"a11y.captions", false, {}},
        {"a11y.mono", false, {}},
        // The on-screen keyboard (typing.cpp, OnScreenKeyboard.qml): on, and
        // when it comes up: on a tap in a text box (touch) or whenever a text
        // box has the focus (always); its size
        {"a11y.osk", false, {}},
        {"a11y.oskWhen", QStringLiteral("touch"), {"touch", "always"}},
        {"a11y.oskSize", QStringLiteral("M"), {"S", "M", "L"}},
        // Typing (typing.cpp): Shift types English letters for a moment; the
        // candidate list across or down (Language & Region › Typing)
        {"typing.shiftLatin", true, {}},
        {"typing.candidates", QStringLiteral("across"), {"across", "down"}},
        // Clipboard history (clipboard.h): off until the first Super+V asks;
        // forgotten at log-out, after an hour, or kept (in the login keyring);
        // copies that look secret dropped; apps whose copies are never kept
        {"clip.history", QStringLiteral("ask"), {"ask", "on", "off"}},
        {"clip.forget", QStringLiteral("logout"), {"logout", "hour", "never"}},
        {"clip.secretCheck", true, {}},
        {"clip.exclude", QString(), {}},
        // The emoji picker's skin tone, 0 none to 5 dark (emoji.h)
        {"emoji.tone", 0, {}},
        // 12 or 24 hours: "auto" follows the formats' language until the
        // person chooses (src/language/clockrule.h; "clock.24h" until 0.9.9)
        {"clock.hours", QStringLiteral("auto"), {"auto", "24", "12"}},
        {"clock.week", true, {}},                                // the ISO week number ("W49") beside the date
        {"bar.weather", true, {}},                               // Zirah Weather's picture and temperature beside the clock, once a place is picked
        // How see-through the top bar, the dock and the All apps grid are:
        // 0 solid to 100 clear, -1 the theme's own (Desktop & Dock › See-through)
        {"look.bar", -1, {}}, {"look.dock", -1, {}}, {"look.grid", -1, {}},
        // And windows, with the cards over them (every look since 0.9.14),
        // each look its own: 0 solid to 100, -1 the look's own, 30% in Frosted
        // and Glass, Solid in the others (Appearance › See-through windows;
        // Theme.winSee; common/windowlevel.h, which moves 0.9.13's one "look.window")
        {"look.window.frosted", -1, {}}, {"look.window.glass", -1, {}}, {"look.window.gel", -1, {}},
        {"look.window.unix", -1, {}}, {"look.window.gray", -1, {}}, {"look.window.mono", -1, {}},
        {"region.languages", QString(), {}},                     // "en_GB:de_DE", in order; "" is the computer's
        {"region.formats", QString(), {}},                       // "en_GB.UTF-8"; "" is the computer's
        // Urdu, Pashto and others in Arabic letters (src/language): their hand,
        // and the digits numbers are written in (auto: the formats' own)
        {"region.letters", QStringLiteral("auto"), {"auto", "nastaliq", "naskh"}},
        {"region.digits", QStringLiteral("auto"), {"auto", "latin", "eastern"}},
        {"clock.islamic", false, {}},                            // the Islamic date beside the day's (ClockPanel.qml)
        // The helper, the professor: his face in the top bar and on warnings (warnings.h)
        {"professor.show", true, {}},
        // The shortcut sheet (keysheet.h): how long Super is held first, in
        // seconds, and whether it's a drawn keyboard or a list. Five seconds
        // since 13 Dec 2026 (the person's choice: a second came up too often);
        // an older 0.6, 1 or 1.5 is no choice now, so it's five again
        {"sheet.hold", QStringLiteral("5"), {"off", "2", "3", "5"}},
        {"sheet.view", QStringLiteral("keys"), {"keys", "list"}},
        {"privacy.recent", true, {}},                            // remember files you open
        {"privacy.mic", true, {}},                               // off: every microphone is muted, apps hear silence
        // Voice typing (voicetyping.h; Control Panel › Voice typing & reading): Ctrl twice or
        // only the shortcut (Super+Y); only while Ctrl is held; what gets typed; the listening
        // model (auto: the best for this computer); the language (""; Language & Region's first)
        {"voice.start", QStringLiteral("ctrl"), {"ctrl", "key"}},
        {"voice.hold", false, {}},
        {"voice.typed", QStringLiteral("commands"), {"heard", "commands", "tidied"}},
        {"voice.model", QStringLiteral("auto"), {"auto", "base", "small-q5_1", "large-v3-turbo-q5_0"}},
        {"voice.language", QString(), {"", "en", "ur", "ar", "hi", "zh_CN", "de", "fr", "es", "it", "pt", "pt_BR", "nl", "sv", "da", "nb", "fi",
                                       "pl", "cs", "sk", "hu", "ro", "hr", "sl", "et", "lv", "lt", "tr", "id", "ms", "vi", "fil", "sw", "af", "ca"}},
        // Read aloud (readaloud.h): how fast, and each word marked as it's said in Zirah's apps
        {"read.speed", QStringLiteral("1.25"), {"0.75", "1", "1.25", "1.5", "1.75", "2"}},
        {"read.mark", true, {}},
    };
    return specs;
}
const PrefSpec *prefSpec(const QString &key)
{
    for (const PrefSpec &p : prefSpecs()) if (p.key == key) return &p;
    return nullptr;
}
// The value as the setting's own type, or invalid
QVariant coercePref(const PrefSpec &p, const QVariant &v)
{
    static const QRegularExpression langs("^[a-z]{2,3}(_[A-Z]{2})?(@[a-z]+)?(:[a-z]{2,3}(_[A-Z]{2})?(@[a-z]+)?){0,7}$");
    static const QRegularExpression formats("^[a-z]{2,3}(_[A-Z]{2})?(@[a-z]+)?\\.UTF-8$");
    if (p.def.typeId() == QMetaType::Bool) {
        if (v.typeId() == QMetaType::Bool) return v.toBool();
        const QString w = v.toString().toLower();
        if (w == "true" || w == "on" || w == "1") return true;
        if (w == "false" || w == "off" || w == "0") return false;
        return {};
    }
    if (p.def.typeId() == QMetaType::Int) {
        bool ok = false;
        const int n = v.toString().toInt(&ok);
        return ok ? QVariant(qBound(p.def.toInt() < 0 ? -1 : 0, n, 100)) : QVariant();
    }
    const QString w = v.toString();
    if (!p.choices.isEmpty()) return p.choices.contains(w) ? QVariant(w) : QVariant();
    if (p.key == "region.languages") return w.isEmpty() || langs.match(w).hasMatch() ? QVariant(w) : QVariant();
    if (p.key == "region.formats") return w.isEmpty() || formats.match(w).hasMatch() ? QVariant(w) : QVariant();
    return {};
}
}   // namespace

static QString readFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromUtf8(f.readAll()).trimmed();
}

ShellController::ShellController(QObject *parent)
    : QObject(parent), m_apps(new Apps(this)), m_ipc(new WayfireIpc(this)), m_session(new SessionSettings(m_ipc, this))
{
    s_instance = this;
    detectGpu();
    m_trimTimer.setSingleShot(true);
    connect(&m_trimTimer, &QTimer::timeout, this, [] { malloc_trim(0); });
    trimSoon(20000);   // what start-up used and freed
    // Screens plugged in or out: settle, then put each as it was kept
    // Until wlr-randr has said more: the leftmost screen (screens.h's rule without the file)
    {
        QScreen *left = nullptr;
        for (QScreen *sc : QGuiApplication::screens())
            if (sc->name().startsWith(QLatin1String("HEADLESS-"))) continue;   // (Zirah Remote's twins: remotecover.h)
            else if (!left || sc->geometry().x() < left->geometry().x() || (sc->geometry().x() == left->geometry().x() && sc->geometry().y() < left->geometry().y())) left = sc;
        if (left) m_mainScreen = left->name();
    }
    m_displaysTimer.setSingleShot(true);
    m_displaysTimer.setInterval(800);
    connect(&m_displaysTimer, &QTimer::timeout, this, &ShellController::applyDisplays);
    connect(qApp, &QGuiApplication::screenAdded, this, [this] { m_displaysTimer.start(); });
    connect(qApp, &QGuiApplication::screenRemoved, this, [this](QScreen *gone) {
        // The main screen went: the bar moves at once, the rest follows
        // (Zirah Remote's twins aren't this computer's screens: remotecover.h)
        auto other = [gone] {
            for (QScreen *sc : QGuiApplication::screens())
                if (sc != gone && !sc->name().startsWith(QLatin1String("HEADLESS-"))) return sc->name();
            return QString();
        };
        if (gone && !m_ownMain.isEmpty() && gone->name() == m_ownMain) {
            if (const QString to = other(); !to.isEmpty()) m_ownMain = to;
        } else if (gone && gone->name() == m_mainScreen) {
            QString to = other();
            for (QScreen *sc : QGuiApplication::screens())
                if (to.isEmpty() && sc != gone) to = sc->name();
            if (!to.isEmpty()) { m_mainScreen = to; emit screensChanged(); applyPrefsToCompositor(); }
        }
        m_displaysTimer.start();
    });
    m_activity = new ActivityMonitor(this);
    m_privacy = new PrivacyMonitor(this);
    connect(m_activity, &ActivityMonitor::changed, this, &ShellController::activityChanged);
    connect(m_privacy, &PrivacyMonitor::changed, this, &ShellController::updatePrivacy);
    // The volume: looked at when PipeWire's nodes or defaults change (pwwatch.h),
    // and every 5 s (refreshFacts) only while that can't be followed
    connect(PipeWireWatch::instance(), &PipeWireWatch::changed, this, &ShellController::refreshSound);
    // Screen sharing and recording go in Privacy's usage log too
    QTimer::singleShot(0, this, [this] {
        if (CaptureMonitor *c = CaptureMonitor::instance()) connect(c, &CaptureMonitor::changed, this, &ShellController::updatePrivacy);
    });
    connect(this, &ShellController::appsChanged, this, &ShellController::updatePrivacy);
    updatePrivacy();
    loadSettings();
    // A new picture, or a look switched to: how light it is, for the apps' Glass
    // (a moment after start-up, when there's one to measure after an update)
    connect(this, &ShellController::settingsChanged, this, &ShellController::measureWallpaper);
    QTimer::singleShot(4000, this, &ShellController::measureWallpaper);
    connect(m_apps, &Apps::changed, this, &ShellController::appsChanged);
    // Apps installed or removed later (Software, apt, Flatpak) show up or go
    // without logging out: the launcher's folders are watched.
    m_appsRefresh.setSingleShot(true);
    m_appsRefresh.setInterval(1500);
    connect(&m_appsRefresh, &QTimer::timeout, this, [this] {
        reloadApps();
        watchAppDirs();
    });
    // Apps installed just for this person (single-file apps from the installer)
    // land here; it has to exist to be watched.
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/applications");
    m_appDirs = new QFileSystemWatcher(this);
    connect(m_appDirs, &QFileSystemWatcher::directoryChanged, this, [this] { m_appsRefresh.start(); });
    watchAppDirs();
    connect(m_ipc, &WayfireIpc::connectedChanged, this, [this] {
        emit compositorChanged();
        if (m_ipc->connected()) {
            m_ipc->watch({"view-mapped", "view-unmapped", "view-focused", "view-minimized", "view-geometry-changed",
                          "view-title-changed", "view-app-id-changed", "view-workspace-changed", "view-tiled",
                          "view-fullscreened", "output-gain-focus", "wset-workspace-changed", "output-wset-changed"});
            refreshViews();
            refreshWorkspace();
            applyThemeToCompositor();
            m_session->applyAll();
            // Mac keyboards' keys and touchpad gestures (src/input-plugin)
            m_ipc->call("zirah-input/watch", {}, [](const QJsonObject &r) {
                if (r.contains(QLatin1String("error")))
                    qWarning("zirah-shell: the input plugin isn't loaded (%s)", qPrintable(r.value(QLatin1String("error")).toString()));
            });
            // Apps that stop answering (src/desktop-plugin/frozen.hpp)
            m_ipc->call("zirah-desktop/watch", {}, [](const QJsonObject &r) {
                if (r.contains(QLatin1String("error")))
                    qWarning("zirah-shell: the desktop plugin isn't loaded (%s)", qPrintable(r.value(QLatin1String("error")).toString()));
                else if (Warnings *w = Warnings::instance()) w->frozenNow(r);
            });
            applyPrefsToCompositor();
            applyNightLight();
            applyDisplays();
            // Apps that start with the session (XDG autostart), once the
            // compositor is there to show them.
            if (!m_autostarted) { m_autostarted = true; QTimer::singleShot(1500, this, &ShellController::runAutostart); }
        }
    });
    connect(m_ipc, &WayfireIpc::event, this, &ShellController::onEvent);
    connect(m_session, &SessionSettings::inputAction, this, &ShellController::inputAction);

    m_viewRefresh.setSingleShot(true);
    m_viewRefresh.setInterval(40);
    connect(&m_viewRefresh, &QTimer::timeout, this, &ShellController::refreshViews);

    // Once a minute (the clock shows no seconds), and when the time zone changes
    tickClock();
    m_clock.start(this, [this] { tickClock(); });
    QDBusConnection::systemBus().connect(QStringLiteral("org.freedesktop.timedate1"), QStringLiteral("/org/freedesktop/timedate1"),
                                         QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this, SLOT(zoneMayHaveChanged()));

    // Wi-Fi's name and Bluetooth follow iwd's and BlueZ's change signals (and a
    // look every minute, in case one is missed) instead of a busctl every 5 s
    {
        QDBusConnection sys = QDBusConnection::systemBus();
        const QString props = QStringLiteral("org.freedesktop.DBus.Properties"), objects = QStringLiteral("org.freedesktop.DBus.ObjectManager");
        sys.connect(QStringLiteral("net.connman.iwd"), QString(), props, QStringLiteral("PropertiesChanged"), this, SLOT(wifiMayHaveChanged()));
        sys.connect(QStringLiteral("org.bluez"), QString(), props, QStringLiteral("PropertiesChanged"), this, SLOT(bluetoothMayHaveChanged()));
        sys.connect(QStringLiteral("org.bluez"), QStringLiteral("/"), objects, QStringLiteral("InterfacesAdded"), this, SLOT(bluetoothMayHaveChanged()));
        sys.connect(QStringLiteral("org.bluez"), QStringLiteral("/"), objects, QStringLiteral("InterfacesRemoved"), this, SLOT(bluetoothMayHaveChanged()));
        auto *owners = new QDBusServiceWatcher(QStringLiteral("net.connman.iwd"), sys, QDBusServiceWatcher::WatchForOwnerChange, this);
        owners->addWatchedService(QStringLiteral("org.bluez"));
        connect(owners, &QDBusServiceWatcher::serviceOwnerChanged, this, [this] { m_wifiAt = m_btAt = 0; });
    }
    m_onBattery = new OnBattery(this, m_session);
    new GameMode(this);   // (game mode, from zirah-games' word)
    connect(m_onBattery, &OnBattery::changed, this, [this] {
        // The look (Auto effects) and the built-in screen's rate; apps read "plain" in shell.json
        saveSettings();
        emit settingsChanged();
        applyThemeToCompositor();
        m_displaysTimer.start();
    });
    // A window full screen, on any screen and not minimized: a game or a film
    // keeps the whole graphics chip on battery (onbattery.h)
    connect(this, &ShellController::windowsChanged, m_onBattery, [this] {
        bool any = false;
        for (const QVariant &v : std::as_const(m_windows)) {
            const QVariantMap w = v.toMap();
            if (w.value(QStringLiteral("fullscreen")).toBool() && !w.value(QStringLiteral("minimized")).toBool()) { any = true; break; }
        }
        m_onBattery->setFullScreen(any);
    });
    m_factsSoon.setSingleShot(true);
    connect(&m_factsSoon, &QTimer::timeout, this, &ShellController::refreshFacts);
    // The kernel says when the charger, the brightness or a connection changes …
    m_news.start(this, [this](const QString &what) {
        if (what == QLatin1String("backlight") && m_brightnessAt.isValid() && m_brightnessAt.elapsed() < 1500) return;   // the shell's own slider
        if (!m_factsSoon.isActive() || m_factsSoon.remainingTime() > 400) m_factsSoon.start(400);
    });
    // … and everything is looked at every 5 s anyway (30 s on battery: paceFacts)
    m_facts.setInterval(5000);
    connect(&m_facts, &QTimer::timeout, this, [this] { refreshFacts(); refreshViews(); });
    m_facts.start();
    refreshFacts();
    // A day after you installed a software package, offer to move it to the
    // Trash (common/installedpackages.h): checked soon after login, then every half hour
    m_offerTimer.setInterval(30 * 60 * 1000);
    connect(&m_offerTimer, &QTimer::timeout, this, &ShellController::offerInstalledPackages);
    m_offerTimer.start();
    QTimer::singleShot(90 * 1000, this, &ShellController::offerInstalledPackages);

    // The wallpaper slideshow looks once a minute whether its time has come
    m_slideTimer.setInterval(60 * 1000);
    connect(&m_slideTimer, &QTimer::timeout, this, [this] { advanceSlideshow(); });
    m_slideTimer.start();
}

void ShellController::dump() const
{
    // The shell's own surfaces: size, and whether Qt considers them on screen.
    QJsonArray surfaces;
    // "drawn" counts the pixels Qt itself renders for the window right now,
    // to tell a scene problem from a buffer or compositor problem.
    for (QWindow *w : QGuiApplication::topLevelWindows()) {
        qsizetype drawn = -1;
        if (auto *qw = qobject_cast<QQuickWindow *>(w)) {
            const QImage img = qw->grabWindow().convertToFormat(QImage::Format_ARGB32);
            drawn = 0;
            for (int y = 0; y < img.height(); ++y) {
                const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
                for (int x = 0; x < img.width(); ++x) if (qAlpha(line[x]) > 8) ++drawn;
            }
        }
        surfaces.append(QString("%1 %2x%3 visible=%4 exposed=%5 drawn=%6")
            .arg(w->metaObject()->className()).arg(w->width()).arg(w->height())
            .arg(w->isVisible()).arg(w->isExposed()).arg(drawn));
    }
    qWarning().noquote() << "zirah-shell surfaces:" << QJsonDocument(surfaces).toJson(QJsonDocument::Compact);
    qWarning().noquote() << "zirah-shell state:" << QJsonDocument(QJsonObject{
        {"theme", m_theme}, {"level", level()}, {"dock", m_dockPosition}, {"gpu", m_gpuName}, {"compositor", m_ipc->connected()},
        {"openPanel", m_openPanel}, {"workspace", m_workspace}, {"dockCovered", m_dockCovered},
        {"dockRect", QString("%1,%2 %3x%4").arg(m_dockRect.x()).arg(m_dockRect.y()).arg(m_dockRect.width()).arg(m_dockRect.height())},
        {"windows", QJsonArray::fromVariantList(m_windows)}, {"focused", QJsonObject::fromVariantMap(m_focused)},
        {"pinned", QJsonArray::fromStringList(m_pinned)}, {"apps", int(m_apps->entries().size())}}).toJson(QJsonDocument::Compact);
}

ShellController *ShellController::instance() { return s_instance; }

void ShellController::watchAppDirs()
{
    QStringList dirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    dirs << "/var/lib/flatpak/exports/share/applications"
         << QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/flatpak/exports/share/applications";
    for (QString d : dirs) {
        // A folder that isn't there yet (Flatpak's exports before the first
        // Flatpak app, ~/.local/share/flatpak before a per-person one): watch
        // the nearest folder above it that is, so its making is seen; the
        // refresh then watches the folder itself
        while (!QFileInfo(d).isDir() && d.count(u'/') > 1) d = QFileInfo(d).path();
        if (QFileInfo(d).isDir() && !m_appDirs->directories().contains(d)) m_appDirs->addPath(d);
    }
}

// ---- settings -------------------------------------------------------------

static QString settingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/zirah/shell.json";
}

void ShellController::loadSettings()
{
    const QJsonObject o = QJsonDocument::fromJson(readFile(settingsPath()).toUtf8()).object();
    m_theme = o.value("theme").toString(m_theme);
    m_accent = o.value("accent").toString(m_accent);
    m_effects = o.value("effects").toString(m_effects);
    m_reduceMotion = o.value("reduceMotion").toBool(false);
    m_dark = o.value("dark").toBool(false);
    const QString dock = o.value("dock").toString("bottom");
    m_dockPosition = QStringList{"bottom", "left", "right"}.contains(dock) ? dock : QStringLiteral("bottom");
    m_uiFont = o.value("uiFont").toString();
    m_monoFont = o.value("monoFont").toString();
    const QString size = o.value("textSize").toString("Default");
    m_textSize = QStringList{"Small", "Default", "Large", "Larger"}.contains(size) ? size : QStringLiteral("Default");
    m_nightLight = o.value("nightLight").toBool(false);
    const QJsonObject night = o.value("night").toObject();
    static const QRegularExpression hhmm("^([01]\\d|2[0-3]):[0-5]\\d$");
    m_nightMode = night.value("mode").toString() == "hours" ? QStringLiteral("hours") : QStringLiteral("sun");
    m_nightFrom = hhmm.match(night.value("from").toString()).hasMatch() ? night.value("from").toString() : QStringLiteral("19:30");
    m_nightTo = hhmm.match(night.value("to").toString()).hasMatch() ? night.value("to").toString() : QStringLiteral("07:00");
    m_nightTemp = qBound(3000, night.value("temperature").toInt(4000), 5500);
    m_wallpapers = o.value("wallpapers").toObject().toVariantMap();
    m_wallpaperLight = o.value("wallpaperLight").toObject().toVariantMap();
    m_prefs = o.value("prefs").toObject().toVariantMap();
    // No settings yet: a new person, who is offered the tour (not in pictures of the shell)
    if (!QFileInfo::exists(settingsPath()) && qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE")) m_prefs.insert("tour", QStringLiteral("offer"));
    const bool oneWindowLevel = m_prefs.contains("look.window");
    normalizePrefs();
    // 0.9.13's one window level, moved into the looks' own: written down, so
    // Control Panel and the apps (they read shell.json) find it moved
    if (oneWindowLevel && QFileInfo::exists(settingsPath()) && qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE"))
        QTimer::singleShot(0, this, [this] { saveSettings(); });
    // (after the prefs: the weather's place on the bar was one of them)
    m_topBar = o.value("topBar").toObject().toVariantMap();
    normalizeTopBar();
    // The first order written down, so Control Panel draws the bar as it is
    // (it reads shell.json; old settings had no order, or "hidden" items)
    if (!o.value("topBar").toObject().contains("layout") && QFileInfo::exists(settingsPath())
        && qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE"))
        QTimer::singleShot(0, this, [this] { saveSettings(); });
    applyRegion();
    // A session.env written by an older Zirah ("LANG=en.UTF-8", a locale that
    // isn't there) is put right for the next login
    if (qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE")) writeSessionEnv();
    if (!m_prefs.value("privacy.mic").toBool()) QTimer::singleShot(3000, this, [this] { muteMicrophones(true, true); });
    const QJsonObject slide = o.value("slideshow").toObject();
    const QString interval = slide.value("interval").toString();
    m_slideInterval = QStringList{"hour", "day"}.contains(interval) ? interval : QString();
    m_slideSource = slideSource(slide.value("source").toString());
    m_slideLast = qint64(slide.value("last").toDouble());
    if (o.contains("pinned")) {
        m_pinned.clear();
        for (const auto &v : o.value("pinned").toArray()) {
            // Stand-ins from before the Zirah apps: Thunar became Files,
            // GNOME Text Editor Notes, GNOME Web Firefox, foot Terminal; and
            // Zirah PDF became Zirah Reader (0.21; zirah-migrate moves the pin too).
            static const QHash<QString, QString> replaced{{"thunar", "org.zirah.Files"},
                                                          {"org.gnome.TextEditor", "org.zirah.Notes"},
                                                          {"org.gnome.Epiphany", "firefox-esr"},
                                                          {"foot", "org.zirah.Terminal"},
                                                          {"org.zirah.PDF", "org.zirah.Reader"}};
            const QString id = replaced.value(v.toString(), v.toString());
            if (!m_pinned.contains(id)) m_pinned << id;
        }
    } else {
        // First run: about ten favourites (the person's pick, 10 Dec 2026, of
        // four ways to keep every app close); the dock's All apps tile opens
        // the rest. Those not on this computer are skipped.
        static const char *const firstDock[] = {
            "org.zirah.Files", "firefox-esr", "org.zirah.Mail", "org.zirah.Calendar", "org.zirah.Notes",
            "org.zirah.Office", "org.zirah.Pictures", "org.zirah.Store", "org.zirah.ControlPanel"};
        // Someone this computer is lent to: the apps their hello card names as
        // ready for them (LendHello.qml), by the kind of lending (its status
        // file, there for everyone: src/lend/CONTRACT.md)
        QStringList dock;
        const uid_t me = ::getuid();
        if (me >= 59000 && me <= 59099) {
            QFile f(QStringLiteral("/run/zirah/lend.json"));
            const QString kind = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(1 << 16)).object().value(QLatin1String("kind")).toString()
                                                             : QString();
            if (kind == QLatin1String("child"))
                dock = {"firefox-esr", "org.zirah.Notes", "org.zirah.Calculator", "org.zirah.Pictures", "org.zirah.Camera", "org.zirah.Clocks"};
            else if (kind == QLatin1String("others"))
                dock = {"firefox-esr", "org.zirah.Files", "org.zirah.Doctor", "org.zirah.Terminal", "org.zirah.Notes"};
            else
                dock = {"firefox-esr", "org.zirah.Office", "org.zirah.Files", "org.zirah.Pictures", "org.zirah.Video", "org.zirah.Audio",
                        "org.zirah.Notes", "org.zirah.Camera"};
        } else {
            for (const char *id : firstDock) dock << QString::fromLatin1(id);
        }
        for (const QString &id : std::as_const(dock))
            if (m_apps->byId(id)) m_pinned << id;
    }
    emit settingsChanged();
}

void ShellController::saveSettings()
{
    QJsonObject o{{"theme", m_theme}, {"accent", m_accent}, {"effects", m_effects},
                  {"reduceMotion", m_reduceMotion}, {"dark", m_dark}, {"dock", m_dockPosition}, {"pinned", QJsonArray::fromStringList(m_pinned)},
                  {"uiFont", m_uiFont}, {"monoFont", m_monoFont}, {"textSize", m_textSize}, {"nightLight", m_nightLight},
                  {"night", QJsonObject{{"mode", m_nightMode}, {"from", m_nightFrom}, {"to", m_nightTo}, {"temperature", m_nightTemp}}},
                  {"wallpapers", QJsonObject::fromVariantMap(m_wallpapers)},
                  {"wallpaperLight", QJsonObject::fromVariantMap(m_wallpaperLight)},
                  {"slideshow", QJsonObject{{"interval", m_slideInterval}, {"source", m_slideSource}, {"last", double(m_slideLast)}}},
                  {"topBar", QJsonObject::fromVariantMap(m_topBar)}, {"prefs", QJsonObject::fromVariantMap(m_prefs)}};
    // No blur now, on battery: the Zirah apps' Auto look follows (common/zirahapp.cpp)
    if (m_onBattery && m_onBattery->plain()) o.insert("plain", true);
    QDir().mkpath(QFileInfo(settingsPath()).path());
    // Saved whole or not at all: the Zirah apps read this file as it changes.
    QSaveFile f(settingsPath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        f.write(QJsonDocument(o).toJson());
        f.commit();
    }
}

void ShellController::setThemeName(const QString &t)
{
    static const QStringList known{"Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"};
    if (m_theme == t || !known.contains(t)) return;
    m_theme = t;
    // Another look chosen by hand ends high contrast (Accessibility)
    if (t != "Mono" && m_prefs.value("a11y.contrast").toBool()) { m_prefs.insert("a11y.contrast", false); m_prefs.remove("a11y.contrastFrom"); }
    saveSettings(); emit settingsChanged(); applyThemeToCompositor();
}
void ShellController::setAccent(const QString &a)
{
    // "#RRGGBB", or "" for the theme's own
    static const QRegularExpression hex("^#[0-9A-Fa-f]{6}$");
    if (m_accent == a || (!a.isEmpty() && !hex.match(a).hasMatch())) return;
    m_accent = a; saveSettings(); emit settingsChanged();
}
void ShellController::setEffects(const QString &e)
{
    if (m_effects == e || !QStringList{"Auto", "Full", "Balanced", "Basic"}.contains(e)) return;
    m_effects = e; saveSettings(); emit settingsChanged(); applyThemeToCompositor();
}
void ShellController::setReduceMotion(bool r)
{
    if (m_reduceMotion == r) return;
    m_reduceMotion = r; saveSettings(); emit settingsChanged();
}
void ShellController::setDark(bool on)
{
    if (m_dark == on) return;
    m_dark = on; saveSettings(); emit settingsChanged(); applyThemeToCompositor();
}
void ShellController::setDockPosition(const QString &p)
{
    if (m_dockPosition == p || !QStringList{"bottom", "left", "right"}.contains(p)) return;
    m_dockPosition = p; saveSettings(); emit settingsChanged();
}
void ShellController::setFonts(const QString &ui, const QString &mono)
{
    // Font family names only: no paths, no control characters
    auto clean = [](QString f) {
        f = f.trimmed().left(120);
        for (const QChar c : f) if (c.category() == QChar::Other_Control) return QString();
        return f;
    };
    const QString u = clean(ui), m = clean(mono);
    if (u == m_uiFont && m == m_monoFont) return;
    m_uiFont = u; m_monoFont = m; saveSettings(); emit settingsChanged();
}
void ShellController::setTextSize(const QString &size)
{
    if (m_textSize == size || !QStringList{"Small", "Default", "Large", "Larger"}.contains(size)) return;
    m_textSize = size; saveSettings(); emit settingsChanged();
}
void ShellController::setNightLight(bool on)
{
    if (m_nightLight == on) return;
    m_nightLight = on; saveSettings(); emit settingsChanged(); applyNightLight();
}

void ShellController::setNightLightOptions(const QString &mode, const QString &from, const QString &to, int temperature)
{
    static const QRegularExpression hhmm("^([01]\\d|2[0-3]):[0-5]\\d$");
    const QString m = mode == "hours" ? QStringLiteral("hours") : QStringLiteral("sun");
    const QString f = hhmm.match(from).hasMatch() ? from : m_nightFrom, t = hhmm.match(to).hasMatch() ? to : m_nightTo;
    const int k = qBound(3000, temperature, 5500);
    if (m == m_nightMode && f == m_nightFrom && t == m_nightTo && k == m_nightTemp) return;
    m_nightMode = m; m_nightFrom = f; m_nightTo = t; m_nightTemp = k;
    saveSettings(); emit settingsChanged();
    // wlsunset takes its times when it starts
    if (m_nightProcess && m_nightProcess->state() != QProcess::NotRunning) {
        m_nightProcess->terminate();
        if (!m_nightProcess->waitForFinished(1500)) m_nightProcess->kill();
    }
    applyNightLight();
}

// Night light: wlsunset warms the screen at night, from sunset to sunrise
// where the time zone's city is, or between the hours chosen. It runs as the
// shell's child, so it stops with the session.
void ShellController::applyNightLight()
{
    const bool running = m_nightProcess && m_nightProcess->state() != QProcess::NotRunning;
    if (m_nightLight && !running) {
        const QString exe = QStandardPaths::findExecutable("wlsunset");
        if (exe.isEmpty()) return;
        if (!m_nightProcess) {
            m_nightProcess = new QProcess(this);
            m_nightProcess->setProcessChannelMode(QProcess::MergedChannels);
            // wlsunset keeps running when the screen has no gamma control
            // (virtual GPUs); notice it so Control Panel can say so.
            connect(m_nightProcess, &QProcess::readyRead, this, [this] {
                const QString out = QString::fromUtf8(m_nightProcess->readAll());
                for (const QString &line : out.split('\n', Qt::SkipEmptyParts)) qInfo().noquote() << "wlsunset:" << line;
                if (out.contains("gamma control") && out.contains("failed")) m_nightUnsupported = true;
            });
        }
        m_nightUnsupported = false;
        QStringList args{"-t", QString::number(m_nightTemp), "-T", "6500"};
        const zirah::sunclock::Place place = zirah::sunclock::place();
        if (m_nightMode == "sun" && place.known)
            args << "-l" << QString::number(place.latitude, 'f', 4) << "-L" << QString::number(place.longitude, 'f', 4);
        else   // the hours chosen; also when the time zone's place isn't known (UTC)
            args << "-S" << m_nightTo << "-s" << m_nightFrom << "-d" << "1800";
        m_nightProcess->start(exe, args);
    } else if (!m_nightLight && running) {
        m_nightProcess->terminate();
        if (!m_nightProcess->waitForFinished(1500)) m_nightProcess->kill();
    }
}

// Zirah's wallpapers for each theme, and what a theme shows until the person
// chooses: index.json beside the pictures (the same file Zirah.Ui reads)
static const QJsonObject &wallpaperIndex()
{
    static const QJsonObject index = [] {
        QFile f("/usr/share/zirah/wallpapers/index.json");
        return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(256 * 1024)).object() : QJsonObject();
    }();
    return index;
}
static QString defaultWallpaperFor(const QString &theme)
{
    return wallpaperIndex().value("defaults").toObject().value(theme).toString();
}
static bool wallpaperInstalled(const QString &id)
{
    return QFileInfo::exists("/usr/share/zirah/wallpapers/" + id + ".webp");
}

QString ShellController::wallpaper() const
{
    const QString v = m_wallpapers.value(m_theme).toString();
    if (v == "pattern") return {};
    const QString d = defaultWallpaperFor(m_theme);
    if (v.startsWith('/')) return QFileInfo(v).isReadable() ? v : (wallpaperInstalled(d) ? d : QString());
    if (!v.isEmpty() && wallpaperInstalled(v)) return v;
    return wallpaperInstalled(d) ? d : QString();
}

void ShellController::setWallpaper(const QString &theme, const QString &value)
{
    static const QRegularExpression id("^[a-z][a-z0-9-]{1,40}$");
    static const QStringList themes{"Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"};
    if (!themes.contains(theme)) return;
    // A Zirah wallpaper id, the theme's pattern, the default (""), or a picture file
    const bool ok = value.isEmpty() || value == "pattern" || id.match(value).hasMatch()
                    || (value.startsWith('/') && QFileInfo(value).isFile() && !value.contains("/../"));
    if (!ok || m_wallpapers.value(theme).toString() == value) return;
    if (value.isEmpty()) m_wallpapers.remove(theme); else m_wallpapers.insert(theme, value);
    saveSettings();
    emit settingsChanged();
}

// How light the picture in FILE is under Glass's pane (windowlevel.h
// wallpaperLight), decoded as WindowBackdrop decodes it to show it softened:
// covering 144 × 90, its middle kept. {top, dark, light}, or none when it
// can't be read.
static QVariantMap wallpaperLightOf(const QString &file)
{
    using namespace zirah::windowlevel;
    QImageReader reader(file);
    const QSize own = reader.size();
    if (own.width() <= 0 || own.height() <= 0) return {};
    const qreal ratio = qMax(qreal(softWidth) / own.width(), qreal(softHeight) / own.height());
    reader.setScaledSize(QSize(qMax(softWidth, qRound(own.width() * ratio)), qMax(softHeight, qRound(own.height() * ratio))));
    QImage image = reader.read();
    if (image.isNull()) return {};
    image = image.convertToFormat(QImage::Format_RGB32);
    const int w = qMin(softWidth, image.width()), h = qMin(softHeight, image.height());
    const QImage middle = image.copy((image.width() - w) / 2, (image.height() - h) / 2, w, h);
    const Light l = wallpaperLight(reinterpret_cast<const quint32 *>(middle.constBits()), middle.width(), middle.height(),
                                   int(middle.bytesPerLine() / 4));
    if (l.top < 0) return {};
    const auto round = [](double v) { return std::round(v * 1000) / 1000; };
    return {{"top", round(l.top)}, {"dark", round(l.dark)}, {"light", round(l.light)}};
}

// The apps' Glass makes its pane and panels as strong as the words written
// on them need over the wallpaper (src/ui/panetint.js): how light the current
// look's picture is, measured once for each picture, in a worker (the whole
// picture is read to make the small one), and written down for them. Only
// the looks' current pictures are kept. Measured again once in each session,
// as a picture of Zirah's can be redrawn in an update (its file's time is fixed).
void ShellController::measureWallpaper()
{
    if (!qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE")) return;
    // named as the apps name it (their Theme.wallpaper): the choice, or the look's default
    const QString saved = m_wallpapers.value(m_theme).toString();
    const QString name = saved.isEmpty() ? defaultWallpaperFor(m_theme) : saved;
    if (name.isEmpty() || name == QLatin1String("pattern")) return;
    if (m_measured.contains(name)) { keepWallpaperLight(name, m_measured.value(name)); return; }
    m_measured.insert(name, {});
    const QString file = name.startsWith(u'/') ? name : QStringLiteral("/usr/share/zirah/wallpapers/") + name + QStringLiteral(".webp");
    QPointer<ShellController> self(this);
    QThreadPool::globalInstance()->start([self, name, file] {
        const QVariantMap light = wallpaperLightOf(file);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, name, light] {
            if (!self) return;
            self->m_measured.insert(name, light);
            self->keepWallpaperLight(name, light);
        }, Qt::QueuedConnection);
    });
}

void ShellController::keepWallpaperLight(const QString &name, const QVariantMap &light)
{
    if (light.isEmpty()) return;
    static const QStringList themes{"Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"};
    QVariantMap keep;
    for (const QString &theme : themes) {
        const QString saved = m_wallpapers.value(theme).toString();
        const QString n = saved.isEmpty() ? defaultWallpaperFor(theme) : saved;
        if (n == name) keep.insert(n, light);
        else if (m_wallpaperLight.contains(n)) keep.insert(n, m_wallpaperLight.value(n));
    }
    if (keep == m_wallpaperLight) return;
    m_wallpaperLight = keep;
    saveSettings();
}

QString ShellController::setWallpaperFromFile(const QString &path)
{
    QString why;
    const QString copy = zirah::wallpapers::add(path, &why);
    if (copy.isEmpty()) return why;
    setWallpaper(m_theme, copy);
    return {};
}

// Zirah's own pictures for a theme, in order: the theme's own ("theme"), one
// group of index.json ("modern", "classic", "technology"; in a theme with a
// style of its own, redrawn in its colours), or all of them ("all")
static QStringList zirahPictures(const QString &theme, const QString &group)
{
    QStringList out;
    if (group == "all" || group == "theme")
        for (const QJsonValue &v : wallpaperIndex().value("themes").toObject().value(theme).toArray()) {
            const QString id = v.toObject().value("id").toString();
            if (wallpaperInstalled(id)) out << id;
        }
    const QString style = wallpaperIndex().value("styles").toObject().value(theme).toString();
    for (const QJsonValue &g : wallpaperIndex().value("groups").toArray()) {
        if (group != "all" && g.toObject().value("id").toString() != group) continue;
        for (const QJsonValue &v : g.toObject().value("pictures").toArray()) {
            const QString id = (style.isEmpty() ? QString() : style + '-') + v.toObject().value("id").toString();
            if (wallpaperInstalled(id) && !out.contains(id)) out << id;
        }
    }
    // …and the group's pictures fetched from Control Panel › Wallpaper › More
    // pictures (zirah::wallpapers::shelfDir()), by their files
    for (const QJsonValue &v : wallpaperIndex().value("more").toArray()) {
        const QJsonObject o = v.toObject();
        if (group != "all" && o.value("group").toString() != group) continue;
        const QString path = zirah::wallpapers::shelfDir() + '/' + (style.isEmpty() ? QString() : style + '-') + o.value("id").toString() + ".webp";
        if (QFileInfo(path).isFile() && !out.contains(path)) out << path;
    }
    return out;
}

// What the slideshow goes through: your pictures ("mine"), Zirah's for the
// theme and yours ("all"), or one group of Zirah's
QString ShellController::slideSource(const QString &source)
{
    static const QStringList known{"mine", "all", "theme", "modern", "classic", "technology"};
    return known.contains(source) ? source : QStringLiteral("mine");
}

void ShellController::setSlideshow(const QString &interval, const QString &source)
{
    const QString i = QStringList{"hour", "day"}.contains(interval) ? interval : QString();
    const QString s = slideSource(source);
    if (i == m_slideInterval && s == m_slideSource) return;
    m_slideInterval = i;
    m_slideSource = s;
    // The next change comes one interval from now
    m_slideLast = QDateTime::currentSecsSinceEpoch();
    saveSettings();
    emit settingsChanged();
}

// The next picture, when an interval has passed (or at once when forced)
void ShellController::advanceSlideshow(bool force)
{
    if (m_slideInterval.isEmpty()) return;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const qint64 every = m_slideInterval == "hour" ? 3600 : 86400;
    if (!force && now - m_slideLast < every) return;
    QStringList list = m_slideSource == "mine" || m_slideSource == "all" ? zirah::wallpapers::collection() : QStringList();
    if (m_slideSource != "mine") list = zirahPictures(m_theme, m_slideSource) + list;
    m_slideLast = now;
    if (list.size() < 2) { saveSettings(); return; }
    // Nothing chosen yet means the theme's default is showing: move on from it,
    // not to it
    QString current = m_wallpapers.value(m_theme).toString();
    if (current.isEmpty()) current = defaultWallpaperFor(m_theme);
    const int at = list.indexOf(current);
    setWallpaper(m_theme, list.at((at + 1) % list.size()));   // saves
}

QString ShellController::nightLightStatus() const
{
    if (!m_nightLight) return QStringLiteral("off");
    return m_nightUnsupported ? QStringLiteral("unsupported") : QStringLiteral("on");
}

void ShellController::setPinned(const QStringList &p)
{
    if (m_pinned == p) return;
    m_pinned = p; saveSettings(); emit settingsChanged();
}
void ShellController::reloadApps() { m_apps->reload(); }

void ShellController::togglePinned(const QString &appId)
{
    QStringList p = m_pinned;
    if (p.contains(appId)) p.removeAll(appId); else p << appId;
    setPinned(p);
}

QString ShellController::level() const
{
    // Accessibility › Reduce transparency: solid panels and windows, no blur
    if (m_prefs.value("a11y.solid").toBool()) return "Basic";
    if (m_effects == "Full" || m_effects == "Balanced" || m_effects == "Basic") return m_effects;
    // Auto: real GPU drivers get the full look; software rendering gets the plain one.
    // On battery no blur: it's drawn again under every panel for each new picture.
    return !m_gpuAccelerated ? "Basic" : m_onBattery && m_onBattery->plain() ? "Balanced" : "Full";
}

void ShellController::detectGpu()
{
    // The DRM driver bound to the first card tells us whether there is a real GPU.
    const QDir drm("/sys/class/drm");
    for (const QString &card : drm.entryList({"card*"}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (card.contains('-')) continue;   // connectors like card0-HDMI-A-1
        const QString driver = QFileInfo(QFile::symLinkTarget(drm.filePath(card + "/device/driver"))).fileName();
        if (driver.isEmpty()) continue;
        m_gpuName = driver;
        static const QStringList software{"virtio_gpu", "virtio-pci", "bochs-drm", "bochs", "simpledrm",
                                          "simple-framebuffer", "vkms", "cirrus", "vboxvideo", "vmwgfx"};
        m_gpuAccelerated = !software.contains(driver);
        return;
    }
    m_gpuName = "none";
    m_gpuAccelerated = false;
}

// Decoration colours and blur follow the theme and the effects level.
void ShellController::applyThemeToCompositor()
{
    if (!m_ipc->connected()) return;
    const bool blur = level() == "Full";
    // Wayfire 0.9 takes every option in one call: {"section/option": value, ...}.
    // (It registers "wayfire/set-config-options"; the singular name is not a method.)
    // One call per concern: an unknown option fails the whole call, and the
    // frames matter more than the effects.
    auto set = [this](const QJsonObject &opts) {
        m_ipc->call("wayfire/set-config-options", opts, [opts](const QJsonObject &r) {
            if (r.contains("error")) qWarning() << "zirah-shell: compositor options" << opts.keys() << ":" << r;
        });
    };
    // Window frames follow the theme (src/decoration draws them).
    // "Frosted Night" and the like for the dark versions
    set({{"zirah-decoration/theme", m_dark ? m_theme + QStringLiteral(" Night") : m_theme}});
    // Layer surfaces show up with their scope as app_id.
    // Zirah apps are in it too, whatever their look's level, and whether
    // there's blur now or not (See-through windows): Wayfire 0.9 reads this
    // only when a window opens, so a window that opened while the apps (or
    // everything, "none") were left out stayed out when they were let in,
    // see-through but unblurred, pages and all (QEMU, 2 Jan 2027: Control
    // Panel opened in Gel, whose own level is Solid, then Glass at 70;
    // opened on Balanced, then Full). Behind a solid window the blur shows
    // nothing; 0.9.7 to 0.9.13 blurred behind every look's windows too.
    const QString panels = QStringLiteral("app_id equals \"zirah-bar\" | app_id equals \"zirah-dock\" | app_id equals \"zirah-launcher\" | app_id equals \"zirah-panel\"");
    set({{"blur/blur_by_default", panels + QStringLiteral(" | app_id contains \"org.zirah.\"")}});
    // How soft: Glass's clear pane lets the desktop through blurred about
    // 16 px, the other looks about 28 px (wayfire.ini) (0.9.14)
    set({{"blur/kawase_offset", m_theme == QLatin1String("Glass") ? QStringLiteral("1.0") : QStringLiteral("1.7")}});
    // No blur (Balanced, Basic, battery under Auto, Reduce transparency):
    // the blur plugin comes out of Wayfire's plugin list and goes back in
    // (src/capture/guard.hpp), which costs nothing while it's out and blurs
    // every open window again after. Until 0.9.14 "none" above turned it
    // off for new windows only: those already open, the top bar and the dock
    // too, stayed blurred at full cost (QEMU, 2 Jan 2027: a moved Control
    // Panel took 66 ms of the compositor a frame blurred, still 66 on
    // Balanced that way, 35 without the plugin; 50 with no blur passes,
    // which still copy and blend what's behind).
    m_ipc->call(QStringLiteral("zirah-capture/blur"), QJsonObject{{"on", blur}}, [](const QJsonObject &r) {
        if (r.contains("error")) qWarning() << "zirah-shell: blur on/off:" << r;
    });
    set({{"animate/duration", m_reduceMotion ? "0ms" : "220ms"}, {"animate/fade_duration", m_reduceMotion ? "0ms" : "180ms"}});
}

// ---- apps and windows -----------------------------------------------------

QVariantList ShellController::apps() const
{
    QVariantList l;
    for (const AppEntry &e : m_apps->entries()) l << e.toMap();
    return l;
}

QVariantMap ShellController::app(const QString &appId) const
{
    if (const AppEntry *e = m_apps->byId(appId)) return e->toMap();
    if (const AppEntry *e = m_apps->forAppId(appId)) return e->toMap();
    return {};
}

QString ShellController::appIdForWindow(const QString &waylandAppId) const
{
    const AppEntry *e = m_apps->forAppId(waylandAppId);
    return e ? e->id : QString();
}

bool ShellController::launch(const QString &appId)
{
    const AppEntry *e = m_apps->byId(appId);
    if (!e) e = m_apps->forAppId(appId);
    if (!e) return false;
    if (!m_apps->launch(*e)) return false;
    m_launching.insert(e->id, QDateTime::currentMSecsSinceEpoch());
    emit launchingChanged();
    // Stop the dock's bounce after a while even if no window ever appears.
    QTimer::singleShot(8000, this, [this, id = e->id] {
        if (m_launching.remove(id)) emit launchingChanged();
    });
    return true;
}

bool ShellController::launchArgs(const QString &appId, const QStringList &args)
{
    const AppEntry *e = m_apps->byId(appId);
    if (!e) return false;
    // (an app that is open already takes the arguments from its new copy, and comes forward)
    return m_apps->launch(*e, args);
}

void ShellController::launchOrFocus(const QString &appId)
{
    for (const QVariant &v : m_windows) {
        const QVariantMap w = v.toMap();
        if (w.value("app").toString() == appId) { focusWindow(w.value("id").toInt()); return; }
    }
    launch(appId);
}

void ShellController::siteCommand(const QString &appId, const QString &what)
{
    static const QRegularExpression site(QStringLiteral("^org\\.zirah\\.Site\\.([a-z0-9][a-z0-9-]{0,62})$"));
    static const QStringList known{QStringLiteral("back"), QStringLiteral("forward"), QStringLiteral("reload"), QStringLiteral("open"), QStringLiteral("home")};
    const QRegularExpressionMatch m = site.match(appId);
    if (!m.hasMatch() || !known.contains(what)) return;
    QProcess::startDetached(QStringLiteral("/usr/bin/zirah-site"), {QStringLiteral("cmd"), m.captured(1), what});
}

void ShellController::focusWindow(int viewId)
{
    m_ipc->call("wm-actions/set-minimized", {{"view_id", viewId}, {"state", false}});
    m_ipc->call("window-rules/focus-view", {{"id", viewId}});
}
void ShellController::minimizeWindow(int viewId, bool minimized)
{
    m_ipc->call("wm-actions/set-minimized", {{"view_id", viewId}, {"state", minimized}});
}
void ShellController::closeWindow(int viewId)
{
    m_ipc->call("window-rules/close-view", {{"id", viewId}});
    // …and if its app doesn't answer, the warning says so (src/desktop-plugin/frozen.hpp)
    m_ipc->call("zirah-desktop/asked", {{"id", viewId}});
}
void ShellController::toggleMaximize(int viewId) { m_ipc->call("wm-actions/toggle_maximize", {{"view_id", viewId}}); }
// Full screen for any window, from the bar's Window menu (Super+F11 is Wayfire's own)
void ShellController::toggleFullscreen(int viewId)
{
    bool now = false;
    for (const QVariant &v : m_windows)
        if (v.toMap().value("id").toInt() == viewId) now = v.toMap().value("fullscreen").toBool();
    m_ipc->call("wm-actions/set-fullscreen", {{"view_id", viewId}, {"state", !now}}, [](const QJsonObject &r) {
        if (r.contains("error")) qWarning() << "zirah-shell: full screen:" << r;
    });
}
void ShellController::openWindowMenu(int viewId, int x, int y, const QString &output)
{
    QVariantMap w;
    for (const QVariant &v : m_windows)
        if (v.toMap().value("id").toInt() == viewId) w = v.toMap();
    if (w.isEmpty()) return;
    // Open for this window already: the same click or keys close it
    if (m_openPanel == QLatin1String("windowmenu") && m_windowMenu.value("id").toInt() == viewId
        && QDateTime::currentMSecsSinceEpoch() - m_windowMenu.value("at").toLongLong() > 300) {
        closePanels();
        return;
    }
    // On the main screen, where the bar and its cards are: the window's own spot
    // (its top-left corner under its row) when it's elsewhere or none was given
    QScreen *main = nullptr;
    for (QScreen *sc : QGuiApplication::screens())
        if (sc->name() == m_mainScreen) main = sc;
    if (!main) main = QGuiApplication::primaryScreen();
    const bool here = x >= 0 && y >= 0 && main && (output.isEmpty() || output == main->name());
    // (Wayfire's are within the screen; 32: every window's row, SLIM_ROW in src/decoration)
    QPoint at = here ? QPoint(x, y) - main->geometry().topLeft()
                     : QPoint(w.value("x").toInt() + (x >= 0 && y < 0 ? x : 0), w.value("y").toInt() + 32);
    at.setY(qMax(0, at.y() - barHeight()));
    at.setX(qMax(0, at.x()));
    // (corner: at the window's corner, for Alt+Space; on a desktop read from the right, its right one)
    m_windowMenu = {{"id", viewId}, {"x", at.x()}, {"y", at.y()}, {"corner", x < 0 && y < 0}, {"width", w.value("width").toInt()},
                    {"at", QDateTime::currentMSecsSinceEpoch()}};
    refreshScreens();   // (Arrange's little screens in it are the window's screen's)
    emit windowMenuChanged();
    if (m_openPanel == QLatin1String("windowmenu")) emit openPanelChanged();   // (moves to the new spot)
    else setOpenPanel(QStringLiteral("windowmenu"));
}

// Only the shell pins windows (the window menu and the shortcut both come
// here), so it keeps the list itself
void ShellController::toggleOnTop(int viewId)
{
    if (viewId <= 0) return;
    const bool on = !m_onTop.contains(viewId);
    m_ipc->call("wm-actions/set-always-on-top", {{"view_id", viewId}, {"state", on}}, [this, viewId, on](const QJsonObject &r) {
        if (r.contains("error")) { qWarning() << "zirah-shell: pin on top:" << r; return; }
        if (on) m_onTop.insert(viewId); else m_onTop.remove(viewId);
        refreshViews();
    });
}
void ShellController::snapWindow(int viewId, const QString &slot)
{
    const QString method = slot == "restore" ? "grid/restore" : "grid/slot_" + slot;
    m_ipc->call(method, {{"view_id", viewId}});
}

// ---- Arrange: the card under a window's maximize button (ArrangeScreen.qml) ----

void ShellController::refreshScreens(std::function<void()> then)
{
    m_ipc->call("zirah-desktop/screens", {}, [this, then](const QJsonObject &r) {
        // (without them the card still opens, from Qt's screens: ArrangeScreen.qml)
        if (r.contains(QLatin1String("error"))) { qWarning() << "zirah-shell: Arrange: the screens:" << r; if (then) then(); return; }
        QVariantList screens;
        for (const QJsonValue &s : r.value("screens").toArray()) screens << s.toObject().toVariantMap();
        if (screens != m_screens) { m_screens = screens; emit screensHereChanged(); }
        if (then) then();
    });
}

void ShellController::showArrange(QVariantMap what)
{
    // Never over the shell's own cards and menus when the pointer only rested on
    // a button; a key or a pick asked for it, so they give way
    const bool rested = what.value("how").toString() == QLatin1String("pointer");
    const bool open = m_openPanel == QLatin1String("windowarrange");
    if (rested && ((!m_openPanel.isEmpty() && !open) || (open && m_arrangeFills))) {
        m_ipc->call("zirah-desktop/arrange-end");
        return;
    }
    // The screens' free areas, as the desktop has them now (the little screens and the sizes are theirs)
    refreshScreens([this, what]() mutable {
        what.insert("at", QDateTime::currentMSecsSinceEpoch());
        if (what.value("output").toString().isEmpty()) what.insert("output", m_mainScreen);
        m_arrange = what;
        m_arrangeFills = false;
        emit arrangeChanged();
        if (m_openPanel == QLatin1String("windowarrange")) emit openPanelChanged();
        else setOpenPanel(QStringLiteral("windowarrange"));
    });
}

// Super+Shift+M: the window in front's card, under its maximize button (worked out from its
// place: ArrangeScreen.qml); again closes it
void ShellController::openArrange(int viewId)
{
    QVariantMap w;
    for (const QVariant &v : m_windows)
        if (v.toMap().value("id").toInt() == viewId) w = v.toMap();
    if (w.isEmpty() || w.value("fullscreen").toBool()) return;
    if (m_openPanel == QLatin1String("windowarrange") && m_arrange.value("id").toInt() == viewId) { closeArrange(); return; }
    showArrange({{"id", viewId}, {"output", w.value("output")}, {"how", "key"}, {"x", 0}, {"y", 0}, {"width", 0}, {"height", 0}});
}
void ShellController::arrangeRest(int viewId, const QString &layout, int part)
{
    QVariantMap w;
    for (const QVariant &v : m_windows)
        if (v.toMap().value("id").toInt() == viewId) w = v.toMap();
    if (w.isEmpty()) return;
    showArrange({{"id", viewId}, {"output", w.value("output")}, {"how", "rest"}, {"layout", layout}, {"part", part}});
}
void ShellController::closeArrange()
{
    if (m_openPanel == QLatin1String("windowarrange")) setOpenPanel({});   // (which ends it too)
    else if (!m_arrange.isEmpty()) { m_arrange.clear(); emit arrangeChanged(); m_ipc->call("zirah-desktop/arrange-end"); }
}
void ShellController::placeWindow(int viewId, double x, double y, double width, double height, const QString &slot)
{
    QJsonObject data{{"view_id", viewId}, {"x", x}, {"y", y}, {"width", width}, {"height", height}};
    if (!slot.isEmpty()) data.insert("slot", slot);
    m_ipc->call("zirah-desktop/place", data,
                [](const QJsonObject &r) { if (r.contains("error")) qWarning() << "zirah-shell: Arrange: place:" << r; });
}
void ShellController::windowToScreen(int viewId, const QString &output)
{
    m_ipc->call("zirah-desktop/to-output", {{"view_id", viewId}, {"output", output}},
                [](const QJsonObject &r) { if (r.contains("error")) qWarning() << "zirah-shell: Arrange: other screen:" << r; });
}
QVariantList ShellController::windowsHere(const QString &output) const
{
    // That screen's desktop now: Wayfire's places are within the screen, the desktop in front at 0, 0
    QRect screen;
    for (const QVariant &s : m_screens)
        if (s.toMap().value("name").toString() == output) screen = QRect(0, 0, s.toMap().value("width").toInt(), s.toMap().value("height").toInt());
    QVariantList here;
    for (const QVariant &v : m_windows) {
        const QVariantMap w = v.toMap();
        const QRect g(w.value("x").toInt(), w.value("y").toInt(), w.value("width").toInt(), w.value("height").toInt());
        if (w.value("output").toString() != output || (screen.isValid() && !screen.intersects(g))) continue;
        here << w;
    }
    // The one used last first; those never in front since the shell started, after them
    std::stable_sort(here.begin(), here.end(), [this](const QVariant &a, const QVariant &b) {
        return m_recent.indexOf(a.toMap().value("id").toInt()) > m_recent.indexOf(b.toMap().value("id").toInt());
    });
    return here;
}
void ShellController::toggleOverview() { closePanels(); m_ipc->call("expo/toggle"); }
void ShellController::toggleWindowsOverview() { closePanels(); m_ipc->call("scale/toggle"); }
void ShellController::showDesktop() { m_ipc->call("wm-actions/toggle_showdesktop"); }
void ShellController::setWorkspace(int index)
{
    // vswitch wants the output too (the one in front, from refreshWorkspace)
    if (m_outputId < 0) { refreshWorkspace(); return; }
    m_ipc->call("vswitch/set-workspace", {{"x", index}, {"y", 0}, {"output-id", m_outputId}});
}

void ShellController::setDockRect(int x, int y, int w, int h)
{
    const QRect was = m_dockRect;
    m_dockRect = QRect(x, y, w, h);
    refreshViews();
    if (m_dockRect != was) applyPrefsToCompositor();   // (where new windows open, zirah-desktop/dock_room)
}

bool ShellController::compositorConnected() const { return m_ipc->connected(); }

void ShellController::refreshViews()
{
    if (!m_ipc->connected()) return;
    m_ipc->call("window-rules/list-views", {}, [this](const QJsonObject &r) {
        // The reply is the array itself, wrapped by our reader as {"":[...]}? No: the
        // compositor answers with a bare JSON array, which QJsonDocument::object()
        // cannot hold, so WayfireIpc hands it over under the "result" key.
        QJsonArray views = r.value("result").toArray();
        QVariantList list;
        QVariantMap focused;
        bool covered = false;
        QSet<int> onTop;   // of those pinned, the ones still open
        for (const auto &v : views) {
            const QJsonObject o = v.toObject();
            if (o.value("role").toString() != "toplevel" || !o.value("mapped").toBool()) continue;
            const QJsonObject g = o.value("geometry").toObject();
            const QRect geom(g.value("x").toInt(), g.value("y").toInt(), g.value("width").toInt(), g.value("height").toInt());
            const QString wlAppId = o.value("app-id").toString();
            const AppEntry *e = m_apps->forAppId(wlAppId);
            const QString title = o.value("title").toString();
            // A Windows program without an entry (opened once, or a helper of an app that's
            // gone): its own title and the generic Windows program icon, never its raw app id
            const bool windowsProgram = !e && wlAppId.startsWith(QLatin1String("zirah.windows."), Qt::CaseInsensitive);
            QVariantMap w{{"id", o.value("id").toInt()}, {"pid", o.value("pid").toInt()}, {"title", title},
                          {"appId", wlAppId}, {"app", e ? e->id : wlAppId},
                          {"name", e ? e->name
                                     : windowsProgram ? (title.isEmpty() ? tr("Windows program") : title)
                                     : (title.isEmpty() ? wlAppId : title.section(QStringLiteral(" — "), -1))},
                          {"icon", e ? e->icon : windowsProgram ? QStringLiteral("application-x-ms-dos-executable") : wlAppId},
                          {"minimized", o.value("minimized").toBool()}, {"focused", o.value("activated").toBool()},
                          {"fullscreen", o.value("fullscreen").toBool()},
                          {"maximized", o.value("tiled-edges").toInt() == 15},      // (against all four edges)
                          {"above", m_onTop.contains(o.value("id").toInt())},
                          {"tiled", o.value("tiled-edges").toInt()}, {"output", o.value("output-name").toString()},
                          {"x", geom.x()}, {"y", geom.y()}, {"width", geom.width()}, {"height", geom.height()}};
            if (o.value("activated").toBool()) focused = w;
            // Wayfire's positions are within each screen: only windows on the dock's (the main) screen can cover it
            const QString onScreen = o.value("output-name").toString();
            const bool sameScreen = onScreen.isEmpty() || m_mainScreen.isEmpty() || onScreen == m_mainScreen;
            if (!o.value("minimized").toBool() && sameScreen && m_dockRect.isValid() && geom.intersects(m_dockRect)) covered = true;
            list << w;
            if (m_onTop.contains(o.value("id").toInt())) onTop.insert(o.value("id").toInt());
            if (e && m_launching.remove(e->id)) emit launchingChanged();
        }
        m_onTop = onTop;
        // Which was in front last (Arrange's Fill the rest lists them so)
        const int front = focused.value("id").toInt();
        if (front > 0 && (m_recent.isEmpty() || m_recent.last() != front)) { m_recent.removeAll(front); m_recent.append(front); }
        m_recent.removeIf([&list](int id) {
            for (const QVariant &v : list) if (v.toMap().value("id").toInt() == id) return false;
            return true;
        });
        // Asked again every 5 s and after every event: say so only when something differs,
        // or every list built from it (the dock, the bar, the switcher) is made again
        if (list == m_windows && focused == m_focused && covered == m_dockCovered) return;
        m_windows = list; m_focused = focused; m_dockCovered = covered;
        emit windowsChanged();
    });
}

void ShellController::refreshWorkspace()
{
    m_ipc->call("window-rules/get-focused-output", {}, [this](const QJsonObject &r) {
        // Wayfire 0.9 answers {"result": "ok", "info": {the output}}
        const QJsonObject res = r.value("result").toObject();
        const QJsonObject o = res.contains("info") ? res.value("info").toObject() : res;
        const QJsonObject ws = o.value("workspace").toObject();
        if (o.contains("id")) m_outputId = o.value("id").toInt();
        m_workspace = ws.value("x").toInt();
        m_workspaceCount = qMax(1, ws.value("grid_width").toInt(1));
        emit workspaceChanged();
    });
}

void ShellController::onEvent(const QString &name, const QJsonObject &data)
{
    if (name == QLatin1String("zirah-input")) {
        const QString kind = data.value("kind").toString(), what = data.value("what").toString();
        // Up or down while an overview is open closes it, whatever was set
        const QString open = data.value("open").toString();
        if (kind == QLatin1String("gesture")) inputAction("gesture-" + what + (open.isEmpty() ? QString() : "-" + open));
        else if (kind == QLatin1String("action")) inputAction(what);
        else if (kind == QLatin1String("hold") && KeySheet::instance()) KeySheet::instance()->holdEvent(data);
        return;
    }
    if (name == QLatin1String("zirah-desktop")) {
        if (Warnings *w = Warnings::instance()) w->frozenEvent(data);
        return;
    }
    if (name == QLatin1String("zirah-window")) {   // a window's menu or Arrange card asked for (src/desktop-plugin)
        const QString kind = data.value("kind").toString();
        if (kind == QLatin1String("menu"))
            openWindowMenu(data.value("view").toInt(), int(std::lround(data.value("x").toDouble())),
                           int(std::lround(data.value("y").toDouble())), data.value("output").toString());
        else if (kind == QLatin1String("arrange"))
            showArrange({{"id", data.value("view").toInt()}, {"output", data.value("output").toString()},
                         {"x", data.value("x").toInt()}, {"y", data.value("y").toInt()}, {"width", data.value("width").toInt()},
                         {"height", data.value("height").toInt()}, {"how", data.value("how").toString()}});
        else if (kind == QLatin1String("arrange-pointer"))
            emit arrangePointer(data.value("inside").toBool(), data.value("pressed").toBool());
        else if (kind == QLatin1String("arrange-esc"))
            emit arrangeEsc();
        return;
    }
    if (name == QLatin1String("zirah-once")) {   // the chip on a once-window (once.h)
        if (OnceLockers *o = OnceLockers::instance()) o->chipClicked(data);
        return;
    }
    if (Warnings *w = Warnings::instance()) w->windowEvent(name, data);
    if (name.startsWith("view-") || name == "output-gain-focus") m_viewRefresh.start();
    if (name == "wset-workspace-changed" || name == "output-wset-changed") refreshWorkspace();
}

void ShellController::openFolder(const QString &path)
{
    if (!QFileInfo(path).isDir()) return;
    if (const AppEntry *files = m_apps->byId("org.zirah.Files")) m_apps->launch(*files, {path});
}

QString ShellController::openFile(const QString &path)
{
    // Zirah's own default-app lookup (see src/common/opener.h); never runs programs.
    return zirah::openDocument(path);
}

void ShellController::openTrash()
{
    const AppEntry *files = m_apps->byId("org.zirah.Files");
    const QString trash = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Trash/files";
    QDir().mkpath(trash);
    if (files) m_apps->launch(*files, {trash});
}

void ShellController::openSettingsPage(const QString &page)
{
    closePanels();
    if (const AppEntry *cp = m_apps->byId("org.zirah.ControlPanel"))
        m_apps->launch(*cp, page.isEmpty() ? QStringList{} : QStringList{"--page", page});
}

void ShellController::openTaskManager()
{
    closePanels();
    launchOrFocus("org.zirah.TaskManager");
}

void ShellController::installPackage(const QString &path)
{
    // The installer reads the package and asks; the shell only hands it over
    const QFileInfo fi(path);
    if (!fi.isFile() || QStandardPaths::findExecutable("zirah-installer").isEmpty()) return;
    // Only software packages; anything else dropped on the launcher button is ignored
    static const QStringList kinds{"deb", "rpm", "flatpak", "appimage", "windows"};
    if (!kinds.contains(zirah::packageKind(fi.absoluteFilePath()))) return;
    closePanels();
    runDetached({"zirah-installer", "--install", fi.absoluteFilePath()});
}

// ---- the top bar's settings ------------------------------------------------------------
static const QStringList kBarItems{"priv", "sec", "upd", "act", "net", "sound", "bt", "bat", "bell"};

// What can be on the top bar, the ready-made bars and the rules: barlayout.h
namespace bl = zirah::barlayout;
static const QStringList &kStaysOn = bl::staysOn();
static const QStringList &kExtras = bl::extras();
static const QStringList &kLightsOff = bl::lightsOff();

// Fill in what's missing and drop what isn't known, so QML can trust every key.
void ShellController::normalizeTopBar()
{
    QVariantMap b = m_topBar;
    auto pick = [&](const QString &key, const QStringList &allowed) {
        if (!allowed.contains(b.value(key).toString())) b[key] = allowed.first();
    };
    pick("style", {"island", "symbols", "readings", "custom"});
    pick("activity", {"auto", "graphs", "off", "bars", "numbers"});
    pick("size", {"standard", "compact", "large"});
    // The keyboard on the bar: its flag, or letters ("EN") as before 0.9.6
    pick("keyboard", {"flag", "letters"});
    b.remove("join");      // (0.9.7's first images: maximized windows shared the bar's row)
    QVariantMap meters = b.value("meters").toMap(), m;
    for (const QString &k : {"cpu", "gpu", "mem", "swap", "net"}) m[k] = meters.contains(k) ? meters.value(k).toBool() : true;
    b["meters"] = m;
    static const QVariantMap customDefaults{{"priv", "reading"}, {"sec", "reading"}, {"upd", "symbol"}, {"act", "symbol"}, {"net", "reading"},
                                            {"sound", "symbol"}, {"bt", "symbol"}, {"bat", "reading"}, {"bell", "symbol"}};
    QVariantMap custom = b.value("custom").toMap(), c;
    // Before 0.9.6 the Custom style could hide an item; that is now its place
    // off the bar, which every style keeps
    QStringList hiddenBefore;
    for (const QString &k : kBarItems) {
        QString v = custom.value(k).toString();
        if (v == "hidden" && b.value("style") == "custom" && !kStaysOn.contains(k)) hiddenBefore << k;
        if (!QStringList{"symbol", "reading"}.contains(v)) v = customDefaults.value(k).toString();
        c[k] = v;
    }
    b["custom"] = c;
    if (!b.value("layout").toMap().contains("end")) {
        if (m_prefs.value("bar.weather").toBool() == false && m_prefs.contains("bar.weather")) hiddenBefore << "weather";
        b["layout"] = bl::firstLayout(hiddenBefore);
    }
    b["layout"] = bl::clean(b.value("layout").toMap());
    QStringList off;
    for (const QVariant &v : b.value("lightsOff").toList())
        if (kLightsOff.contains(v.toString()) && !off.contains(v.toString())) off << v.toString();
    b["lightsOff"] = off;
    m_topBar = b;
    // Desktop & Dock's "Show the weather in the top bar" says where the weather is
    m_prefs.insert("bar.weather", bl::onBar(b.value("layout").toMap(), "weather"));
    // The meters are only sampled while the bar shows them
    if (m_activity) m_activity->setRunning(barActivity() != "off");
}

QString ShellController::barActivity() const
{
    const QString chosen = m_topBar.value("activity").toString();
    if (chosen != "auto") return chosen;
    return m_gpuAccelerated ? QStringLiteral("graphs") : QStringLiteral("off");
}

QVariantMap ShellController::topBar() const
{
    QVariantMap b = m_topBar;
    b["activityChoice"] = b.value("activity");
    // (the meters off the bar: nothing to sample or draw)
    b["activity"] = bl::onBar(m_topBar.value("layout").toMap(), "act") ? barActivity() : QStringLiteral("off");
    // What the bar can't do without, and the lights that can be switched off (ArrangeBar.qml, Control Panel)
    b["staysOn"] = kStaysOn;
    b["extras"] = kExtras;
    b["lightsKnown"] = kLightsOff;
    return b;
}

int ShellController::barHeight() const
{
    const QString size = m_topBar.value("size").toString();
    return size == "compact" ? 30 : size == "large" ? 40 : 34;
}

QVariantMap ShellController::activity() const { return m_activity ? m_activity->values() : QVariantMap(); }

void ShellController::setTopBar(const QString &key, const QString &value)
{
    QVariantMap b = m_topBar;
    if (key == "style" || key == "activity" || key == "size" || key == "keyboard") {
        b[key] = value;
    } else if (key == "layout") {
        const QJsonDocument doc = QJsonDocument::fromJson(value.toUtf8());
        if (!doc.isObject()) return;
        b["layout"] = bl::clean(doc.object().toVariantMap());
    } else if (key == "preset") {
        b["layout"] = bl::preset(value);
    } else if (key.startsWith("show.") && (bl::items().contains(key.mid(5)) || bl::isPlugin(key.mid(5)))) {
        b["layout"] = bl::withItem(b.value("layout").toMap(), key.mid(5), value == "on" || value == "true");
    } else if (key.startsWith("light.") && kLightsOff.contains(key.mid(6))) {
        QStringList off = b.value("lightsOff").toStringList();
        off.removeAll(key.mid(6));
        if (value == "off" || value == "false") off << key.mid(6);
        b["lightsOff"] = off;
    } else if (key.startsWith("meter.")) {
        QVariantMap m = b.value("meters").toMap();
        m[key.mid(6)] = (value == "on" || value == "true");
        b["meters"] = m;
    } else if (key.startsWith("item.") && kBarItems.contains(key.mid(5))) {
        QVariantMap c = b.value("custom").toMap();
        c[key.mid(5)] = value;
        b["custom"] = c;
    } else {
        return;
    }
    const QVariantMap before = m_topBar;
    m_topBar = b;
    normalizeTopBar();
    if (m_topBar == before) return;
    saveSettings();
    emit settingsChanged();
}

void ShellController::arrangeBar(bool on)
{
    if (on == m_arrangingBar) return;
    if (on) closePanels();
    m_arrangingBar = on;
    emit arrangingBarChanged();
}

// Who uses the camera or microphone, by the names people know the apps by
void ShellController::updatePrivacy()
{
    if (!m_privacy) return;
    const QVariantMap v = m_privacy->values();
    auto nameFor = [this](const QString &who) -> QString {
        if (who.isEmpty()) return {};
        for (const AppEntry &a : m_apps->entries()) {
            const QString bin = a.exec.isEmpty() ? QString() : QFileInfo(a.exec.first()).fileName();
            if (a.name.compare(who, Qt::CaseInsensitive) == 0 || bin == who || a.id.compare(who, Qt::CaseInsensitive) == 0
                || (!a.wmClass.isEmpty() && a.wmClass.compare(who, Qt::CaseInsensitive) == 0))
                return a.name;
        }
        QString n = who;
        n[0] = n[0].toUpper();
        return n;
    };
    QStringList names;
    for (const QString &key : {"cameraBy", "micBy", "soundBy"})
        for (const QString &who : v.value(key).toStringList()) {
            const QString n = nameFor(who);
            if (!n.isEmpty() && !names.contains(n)) names << n;
        }
    const QVariantMap view{{"camera", v.value("camera")}, {"mic", v.value("mic")}, {"sound", v.value("sound")}, {"by", names.join(", ")}};
    if (view != m_privacyView) { m_privacyView = view; emit privacyChanged(); }
    // Privacy › Microphone off: whatever starts listening hears silence
    if (v.value("mic").toBool() && !m_prefs.value("privacy.mic", true).toBool()) muteMicrophones(true, false);
    // The usage log: which app used the camera, the microphone or the screen
    QSet<QString> now;
    for (const QString &who : v.value("cameraBy").toStringList()) if (const QString n = nameFor(who); !n.isEmpty()) now << "camera|" + n;
    for (const QString &who : v.value("micBy").toStringList()) if (const QString n = nameFor(who); !n.isEmpty()) now << "mic|" + n;
    for (const QString &who : v.value("soundBy").toStringList()) if (const QString n = nameFor(who); !n.isEmpty()) now << "sound|" + n;
    if (CaptureMonitor *c = CaptureMonitor::instance())
        for (const QVariant &sv : c->sessions()) {
            const QVariantMap s = sv.toMap();
            const QString n = s.value("label").toString().isEmpty() ? nameFor(s.value("exe").toString()) : s.value("label").toString();
            if (!n.isEmpty()) now << "screen|" + n;
        }
    logUse(now);
}

// Screens as Control Panel › Displays left them (~/.config/zirah/displays.json,
// see screens.h): each screen's resolution, size, rotation and place, the
// main screen (the top bar and the dock) and mirroring. A screen nobody chose
// a size for gets its Default. Wayfire keeps what wlr-randr sets
// (use_external_output_configuration in wayfire.ini), so this runs at login,
// when a screen is plugged in or out, and when Control Panel asks.
void ShellController::applyDisplays()
{
    if (m_displaysProc) { m_displaysAgain = true; return; }
    const QString exe = QStandardPaths::findExecutable("wlr-randr");
    if (exe.isEmpty() || qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) return;
    auto *p = new QProcess(this);
    m_displaysProc = p;
    connect(p, &QProcess::finished, this, [this, p, exe](int code, QProcess::ExitStatus) {
        using namespace zirah::screens;
        const QList<Output> outputs = parse(p->readAllStandardOutput());
        p->deleteLater();
        m_displaysProc = nullptr;
        if (code == 0 && !outputs.isEmpty()) {
            const QJsonObject all = load();
            const QString main = mainName(all, outputs);
            QStringList others;
            // (a screen showing another's picture may be listed as off)
            for (const Output &o : outputs) if (o.name != main) others << o.name;
            const bool mirror = all.value("mirror").toBool() && !others.isEmpty();
            applyMirror(mirror, main, others);

            QHash<QString, QStringList> args;   // screen → what changes
            QStringList order;
            struct Placed { QString name; int x, y, w, h; bool saved; int toX, toY; };
            QList<Placed> places;
            for (Output o : outputs) {
                if (mirror && o.name != main) continue;
                const QJsonObject want = savedFor(all, o);
                QStringList &a = args[o.name];
                order << o.name;
                const bool force = m_unmirror.contains(o.name);
                // Off (it was mirroring): on again, at its best resolution unless one was kept
                if (!o.enabled || force) {
                    a << "--on";
                    if (!o.current.width && o.preferred.width) { a << modeArgs(o, o.preferred); o.current = o.preferred; }
                }
                // Resolution and refresh rate: only one the screen offers
                Mode to = o.current;
                static const QRegularExpression modeRe("^(\\d+)x(\\d+)@([0-9.]+)$");
                if (const auto m = modeRe.match(want.value("mode").toString()); m.hasMatch()) {
                    const int w = m.captured(1).toInt(), h = m.captured(2).toInt();
                    const double hz = m.captured(3).toDouble();
                    const Mode *pick = nullptr;
                    for (const Mode &md : o.modes) if (md.width == w && md.height == h && std::abs(md.refresh - hz) < 0.01) pick = &md;
                    if (!pick) for (const Mode &md : o.modes) if (md.width == w && md.height == h && (!pick || md.refresh > pick->refresh)) pick = &md;
                    if (pick) to = *pick;
                } else if (o.fit.width && o.current.width && (o.current.width != o.fit.width || o.current.height != o.fit.height)) {
                    // Nobody chose one: a VM window on a Retina screen gets its
                    // fitted size, which lines up with the window (screens.h)
                    to = o.fit;
                } else if (m_onBattery->present() && o.builtIn() && to.width == o.preferred.width && to.height == o.preferred.height && to.refresh < o.preferred.refresh - 1) {
                    to = o.preferred;   // back from the battery's rate
                }
                // On battery the built-in screen runs at 60 (Power & Battery; the rate kept for it comes back with the charger)
                if (m_onBattery->calm() && to.width) to = batteryMode(o, to);
                if (to.width && (to.width != o.current.width || to.height != o.current.height || std::abs(to.refresh - o.current.refresh) > 0.01)) {
                    a << modeArgs(o, to);
                    o.current = to;
                }
                if (force && !a.contains("--mode") && !a.contains("--custom-mode")) {
                    const Mode &m = o.current.width ? o.current : o.preferred;
                    if (m.width) a << modeArgs(o, m);
                }
                static const QStringList transforms{"normal", "90", "180", "270", "flipped", "flipped-90", "flipped-180", "flipped-270"};
                const QString tr = want.value("transform").toString("normal");
                if (transforms.contains(tr) && tr != o.transform) { a << "--transform" << tr; o.transform = tr; }
                const double scale = want.contains("scale") ? want.value("scale").toDouble() : defaultScale(o);
                if (scale >= 0.5 && scale <= 4 && (force || std::abs(scale - o.scale) > 0.001)) {
                    a << "--scale" << QString::number(scale, 'f', 3);
                    o.scale = scale;
                }
                places << Placed{o.name, o.x, o.y, o.logicalWidth(), o.logicalHeight(),
                                 want.contains("x") && want.contains("y"), want.value("x").toInt(), want.value("y").toInt()};
            }
            // Places: as kept when every screen has one; else side by side, left to right
            // as they are now, tops lined up, so sizes that changed leave no gaps or overlaps
            bool allSaved = !places.isEmpty();
            for (const Placed &pl : places) allSaved = allSaved && pl.saved;
            if (!allSaved) {
                std::sort(places.begin(), places.end(), [](const Placed &a, const Placed &b) { return a.x < b.x || (a.x == b.x && a.name < b.name); });
                int x = 0;
                for (Placed &pl : places) { pl.toX = x; pl.toY = 0; x += pl.w; }
            }
            for (const Placed &pl : places)
                if (pl.toX != pl.x || pl.toY != pl.y || m_unmirror.contains(pl.name)) args[pl.name] << "--pos" << QString("%1,%2").arg(pl.toX).arg(pl.toY);
            m_unmirror.clear();
            QStringList argv;
            for (const QString &name : order)
                if (!args.value(name).isEmpty()) argv << "--output" << name << args.value(name);
            if (!argv.isEmpty()) {
                qInfo().noquote() << "zirah-shell: screens:" << argv.join(' ');
                QProcess::startDetached(exe, argv);
            }
            if (!m_ownMain.isEmpty()) {
                m_ownMain = main;   // (covered: the bar stays on the twin until it's uncovered)
            } else if (main != m_mainScreen) {
                m_mainScreen = main;
                emit screensChanged();
                applyPrefsToCompositor();
            }
        }
        if (m_displaysAgain) {
            m_displaysAgain = false;
            QTimer::singleShot(0, this, &ShellController::applyDisplays);
        }
    });
    p->start(exe, {"--json"});
}

void ShellController::coverMain(const QString &twin)
{
    if (twin.isEmpty()) {
        if (m_ownMain.isEmpty()) return;
        m_mainScreen = m_ownMain;
        m_ownMain.clear();
    } else {
        if (m_ownMain.isEmpty()) m_ownMain = m_mainScreen;
        if (m_mainScreen == twin) return;
        m_mainScreen = twin;
    }
    emit screensChanged();
    applyPrefsToCompositor();
}

// Mirroring: the other screens show the main screen's picture (Wayfire's
// "mirror" mode, set over its IPC; wlr-randr has no word for it)
void ShellController::applyMirror(bool on, const QString &main, const QStringList &others)
{
    if (!m_ipc->connected()) return;
    // A shell started again while Wayfire still mirrors (within one login):
    // ask Wayfire, once, and end the mirroring that isn't wanted any more
    if (!on && m_mirrored.isEmpty() && !m_mirrorChecked) {
        m_mirrorChecked = true;
        for (const QString &o : others)
            m_ipc->call("wayfire/get-config-option", QJsonObject{{"option", "output:" + o + "/mode"}}, [this, o](const QJsonObject &r) {
                if (r.contains("error")) { qWarning() << "zirah-shell: screens: can't read" << o << "mode:" << r; return; }
                if (!r.value("result").toObject().value("value").toString().startsWith("mirror")) return;
                m_ipc->call("wayfire/set-config-options", QJsonObject{{"output:" + o + "/mode", "auto"}});
                m_unmirror << o;
                QTimer::singleShot(300, this, &ShellController::applyDisplays);
            });
    }
    QJsonObject opts;
    if (on) {
        for (const QString &o : others) if (!m_mirrored.contains(o)) opts["output:" + o + "/mode"] = "mirror " + main;
        m_mirrored = others;
    } else {
        for (const QString &o : std::as_const(m_mirrored)) opts["output:" + o + "/mode"] = "auto";
        // Wayfire keeps a screen it was told to manage as it is, mirror included:
        // the next round gives these their own mode, size and place explicitly
        m_unmirror = m_mirrored;
        m_mirrored.clear();
    }
    if (opts.isEmpty()) return;
    m_ipc->call("wayfire/set-config-options", opts, [this, on](const QJsonObject &r) {
        if (r.contains("error")) qWarning() << "zirah-shell: mirroring:" << r;
        // Back from mirroring: the screens take their own resolution and place again
        if (!on) QTimer::singleShot(300, this, &ShellController::applyDisplays);
    });
}

void ShellController::prepareWindow(QObject *window)
{
    if (auto *w = qobject_cast<QQuickWindow *>(window)) zirah::paintWholeFrames(w);
}

void ShellController::prepareDesktopWindow(QObject *window)
{
    auto *w = qobject_cast<QQuickWindow *>(window);
    if (!w) return;
    prepareWindow(w);
    // Only before Qt has made the window's surface and its drawing: both are read then
    if (w->handle() || w->isSceneGraphInitialized()) return;
    // The scene graph uses depth only to draw what's opaque front to back first, and
    // stencil only to clip a turned item (rotation with clip: true). The wallpaper and
    // the desktop's icons are drawn back to front instead, the same pixels.
    QSurfaceFormat format = w->requestedFormat();
    format.setDepthBufferSize(0);
    format.setStencilBufferSize(0);
    w->setFormat(format);
    QQuickGraphicsConfiguration config = w->graphicsConfiguration();
    config.setDepthBufferFor2D(false);
    w->setGraphicsConfiguration(config);
}

void ShellController::polishNow(QObject *window)
{
    auto *w = qobject_cast<QQuickWindow *>(window);
    if (!w) return;
    // Qt gives the content a hidden window's size only once it is shown: a window
    // never shown yet (or resized while hidden) would lay out at its old size,
    // and the Overlay's menus placed themselves in a 0x0 window, in its corner.
    if (!w->isVisible() && w->contentItem()) w->contentItem()->setSize(w->size());
    QQuickWindowPrivate::get(w)->polishItems();
}

// Qt 6.8 draws a Shape with the curve renderer (the smooth one, PathIcon.qml) only when its
// path has changed: made again from nothing, its window has an empty place there. Another
// renderer and back makes it start over.
static void drawShapesAnew(QQuickItem *item)
{
    if (item->inherits("QQuickShape")) {
        const QVariant own = item->property("preferredRendererType");
        constexpr int geometry = 1;                 // Shape.GeometryRenderer, Shape.CurveRenderer
        constexpr int curve = 4;
        item->setProperty("preferredRendererType", own.toInt() == geometry ? curve : geometry);
        item->setProperty("preferredRendererType", own);
    }
    const QList<QQuickItem *> inside = item->childItems();
    for (QQuickItem *i : inside) drawShapesAnew(i);
}

void ShellController::letGo(QObject *window)
{
    auto *w = qobject_cast<QQuickWindow *>(window);
    if (!w || w->isVisible() || !w->isSceneGraphInitialized()) return;
    // Without a graphics card all windows draw in one thread, and there's nothing to give back
    if (w->rendererInterface()->graphicsApi() == QSGRendererInterface::Software) return;
    // Qt keeps a hidden window's drawing for good unless told not to, and lets go of it
    // only when asked (both are read before releaseResources returns)
    w->setPersistentSceneGraph(false);
    w->setPersistentGraphics(false);
    w->releaseResources();
    w->setPersistentSceneGraph(true);
    w->setPersistentGraphics(true);
    drawShapesAnew(w->contentItem());
    trimSoon();
}

void ShellController::unsquash(QObject *window, int width, int height)
{
    auto *w = qobject_cast<QQuickWindow *>(window);
    if (!w || !w->isVisible() || (w->width() > 1 && w->height() > 1)) return;
    // (from here and not from QML, where it would undo the window's own width and height)
    w->resize(w->width() > 1 ? w->width() : width, w->height() > 1 ? w->height() : height);
}

void ShellController::trimSoon(int ms)
{
    // The C library keeps freed memory for later: after start-up that was 51 MB (20 Dec 2026)
    m_trimTimer.start(ms);
}

void ShellController::setOpenPanel(const QString &p)
{
    if (m_openPanel == p) return;
    if (!p.isEmpty()) closeCards();
    // (the Arrange card goes with anything else that opens: the desktop stops watching for it)
    if (m_openPanel == QLatin1String("windowarrange") && !m_arrange.isEmpty()) {
        m_arrange.clear(); m_arrangeFills = false; emit arrangeChanged();
        m_ipc->call("zirah-desktop/arrange-end");
    }
    m_openPanel = p; emit openPanelChanged();
}
void ShellController::closeCards()
{
    if (EmojiPicker *e = EmojiPicker::instance()) e->close();
    if (ClipboardHistory *c = ClipboardHistory::instance()) c->close();
    if (LookUpCard *l = LookUpCard::existing()) l->close();
}
void ShellController::togglePanel(const QString &name) { setOpenPanel(m_openPanel == name ? QString() : name); }
void ShellController::closePanels() { setOpenPanel({}); }
void ShellController::toggleLauncher() { togglePanel("launcher"); emit launcherToggled(); }

// ---- facts ----------------------------------------------------------------

void ShellController::tickClock()
{
    const QDateTime now = QDateTime::currentDateTime();
    const QString formats = m_prefs.value("region.formats").toString();
    const QLocale loc = formats.isEmpty() ? QLocale::system() : QLocale(formats.section('.', 0, 0));
    // Control Panel › Language & Region › 24-hour clock, else the formats'
    // language's (with the names and digits the person reads: src/language)
    const QString t = zirah::language::date(now, zirah::language::clockFormat(m_prefs.value("clock.hours").toString(), formats), formats);
    const QString d = zirah::language::date(now, QStringLiteral("ddd d MMM"), formats);
    QString ld = zirah::language::date(now, QStringLiteral("dddd, d MMMM"), formats);
    // Control Panel › Language & Region › Show the Islamic date too
    if (m_prefs.value("clock.islamic", false).toBool()) ld += QStringLiteral(" · ") + zirah::language::islamicDate(now.date());
    // Control Panel › Language & Region › Week number: ISO 8601 weeks (Monday
    // first, week 1 holds the year's first Thursday), as the calendar draws them
    const int week = now.date().weekNumber();
    const QString w = m_prefs.value("clock.week", true).toBool() ? tr("W%1").arg(week) : QString();
    if (t != m_timeText || d != m_dateText || w != m_weekText || ld != m_longDateText) {
        m_timeText = t; m_dateText = d; m_longDateText = ld; m_weekText = w;
        m_longWeekText = tr("Week %1").arg(week);
        emit clockChanged();
    }
}

// The computer's batteries, taken as one (some laptops have two, and one at 0%
// with the other full isn't empty), whether something powers it, and the time
// left. A mouse's or headphones' battery isn't the computer's (its scope is
// "Device"). ZIRAH_POWER_TEST_ROOT: a folder with a made-up /sys, as in
// Control Panel's powersettings.cpp.
QVariantMap ShellController::readBattery() const
{
    static const QString root = qEnvironmentVariable("ZIRAH_POWER_TEST_ROOT");
    QVariantMap bat{{"present", false}, {"onBattery", false}};
    const QDir ps(root + "/sys/class/power_supply");
    int count = 0, percents = 0, charging = 0, full = 0, discharging = 0;
    bool plugged = false, measured = true;
    double now = 0, most = 0, rate = 0;
    for (const QString &name : ps.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString d = ps.filePath(name) + '/';
        if (readFile(d + "scope") == "Device") continue;
        if (readFile(d + "type") != "Battery") {
            if (readFile(d + "online").toInt() > 0) plugged = true;   // mains, or a USB-C charger
            continue;
        }
        if (readFile(d + "present") == "0") continue;                 // a bay with no battery in it
        ++count;
        percents += readFile(d + "capacity").toInt();
        const QString st = readFile(d + "status");
        if (st == "Charging") ++charging;
        if (st == "Full") ++full;
        if (st == "Discharging") ++discharging;
        // Energy (µWh) or charge (µAh), whichever it reports, and the present draw
        double e = readFile(d + "energy_now").toDouble(), f = readFile(d + "energy_full").toDouble(), r = readFile(d + "power_now").toDouble();
        if (f <= 0) {
            e = readFile(d + "charge_now").toDouble(); f = readFile(d + "charge_full").toDouble(); r = readFile(d + "current_now").toDouble();
        }
        if (f <= 0) measured = false;
        now += e; most += f; rate += qAbs(r);                         // (some report a draw below zero)
    }
    if (!count) return bat;
    bat["present"] = true;
    // One battery's own percentage; several weighed by what each holds
    bat["percent"] = count == 1 || !measured || most <= 0 ? percents / count : qBound(0, qRound(100 * now / most), 100);
    bat["full"] = full == count;
    bat["charging"] = charging > 0 || full == count;
    const bool onBattery = !plugged && !charging && full < count;
    bat["onBattery"] = onBattery;
    // Time left at the present draw, or until it's full
    int minutes = -1;
    if (measured && rate > 0 && now > 0 && (charging || discharging)) minutes = int(60.0 * (charging ? most - now : now) / rate);
    bat["minutes"] = minutes;
    bat["left"] = minutes < 0 ? QString() : minutes >= 60 ? tr("%1 h %2 min").arg(minutes / 60).arg(minutes % 60) : tr("%1 min").arg(minutes);
    return bat;
}

void ShellController::refreshFacts()
{
    // Network: any interface that is up, other than loopback. Wi-Fi if it has a wireless folder.
    // A tunnel that is up (WireGuard, OpenVPN and the like) means a VPN.
    QVariantMap net{{"up", false}, {"type", "none"}, {"name", ""}, {"vpn", false}, {"signal", 0}, {"ssid", ""}};
    const QDir ifs("/sys/class/net");
    static const QRegularExpression tunnel("^(wg|tun|tap|ppp|vpn|tailscale|nordlynx|proton)");
    for (const QString &name : ifs.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (name == "lo") continue;
        const QString state = readFile(ifs.filePath(name + "/operstate"));
        if (tunnel.match(name).hasMatch()) {
            if (state == "up" || state == "unknown") net["vpn"] = true;   // tunnels often say "unknown"
            continue;
        }
        if (state == "up" && !net.value("up").toBool()) {
            net["up"] = true; net["name"] = name;
            net["type"] = QFileInfo::exists(ifs.filePath(name + "/wireless")) ? "wifi" : "wired";
        }
    }
    if (net.value("type") == "wifi") {
        // The signal in four steps, counted as Linux's old wireless extensions
        // did (dBm + 110 between -110 and -40: quality out of 70), from nl80211
        // (src/common/wifisignal.h: /proc/net/wireless is going for Wi-Fi 7)
        const QString iface = net.value("name").toString();
        if (const int dBm = zirah::wifi::signal(iface)) {
            const double q = (std::clamp(dBm, -110, -40) + 110) / 70.0;
            net["signal"] = q >= 0.7 ? 3 : q >= 0.45 ? 2 : q > 0.15 ? 1 : 0;
        }
        net["ssid"] = m_wifiName;
        const qint64 at = QDateTime::currentMSecsSinceEpoch();
        if (iface != m_wifiIface || at - m_wifiAt > 60000) {
            m_wifiIface = iface;
            m_wifiAt = at;
            refreshWifiName(iface);
        }
    } else {
        m_wifiIface.clear();
        if (net.value("up").toBool()) net["signal"] = 3;
    }
    const QVariantMap bat = readBattery();
    // Screen off and sleep follow whether it runs on battery
    m_session->setBattery(bat.value("present").toBool(), bat.value("onBattery").toBool());
    // Backlight, if there is one (set through logind, which allows the session owner).
    QVariantMap bl{{"present", false}};
    if (const zirah::backlight::Lamp lamp = zirah::backlight::read(); lamp.present())
        bl = {{"present", true}, {"device", lamp.device}, {"percent", lamp.percent()}, {"max", lamp.max}};
    // Security facts the Security Center (M5) will grow from. Only what is true today.
    QVariantMap sec;
    // These three are settled when the computer starts and can't change while
    // it runs: looked at once, not on every 5-s tick.
    // Verified system (sealed Zirah): /usr is dm-verity, checked against the
    // signed start file's usrhash=, as Security Center's tile decides it. The
    // lowest /usr mount (with add-ons merged, /usr is systemd-sysext's overlay
    // on top of it); the development image's /usr is an ordinary folder.
    static const bool verifiedBoot = [] {
        QString usrDev;
        for (const QString &row : readFile("/proc/self/mountinfo").split('\n')) {
            const QStringList f = row.split(' ');
            if (f.size() > 4 && f.at(4) == QLatin1String("/usr")) { usrDev = f.at(2); break; }
        }
        return !usrDev.isEmpty() && !usrDev.startsWith(QLatin1String("0:"))
            && readFile(QStringLiteral("/sys/dev/block/%1/dm/uuid").arg(usrDev)).startsWith(QLatin1String("CRYPT-VERITY-"))
            && readFile("/proc/cmdline").contains(QLatin1String("usrhash="));
    }();
    static const bool diskEncrypted = QFileInfo::exists("/dev/mapper/root") || readFile("/proc/cmdline").contains("rd.luks");
    static const bool developmentBuild = QFileInfo::exists("/home/dev");
    sec["verifiedBoot"] = verifiedBoot;
    sec["diskEncrypted"] = diskEncrypted;
    // Encrypted, but it opens without a password: no security chip and no start-up password yet
    // (Zirah 0.9.1 and 0.9.2 left some disks so on computers with little memory). As
    // zirah-disk-helper keeps it in /run/zirah/disk.json (a small file, read on each tick:
    // Security Center's "Set a start-up password" changes it)
    const QJsonObject diskSt = diskEncrypted ? QJsonDocument::fromJson(readFile("/run/zirah/disk.json").toUtf8()).object() : QJsonObject();
    const bool diskOpen = diskSt.value(QLatin1String("encrypted")).toBool() && !diskSt.value(QLatin1String("chip")).toBool()
                          && diskSt.value(QLatin1String("emptyKey")).toBool();
    sec["diskOpen"] = diskOpen;
    // Zirah for Mac: the disk is a file on the Mac, which FileVault locks (src/mac/macd.h)
    const QJsonObject mac = QJsonDocument::fromJson(readFile("/run/zirah-mac/host.json").toUtf8()).object();
    sec["onMac"] = !mac.isEmpty();
    sec["fileVault"] = mac.value(QLatin1String("fileVault")).toBool();
    // The firewall, the app firewall and USB control, as Zirah's security service sees them
    const QVariantMap guard = SecurityAgent::instance() ? SecurityAgent::instance()->status() : QVariantMap();
    if (SecurityAgent::instance() && !m_securityHooked) {
        m_securityHooked = true;
        connect(SecurityAgent::instance(), &SecurityAgent::statusChanged, this, &ShellController::refreshFacts);
    }
    sec["firewall"] = guard.value("firewall").toBool();
    sec["appFirewall"] = guard.value("engine").toMap().value("connected").toBool();
    sec["usbGuard"] = guard.value("usb").toBool();
    sec["level"] = guard.value("level").toString();
    sec["service"] = !guard.isEmpty();
    net["offline"] = guard.value("offline").toBool();
    sec["x11"] = false;                                           // Xwayland is off in wayfire.ini
    sec["developmentBuild"] = developmentBuild;
    // How many of the Security panel's rows are not yet in place
    int checks = sec.value("x11").toBool() ? 1 : 0;
    for (const char *k : {"verifiedBoot", "firewall", "appFirewall", "usbGuard"}) if (!sec.value(k).toBool()) ++checks;
    if ((!diskEncrypted || diskOpen) && !sec.value("fileVault").toBool()) ++checks;
    // The security service may take a moment to answer after signing in:
    // until it has (at most a minute), the firewall, the app firewall and USB
    // control aren't known, so no count is shown (it said 5 for about 3 s, then
    // 2: the combined check of 0.9.10 Beta); the bar draws the plain shield
    static const QElapsedTimer up = [] { QElapsedTimer t; t.start(); return t; }();
    // (the agent is the bar's QML singleton: it isn't there before the bar is)
    const bool checking = !(SecurityAgent::instance() && SecurityAgent::instance()->answered()) && !up.hasExpired(60000);
    sec["checking"] = checking;
    sec["checks"] = checking ? 0 : checks;
    // Urgent: a protection that should be running isn't, or the encrypted disk
    // opens for anyone. The rest (no encryption, no sealed system) is worth a
    // look but is as it was installed: the top bar says it without orange.
    sec["urgent"] = diskOpen || (guard.isEmpty() ? up.hasExpired(60000)
                                                 : !sec.value("firewall").toBool() || !sec.value("appFirewall").toBool() || !sec.value("usbGuard").toBool());

    if (net != m_network || bat != m_battery || bl != m_brightness || sec != m_security) {
        m_network = net; m_battery = bat; m_brightness = bl; m_security = sec;
        emit factsChanged();
    }
    m_onBattery->read(m_battery);
    paceFacts();
    if (Warnings *w = Warnings::instance()) { w->batteryRead(); w->diskLockRead(diskOpen); }
    if (!PipeWireWatch::instance()->live()) refreshSound();
    if (QDateTime::currentMSecsSinceEpoch() - m_btAt > 60000) {
        m_btAt = QDateTime::currentMSecsSinceEpoch();
        refreshBluetooth();
    }
}

// How often everything is looked at. On battery every 30 s: the charger, the
// brightness and the network come by themselves (m_news). Near the end every
// 5 s again: at 2% the computer turns itself off after three readings.
void ShellController::paceFacts()
{
    const bool slow = m_battery.value("onBattery").toBool() && m_battery.value("percent").toInt() > 5;
    const int every = slow ? 30000 : 5000;
    if (m_facts.interval() != every) m_facts.setInterval(every);
    if (m_activity) m_activity->setPace(slow ? 10000 : 3000);
}

void ShellController::zoneMayHaveChanged() { QTimer::singleShot(300, this, &ShellController::tickClock); }

// The Wi-Fi network's name, from iwd (the computer's Wi-Fi service)
void ShellController::refreshWifiName(const QString &iface)
{
    static const QString busctl = QStandardPaths::findExecutable("busctl");
    QDBusConnection sys = QDBusConnection::systemBus();
    if (busctl.isEmpty() || !sys.isConnected() || !sys.interface()->isServiceRegistered("net.connman.iwd")) {
        m_wifiName.clear();
        return;
    }
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, iface](int, QProcess::ExitStatus) {
        const QJsonArray data = QJsonDocument::fromJson(p->readAllStandardOutput()).object().value("data").toArray();
        p->deleteLater();
        const QJsonObject objects = data.isEmpty() ? QJsonObject() : data.first().toObject();
        QString networkPath;
        // The station on this interface, and the network it's connected to
        for (auto it = objects.begin(); it != objects.end(); ++it) {
            const QJsonObject ifaces = it.value().toObject();
            if (ifaces.value("net.connman.iwd.Device").toObject().value("Name").toObject().value("data").toString() != iface) continue;
            const QJsonObject station = ifaces.value("net.connman.iwd.Station").toObject();
            networkPath = station.value("ConnectedNetwork").toObject().value("data").toString();
        }
        const QString name = objects.value(networkPath).toObject().value("net.connman.iwd.Network").toObject().value("Name").toObject().value("data").toString();
        if (name != m_wifiName) {
            m_wifiName = name;
            m_network["ssid"] = name;
            emit factsChanged();
        }
    });
    p->start(busctl, {"--system", "--json=short", "call", "net.connman.iwd", "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects"});
}

// Bluetooth, when the Bluetooth service runs: how many devices are connected.
// Asked over D-Bus, not with busctl --json: a phone or earbuds nearby carry
// ManufacturerData (a{qv}, keyed by numbers), which busctl can't write as JSON,
// so the answer was lost and Bluetooth looked off (Acer, 25 Dec 2026).
void ShellController::refreshBluetooth()
{
    using Interfaces = QMap<QString, QVariantMap>;
    using Managed = QMap<QDBusObjectPath, Interfaces>;
    static const bool registered = (qDBusRegisterMetaType<Interfaces>(), qDBusRegisterMetaType<Managed>(), true);
    Q_UNUSED(registered)
    QDBusConnection sys = QDBusConnection::systemBus();
    if (!sys.isConnected() || !sys.interface()->isServiceRegistered("org.bluez")) {
        if (m_bluetooth.value("present").toBool() || m_bluetooth.isEmpty()) {
            m_bluetooth = {{"present", false}, {"connected", 0}};
            emit factsChanged();
        }
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall("org.bluez", "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects");
    m.setAutoStartService(false);
    auto *w = new QDBusPendingCallWatcher(sys.asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        const Managed objects = r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty() ? qdbus_cast<Managed>(r.arguments().first()) : Managed();
        bool powered = false;
        int connected = 0;
        QStringList names;
        for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
            if (it.value().value("org.bluez.Adapter1").value("Powered").toBool()) powered = true;
            const QVariantMap dev = it.value().value("org.bluez.Device1");
            if (dev.value("Connected").toBool()) {
                ++connected;
                names << dev.value("Alias").toString();
            }
        }
        const QVariantMap bt{{"present", true}, {"powered", powered}, {"connected", connected}, {"names", names}};
        if (bt != m_bluetooth) { m_bluetooth = bt; emit factsChanged(); }
    });
}

void ShellController::refreshSound()
{
    static const QString wpctl = QStandardPaths::findExecutable("wpctl");
    if (wpctl.isEmpty()) { if (!m_sound.isEmpty()) { m_sound = {}; emit factsChanged(); } return; }
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(p->readAllStandardOutput()).trimmed();   // "Volume: 0.40 [MUTED]"
        p->deleteLater();
        QVariantMap s{{"present", false}};
        if (code == 0 && out.startsWith("Volume:")) {
            s["present"] = true;
            s["percent"] = qRound(out.section(' ', 1, 1).toDouble() * 100);
            s["muted"] = out.contains("MUTED");
        }
        if (s != m_sound) { m_sound = s; emit factsChanged(); }
    });
    p->start(wpctl, {"get-volume", "@DEFAULT_AUDIO_SINK@"});
}

void ShellController::setVolume(int percent)
{
    runDetached({"wpctl", "set-volume", "-l", "1.0", "@DEFAULT_AUDIO_SINK@", QString::number(qBound(0, percent, 100)) + "%"});
    m_sound["percent"] = qBound(0, percent, 100); emit factsChanged();
    QTimer::singleShot(300, this, &ShellController::refreshSound);
}
void ShellController::toggleMute()
{
    runDetached({"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "toggle"});
    QTimer::singleShot(300, this, &ShellController::refreshSound);
}

void ShellController::setBrightness(int percent)
{
    if (!m_brightness.value("present").toBool()) return;
    zirah::backlight::set({m_brightness.value("device").toString(), m_brightness.value("max").toInt(), 0}, percent);
    m_brightness["percent"] = percent; emit factsChanged();
    m_brightnessAt.start();
}

void ShellController::runDetached(const QStringList &argv)
{
    if (!argv.isEmpty()) QProcess::startDetached(argv.first(), argv.mid(1));
}

// XDG autostart: the .desktop files in ~/.config/autostart, then the
// system's (/etc/xdg/autostart). A file of the same name in the person's
// folder replaces the system's, which is how Control Panel › Software turns a
// system entry off (Hidden=true). Entries for other desktops are skipped.
void ShellController::runAutostart()
{
    // Once for each sign-in: a desktop that stopped and was started again (zirah-desktop-keeper)
    // finds those apps open already, or closed by the person
    QFile done(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-autostarted"));
    const QByteArray session = qgetenv("XDG_SESSION_ID");
    if (!session.isEmpty()) {
        if (done.open(QIODevice::ReadOnly) && done.read(64) == session) return;
        done.close();
        if (done.open(QIODevice::WriteOnly | QIODevice::Truncate)) done.write(session);
        done.close();
    }
    QStringList dirs{QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/autostart"};
    for (const QString &d : QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation))
        if (!dirs.contains(d + "/autostart")) dirs << d + "/autostart";
    // The session itself starts these already (see wayfire.ini).
    static const QSet<QString> sessionOwn{"xdg-user-dirs.desktop"};
    QSet<QString> seen;
    for (const QString &dir : dirs) {
        for (const QFileInfo &fi : QDir(dir).entryInfoList({"*.desktop"}, QDir::Files, QDir::Name)) {
            if (seen.contains(fi.fileName())) continue;
            seen.insert(fi.fileName());
            if (sessionOwn.contains(fi.fileName())) continue;
            QFile f(fi.filePath());
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text) || f.size() > 64 * 1024) continue;
            QHash<QString, QString> kv;
            bool inEntry = false;
            for (const QString &raw : QString::fromUtf8(f.readAll()).split('\n')) {
                const QString line = raw.trimmed();
                if (line.startsWith('[')) { inEntry = (line == "[Desktop Entry]"); continue; }
                const int eq = line.indexOf('=');
                if (inEntry && eq > 0 && !line.startsWith('#')) kv.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
            }
            if (kv.value("Type", "Application") != "Application") continue;
            if (kv.value("Hidden") == "true" || kv.value("X-GNOME-Autostart-enabled") == "false") continue;
            if (kv.contains("OnlyShowIn") && !kv.value("OnlyShowIn").split(';', Qt::SkipEmptyParts).contains("Zirah")) continue;
            if (kv.value("NotShowIn").split(';', Qt::SkipEmptyParts).contains("Zirah")) continue;
            if (kv.contains("TryExec")) {
                const QString t = kv.value("TryExec");
                if (QStandardPaths::findExecutable(t).isEmpty() && !QFileInfo(t).isExecutable()) continue;
            }
            QString exec = kv.value("Exec");
            exec.replace(QRegularExpression("%[fFuUdDnNickvm]"), "");
            const QStringList argv = QProcess::splitCommand(exec.simplified());
            if (argv.isEmpty()) continue;
            qInfo().noquote() << "zirah-shell: starting" << fi.fileName();
            m_apps->launchCommand(argv, "autostart-" + fi.completeBaseName());
        }
    }
}

// Power actions go through logind, which checks with polkit that this is the
// active local session. Nothing here runs as root.
void ShellController::lock() { closePanels(); runDetached({"loginctl", "lock-session"}); }
// Lent (src/lend/CONTRACT.md, "Waits"): the borrower's desktop sleeps and locks, nothing more;
// it ends with Give it back or the owner's password
static bool lentHere()
{
    const LendInfo *lend = LendInfo::instance();
    return lend && lend->borrower();
}
// How long the goodbye screen may take to get one frame further, and in all
// (logOut: frames that never get it whole, the crest's shine say, don't hold
// the session up for ever)
static constexpr int kGoodbyeWait = 12000, kGoodbyeMost = 30000;
// The most the typing helper is waited for when logging out (it quits in a few
// milliseconds; one that doesn't answer doesn't keep the session)
static constexpr int kTypingWait = 3000;
// The most the login screen's picture is waited for (zirah-leaving.socket: it
// answers in a moment, the picture itself takes some 40 ms)
static constexpr int kPictureWait = 2000;
void ShellController::logOut()
{
    if (lentHere()) return;
    closePanels();
    const QString id = qEnvironmentVariable("XDG_SESSION_ID");
    const QStringList argv = id.isEmpty() ? QStringList{"loginctl", "terminate-user", userName()} : QStringList{"loginctl", "terminate-session", id};
    if (m_leaving) return;
    // Zirah's lit steel first (GoodbyeScreen.qml), as shutting down shows it,
    // then the session ends: once the screen is up, a moment for it to be seen.
    // It used to end 900 ms after asking, and on a slow computer (an emulated
    // one, 24 Dec 2026) the screen wasn't made by then: the desktop just went
    // black. Should the session still be here a while later (logind said no),
    // the screen goes and the desktop is back.
    m_leaving = true;
    m_leaveArgv = argv;
    m_leaveSent = false;
    m_goodbyeUp = false;
    m_leaveWanted = false;
    m_typingGone = false;
    emit leavingChanged();
    // The typing helper (Fcitx) quits the clean way meanwhile, while Wayfire
    // is still here: ended with the rest of the session by logind's signals,
    // at the moment Wayfire went, it crashed now and then (SIGILL on arm64,
    // 0.9.11; a lent desktop's end, src/lend, had it too). It's given
    // kTypingWait from now at most: logging out never waits longer for it.
    if (Typing *t = Typing::instance()) {
        t->finish(kTypingWait, [this] {
            m_typingGone = true;
            if (m_leaveWanted) leaveNow();
        });
    } else {
        m_typingGone = true;
    }
    // The login screen's first picture on the kernel's own screen meanwhile
    // (zirah-wait-screen --leaving, as root, when this connects to
    // zirah-leaving.socket): that screen is up between Wayfire going and the
    // login screen's compositor having its first picture, and the text
    // console drew it black there (0.3 s in QEMU, 29 Dec 2026). The session
    // ends once the helper has answered, or kPictureWait from now at most:
    // logging out never waits longer for it, and a black moment is all that
    // comes of its not being there.
    m_pictureIn = false;
    auto *picture = new QLocalSocket(this);
    auto settled = std::make_shared<bool>(false);
    auto settle = [this, picture, settled] {
        if (*settled) return;
        *settled = true;
        picture->deleteLater();
        m_pictureIn = true;
        if (m_leaveWanted) leaveNow();
    };
    connect(picture, &QLocalSocket::readyRead, this, settle);
    connect(picture, &QLocalSocket::disconnected, this, settle);
    connect(picture, &QLocalSocket::errorOccurred, this, settle);
    QTimer::singleShot(kPictureWait, picture, settle);
    picture->connectToServer(QStringLiteral("/run/zirah-leaving.sock"));
    // Should the screen stop getting anywhere, the session ends all the same:
    // kGoodbyeWait after asking for it or after its last frame. A slow
    // computer is given its time, frame by frame (an emulated x86-64 one drew
    // a frame every 5 to 10 s, 25 Dec 2026: 0.9.8's 5 s in all ended the
    // session before its first frame, so "Logging out…" never showed there);
    // a fast one never waits for this.
    if (!m_goodbyeWatch) {
        m_goodbyeWatch = new QTimer(this);
        m_goodbyeWatch->setSingleShot(true);
        connect(m_goodbyeWatch, &QTimer::timeout, this, [this] {
            if (!m_leaving || m_goodbyeUp || m_leaveSent) return;
            qInfo("zirah-shell: the goodbye screen got no further in %d ms; logging out all the same", kGoodbyeWait);
            leaveNow();
        });
    }
    m_goodbyeWatch->start(kGoodbyeWait);
    m_goodbyeSince.start();
}
void ShellController::goodbyeFrame()
{
    // (each frame it draws before it's whole on the screen: it's getting there)
    if (!m_leaving || m_leaveSent || m_goodbyeUp || !m_goodbyeWatch) return;
    const qint64 left = kGoodbyeMost - m_goodbyeSince.elapsed();
    if (left > 0) m_goodbyeWatch->start(int(qMin<qint64>(kGoodbyeWait, left)));
}
// The least time "Logging out…" is whole on the screen before the session ends:
// long enough to read, and no more, as everything else is done by then. It's
// counted from when the compositor has shown it (GoodbyeScreen.qml); 0.9.8's
// 600 ms were counted from its first frame, which often wasn't on the screen.
static constexpr int kGoodbyeLeast = 1000;
void ShellController::goodbyeShown()
{
    if (!m_leaving || m_leaveSent || m_goodbyeUp) return;
    m_goodbyeUp = true;
    if (m_goodbyeWatch) m_goodbyeWatch->stop();
    qInfo("zirah-shell: the goodbye screen is on the screen; the session ends in %d ms", kGoodbyeLeast);
    QTimer::singleShot(kGoodbyeLeast, this, &ShellController::leaveNow);
}
void ShellController::leaveNow()
{
    if (!m_leaving || m_leaveSent || m_leaveArgv.isEmpty()) return;   // (sampleLeaving: only pictures)
    m_leaveWanted = true;
    if (!m_typingGone) return;   // (Fcitx's going calls this again, or its time being up)
    if (!m_pictureIn) return;    // (the picture's helper answering does, or its time being up)
    m_leaveSent = true;
    runDetached(m_leaveArgv);
    QTimer::singleShot(15000, this, [this] {
        if (!m_leaving) return;
        // Still here (logind said no): the desktop back, typing too
        m_leaving = false;
        m_leaveSent = false;
        m_goodbyeUp = false;
        if (Typing *t = Typing::instance()) t->resume();
        emit leavingChanged();
    });
}
void ShellController::restart() { if (lentHere()) return; closePanels(); runDetached({"systemctl", "reboot", "--no-wall"}); }
void ShellController::shutDown() { if (lentHere()) return; closePanels(); runDetached({"systemctl", "poweroff", "--no-wall"}); }
void ShellController::suspend() { closePanels(); runDetached({"systemctl", "suspend"}); }

// The power menu: Log out, Restart and Shut down ask once, then happen by
// themselves after a minute unless cancelled (the canvas board "Power menu").
// Before they happen every open app is asked to close, as its close button
// would, so apps with unsaved work can ask about it; Zirah waits for them.
void ShellController::askPower(const QString &what)
{
    if (what != QLatin1String("logout") && what != QLatin1String("restart") && what != QLatin1String("shutdown")) return;
    if (lentHere()) return;
    if (m_powerStage == QLatin1String("closing") || m_powerStage == QLatin1String("waiting")) cancelPower();
    m_powerKeep = false;
    closePanels();
    m_powerAsk = what;
    m_powerStage = QStringLiteral("asking");
    m_powerSeconds = 60;
    // Shutting down with an alarm or timer due within a day: no countdown; the
    // question says it can't ring while the computer is off and offers Sleep
    // instead (Zirah Clocks, clocks.h). A powerSeconds of 0 means "no countdown".
    if (what == QLatin1String("shutdown") && ShellClocks::instance() && !ShellClocks::instance()->shutdownAlarm().isEmpty()) {
        m_powerTimer.stop();
        m_powerSeconds = 0;
        emit powerChanged();
        return;
    }
    if (!m_powerTimer.isActive()) {
        m_powerTimer.setInterval(1000);
        disconnect(&m_powerTimer, nullptr, this, nullptr);
        connect(&m_powerTimer, &QTimer::timeout, this, [this] {
            if (--m_powerSeconds <= 0) { confirmPower(); return; }
            emit powerChanged();
        });
    }
    m_powerTimer.start();
    emit powerChanged();
}

void ShellController::askPowerKeeping(const QString &what)
{
    if (what != QLatin1String("restart") && what != QLatin1String("shutdown")) return;
    if (lentHere()) return;
    askPower(what);
    m_powerKeep = true;
}

void ShellController::confirmPower()
{
    if (m_powerAsk.isEmpty() || m_powerStage != QLatin1String("asking")) return;
    m_powerTimer.stop();
    m_powerStage = QStringLiteral("closing");
    m_closeTicks = 0;
    m_closeLimit = 0;
    emit powerChanged();
    // What's open just this once is thrown away first (its list says so), so that closing its
    // windows doesn't bring its goodbye card up in a desktop that's going
    const auto closeAll = [this] {
        if (m_powerStage != QLatin1String("closing")) return;
        for (const QVariant &v : std::as_const(m_windows)) closeWindow(v.toMap().value(QStringLiteral("id")).toInt());
    };
    if (OnceLockers *once = OnceLockers::instance(); once && once->throwAllAway()) QTimer::singleShot(400, this, closeAll);
    else closeAll();
    if (!m_closeTimer.isActive()) {
        m_closeTimer.setInterval(500);
        disconnect(&m_closeTimer, nullptr, this, nullptr);
        connect(&m_closeTimer, &QTimer::timeout, this, &ShellController::checkAppsClosed);
    }
    m_closeTimer.start();
    refreshViews();
}

// Off without the question (the battery's warnings, warnings.h): every app is
// asked to close first, as ever. With a limit it goes ahead after that many
// seconds whoever is still open: at 2% waiting longer only loses more.
void ShellController::turnOffNow(int limitSeconds)
{
    cancelPower();
    closePanels();
    m_powerAsk = QStringLiteral("shutdown");
    m_powerStage = QStringLiteral("asking");
    confirmPower();
    m_closeLimit = limitSeconds;
}

// Every half second while apps close: when none is left, go ahead. After ten
// seconds with some still open (an app asking whether to save, say), tell the
// person which, and keep waiting: answering the app is enough to carry on.
void ShellController::checkAppsClosed()
{
    if (m_windows.isEmpty()) { powerNow(m_powerAsk); return; }
    refreshViews();
    if (m_closeLimit > 0 && m_closeTicks >= m_closeLimit * 2) { powerNow(m_powerAsk); return; }
    if (++m_closeTicks != 20 || m_powerStage != QLatin1String("closing")) return;
    m_powerStage = QStringLiteral("waiting");
    emit powerChanged();
    QStringList names;
    for (const QVariant &v : std::as_const(m_windows)) {
        const QString n = v.toMap().value(QStringLiteral("name")).toString();
        if (!n.isEmpty() && !names.contains(n)) names << n;
    }
    NotificationServer *notes = NotificationServer::instance();
    if (!notes) return;
    if (!m_powerHooked) {
        m_powerHooked = true;
        connect(notes, &NotificationServer::actionInvoked, this, [this](uint id, const QString &key) {
            if (!m_powerNote || id != m_powerNote) return;
            m_powerNote = 0;
            if (key == QLatin1String("anyway")) powerNow(m_powerAsk);
            else cancelPower();
        });
        connect(notes, &NotificationServer::closed, this, [this](uint id, uint reason) {
            // Dismissed: the person changed their mind
            if (m_powerNote && id == m_powerNote && reason == 2) { m_powerNote = 0; cancelPower(); }
        });
    }
    const QString who = QLocale().createSeparatedList(names);
    const QString summary = m_powerAsk == QLatin1String("logout") ? tr("Logging out is waiting for %1").arg(who)
                          : m_powerAsk == QLatin1String("restart") ? tr("Restarting is waiting for %1").arg(who)
                          : tr("Shutting down is waiting for %1").arg(who);
    const QString anyway = m_powerAsk == QLatin1String("logout") ? tr("Log out anyway")
                         : m_powerAsk == QLatin1String("restart") ? tr("Restart anyway") : tr("Shut down anyway");
    m_powerNote = notes->notify(tr("Zirah"), 0, QString(), summary,
                                names.size() == 1 ? tr("It didn’t close, and may be asking whether to save your work. Answer it and Zirah carries on by itself.")
                                                  : tr("They didn’t close, and may be asking whether to save your work. Answer them and Zirah carries on by itself."),
                                {QStringLiteral("anyway"), anyway, QStringLiteral("cancel"), tr("Cancel")},
                                {{QStringLiteral("urgency"), 2}}, 0);
}

void ShellController::powerNow(const QString &whatRef)
{
    const QString what = whatRef;   // a copy: it is often m_powerAsk, which cancelPower() clears
    const bool keep = m_powerKeep && what != QLatin1String("logout");
    m_powerKeep = false;
    const uint note = m_powerNote;
    m_powerNote = 0;
    cancelPower();
    if (note) if (NotificationServer *notes = NotificationServer::instance()) notes->close(note, 3);
    // Without the update that's ready: today's version starts next, then down
    if (keep && UpdatesWatch::instance() && UpdatesWatch::instance()->ready()) {
        UpdatesWatch::instance()->keepThen([this, what] { what == QLatin1String("restart") ? restart() : shutDown(); });
        return;
    }
    if (what == QLatin1String("logout")) logOut();
    else if (what == QLatin1String("restart")) restart();
    else if (what == QLatin1String("shutdown")) shutDown();
}

void ShellController::cancelPower()
{
    m_powerKeep = false;
    m_powerTimer.stop();
    m_closeTimer.stop();
    if (m_powerNote) {
        const uint note = m_powerNote;
        m_powerNote = 0;
        if (NotificationServer *notes = NotificationServer::instance()) notes->close(note, 3);
    }
    if (m_powerAsk.isEmpty() && m_powerStage.isEmpty()) return;
    m_powerAsk.clear();
    m_powerStage.clear();
    m_powerSeconds = 0;
    emit powerChanged();
}

bool ShellController::isAdmin() const
{
    const passwd *pw = getpwuid(getuid());
    if (!pw) return false;
    int count = 64;
    QList<gid_t> groups(count);
    if (getgrouplist(pw->pw_name, pw->pw_gid, groups.data(), &count) < 0) {
        groups.resize(count);
        if (getgrouplist(pw->pw_name, pw->pw_gid, groups.data(), &count) < 0) return false;
    }
    for (int i = 0; i < count; ++i)
        if (const group *g = getgrgid(groups[i]); g && qstrcmp(g->gr_name, "sudo") == 0) return true;
    return false;
}

QString ShellController::userName() const { return qEnvironmentVariable("USER", QString::fromLocal8Bit(getlogin() ? getlogin() : "")); }
QString ShellController::fullName() const
{
    if (const passwd *pw = getpwuid(getuid())) {
        const QString gecos = QString::fromLocal8Bit(pw->pw_gecos).section(',', 0, 0).trimmed();
        if (!gecos.isEmpty()) return gecos;
    }
    return userName();
}
QString ShellController::hostName() const { return QSysInfo::machineHostName(); }
QString ShellController::version() const
{
    // Read once: every notifying app asks (GetServerInformation)
    static const QString pretty = [] {
        for (const QString &line : readFile("/usr/lib/os-release").split('\n'))
            if (line.startsWith("PRETTY_NAME=")) return line.mid(12).remove('"');
        return QStringLiteral("Zirah");
    }();
    return pretty;
}
QString ShellController::keyboardLayout() const
{
    const QString ini = readFile("/etc/zirah/wayfire.ini");
    for (const QString &line : ini.split('\n'))
        if (line.trimmed().startsWith("xkb_layout")) return line.section('=', 1).trimmed().section(',', 0, 0).toUpper();
    return "US";
}

QString ShellController::initials(const QString &name) const
{
    QString out;
    for (const QString &part : name.split(' ', Qt::SkipEmptyParts)) { out += part.at(0).toUpper(); if (out.size() == 2) break; }
    return out;
}

QVariantList ShellController::calendarDays(int year, int month) const
{
    // Six rows of seven, Monday first, with days outside the month marked, and
    // each day's ISO week number (the calendar shows it beside each row).
    QVariantList days;
    const QDate first(year, month, 1);
    int offset = first.dayOfWeek() - 1;   // Monday = 0
    QDate d = first.addDays(-offset);
    const QDate today = QDate::currentDate();
    for (int i = 0; i < 42; ++i, d = d.addDays(1))
        days << QVariantMap{{"day", d.day()}, {"inMonth", d.month() == month}, {"today", d == today}, {"week", d.weekNumber()}};
    return days;
}

// "Tunes is installed. Its software package in Downloads isn't needed any
// more": a notification with Move to Trash and Keep, once per package
void ShellController::offerInstalledPackages()
{
    NotificationServer *notes = NotificationServer::instance();
    if (!notes) return;
    if (!m_offersHooked) {
        m_offersHooked = true;
        connect(notes, &NotificationServer::actionInvoked, this, [this](uint id, const QString &key) {
            const QString path = m_offers.take(id);
            if (path.isEmpty()) return;
            if (key == QLatin1String("trash")) {
                QFile::moveToTrash(path);
                zirah::forgetInstalled(path);
            } else {
                zirah::markKept(path);
            }
        });
    }
    for (const zirah::InstalledPackage &p : zirah::packagesToOffer(QDateTime::currentSecsSinceEpoch())) {
        const QString name = p.name.isEmpty() ? QFileInfo(p.path).completeBaseName() : p.name;
        const uint id = notes->notify(tr("Installer"), 0, QString(), tr("%1 is installed").arg(name),
                                      tr("Its software package in %1 isn’t needed any more. Move it to the Trash?").arg(QFileInfo(p.path).dir().dirName()),
                                      {QStringLiteral("trash"), tr("Move to Trash"), QStringLiteral("keep"), tr("Keep")},
                                      {{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.Installer")}}, -1);   // a banner for a moment, then it waits in the list
        m_offers.insert(id, p.path);
        zirah::markOffered(p.path);
    }
}

// "Sara's stick is plugged in. Check it for viruses?", with Check. Only when
// it's switched on (it's off at first) and the checker is here already.
void ShellController::offerStickCheck(const QString &place, const QString &name)
{
    namespace viruses = zirah::viruses;
    NotificationServer *notes = NotificationServer::instance();
    if (!notes || place.isEmpty() || !viruses::Settings::load().sticks || !viruses::engineHere()) return;
    if (!m_sticksHooked) {
        m_sticksHooked = true;
        connect(notes, &NotificationServer::actionInvoked, this, [this](uint id, const QString &key) {
            const QString at = m_sticks.take(id);
            if (!at.isEmpty() && key == QLatin1String("check")) zirah::launchDetached({QString::fromLatin1(viruses::kProgram), at}, QStringLiteral("zirah-viruscheck"));
        });
    }
    const uint id = notes->notify(tr("Check for viruses"), 0, QString(), tr("%1 is plugged in").arg(name), tr("Check it for known viruses before you open anything on it?"),
                                  {QStringLiteral("check"), tr("Check"), QStringLiteral("no"), tr("Not now")},
                                  {{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.VirusCheck")}}, -1);
    m_sticks.insert(id, place);
}

// ---- prefs ------------------------------------------------------------------

void ShellController::normalizePrefs()
{
    // 0.9.8's "clock.24h" was written down as true for everyone who never
    // chose, so only false (12 hours) was a choice (clockrule.h)
    if (!m_prefs.contains("clock.hours") && m_prefs.contains("clock.24h"))
        m_prefs.insert("clock.hours", zirah::clockrule::choice({}, m_prefs.value("clock.24h")));
    // 0.9.13's one see-through level for windows: Frosted's and Glass's now (windowlevel.h)
    zirah::windowlevel::migrate(m_prefs);
    QVariantMap out;
    for (const PrefSpec &p : prefSpecs()) {
        const QVariant v = m_prefs.contains(p.key) ? coercePref(p, m_prefs.value(p.key)) : QVariant();
        out.insert(p.key, v.isValid() ? v : p.def);
    }
    // The look to go back to when high contrast goes off
    const QString from = m_prefs.value("a11y.contrastFrom").toString();
    if (!from.isEmpty()) out.insert("a11y.contrastFrom", from);
    m_prefs = out;
}

QString ShellController::setPref(const QString &key, const QVariant &value)
{
    const PrefSpec *p = prefSpec(key);
    if (!p) return tr("That isn’t a setting.");
    const QVariant v = coercePref(*p, value);
    if (!v.isValid()) return tr("That isn’t a choice for this setting.");
    if (key == "bar.weather") {
        setTopBar("show.weather", v.toBool() ? QStringLiteral("on") : QStringLiteral("off"));
        return {};
    }
    if (m_prefs.value(key) == v) return {};
    if (key == "a11y.contrast") {
        // High contrast is the Mono look; off brings back the one before
        if (v.toBool()) {
            if (m_theme != "Mono") m_prefs.insert("a11y.contrastFrom", m_theme);
            m_prefs.insert(key, true);
            if (m_theme != "Mono") { m_theme = "Mono"; applyThemeToCompositor(); }
        } else {
            m_prefs.insert(key, false);
            const QString back = m_prefs.value("a11y.contrastFrom").toString();
            m_prefs.remove("a11y.contrastFrom");
            if (m_theme == "Mono" && !back.isEmpty() && back != "Mono") { m_theme = back; applyThemeToCompositor(); }
        }
        saveSettings();
        emit settingsChanged();
        return {};
    }
    m_prefs.insert(key, v);
    saveSettings();
    emit settingsChanged();
    applyPrefs({key});
    return {};
}

void ShellController::foldersMoved(const QVariantMap &moved)
{
    QMap<QString, QString> moves;
    const QString home = QDir::homePath();
    for (auto it = moved.cbegin(); it != moved.cend(); ++it)
        if (it.key().startsWith(home + u'/') && it.value().toString().startsWith(home + u'/')) moves.insert(it.key(), it.value().toString());
    bool changed = false;
    for (auto it = m_wallpapers.begin(); it != m_wallpapers.end(); ++it) {
        const QString was = it.value().toString(), now = homefolders::movedPath(was, moves);
        if (now != was) { it.value() = now; changed = true; }
    }
    if (!changed) return;
    saveSettings();
    emit settingsChanged();
}

void ShellController::applyPrefs(const QStringList &keys)
{
    for (const QString &key : keys) {
        if (key.startsWith("corner.") || key == "a11y.zoom" || key == "a11y.invert" || key == "sheet.hold" || key == "dock.hide") applyPrefsToCompositor();
        if (key.startsWith("region.")) {
            writeSessionEnv();
            applyRegion();
        }
        if (key == "clock.hours" || key == "clock.week" || key == "clock.islamic" || key == "region.formats") tickClock();
        if (key == "a11y.solid") applyThemeToCompositor();
        if (key == "privacy.mic") muteMicrophones(!m_prefs.value("privacy.mic").toBool(), true);
    }
}

void ShellController::applyPrefsToCompositor()
{
    if (!m_ipc->connected()) return;
    // Zoom, inverted colours and the hot corners that do something
    // (src/desktop-plugin runs "zirah-shell --corner" for those), at once
    auto cornerOn = [this](const char *which) { const QString w = m_prefs.value(QString("corner.") + which).toString(); return !w.isEmpty() && w != "none"; };
    // Where the dock is, so a window that opens over it but fits beside it is
    // put there (src/desktop-plugin, 25 Dec 2026); nothing when it always hides
    const bool dockKept = m_dockRect.isValid() && !m_mainScreen.isEmpty() && m_prefs.value("dock.hide").toString() != "always";
    const QString dockRoom = dockKept ? QString("%1 %2 %3 %4 %5").arg(m_mainScreen).arg(m_dockRect.x()).arg(m_dockRect.y())
                                                  .arg(m_dockRect.width()).arg(m_dockRect.height())
                                      : QString();
    m_ipc->call("wayfire/set-config-options",
                {{"zirah-desktop/zoom", m_prefs.value("a11y.zoom").toBool()},
                 {"zirah-desktop/invert", m_prefs.value("a11y.invert").toBool()},
                 {"zirah-desktop/corner_tl", cornerOn("tl")}, {"zirah-desktop/corner_bl", cornerOn("bl")},
                 {"zirah-desktop/corner_br", cornerOn("br")},
                 {"zirah-desktop/dock_room", dockRoom},
                 // Super held that long brings up the shortcut sheet (src/input-plugin; 0 never)
                 {"zirah-input/hold_delay", qRound(m_prefs.value("sheet.hold").toString().toDouble() * 1000)}});
}

void ShellController::corner(const QString &which, int screen)
{
    const QString what = m_prefs.value("corner." + which).toString();
    // On the screen whose corner it was: the bottom right one hid the windows of the
    // screen in front instead (31 Dec 2026). Wayfire's calls take its output's ID
    // (without one, the screen with the focus).
    const QJsonObject on = screen >= 0 ? QJsonObject{{"output_id", screen}} : QJsonObject{};
    if (what == "windows") { closePanels(); m_ipc->call("scale/toggle", on); }
    else if (what == "desktops") { closePanels(); m_ipc->call("expo/toggle", on); }
    else if (what == "desktop") m_ipc->call("wm-actions/toggle_showdesktop", on);
    else if (what == "apps") toggleLauncher();
    else if (what == "lock") lock();
}

void ShellController::toggleInvert() { setPref("a11y.invert", !m_prefs.value("a11y.invert").toBool()); }

// What a Mac keyboard's key, a touchpad gesture (src/input-plugin) or a
// keyboard's sound and brightness keys (shortcuts.h) asked for
void ShellController::inputAction(const QString &what)
{
    QString act = what;
    if (what.startsWith("gesture-")) {
        // "gesture-up-expo": up with the overview of all desktops open
        const QString gesture = what.mid(8).section('-', 0, 0), open = what.mid(8).section('-', 1);
        if (!open.isEmpty() && (gesture == "up" || gesture == "down")) {
            if (open == "expo") toggleOverview();
            else if (open == "scale") toggleWindowsOverview();
            return;
        }
        // What Control Panel › Keyboard & Mouse set for that gesture
        act = m_prefs.value("gesture." + gesture).toString();
        if (act.isEmpty() || act == "none") return;
    }
    auto step = [](const QVariantMap &m, int by) { return qBound(0, m.value("percent").toInt() + by, 100); };
    auto shot = [this](const char *how, bool copy) {
        QStringList argv{"systemd-cat", "-t", "zirah-screenshot", "zirah-screenshot", QString::fromLatin1(how)};
        if (copy) argv << "--copy";
        closePanels();
        runDetached(argv);
    };
    if (act == "windows") toggleWindowsOverview();
    else if (act == "desktops") toggleOverview();
    else if (act == "desktop") showDesktop();
    else if (act == "apps") toggleLauncher();
    else if (act == "lock") lock();
    else if (act == "search") openSearch();
    else if (act == "emoji") openEmoji();
    else if (act == "taskmanager") openTaskManager();
    // Super+C and the keyboard's Calculator key (Shortcuts "calculator")
    else if (act == "calculator") { closePanels(); launchOrFocus("org.zirah.Calculator"); }
    // Alt+Space: the window menu of the window in front (Shortcuts "window-menu")
    else if (act == "window-menu") { if (m_focused.contains("id")) openWindowMenu(m_focused.value("id").toInt()); }
    // Super+Shift+M: Arrange for the window in front (Shortcuts "arrange")
    else if (act == "arrange") { if (m_focused.contains("id")) openArrange(m_focused.value("id").toInt()); }
    else if (act == "shortcuts") { if (KeySheet *s = KeySheet::instance()) s->keep(); }
    else if (act == "widgets") { if (PluginHost *p = PluginHost::instance()) p->showSheet(); }
    // Voice typing (Super+Y; Ctrl twice comes from the compositor itself) and read aloud (Super+R)
    else if (act == "voice-typing") { if (VoiceTyping *v = VoiceTyping::instance()) v->toggle(); }
    else if (act == "read-aloud") {
        // Again while it reads: stop
        if (ReadAloud *r = ReadAloud::instance()) {
            if (r->state() == QLatin1String("reading") || r->state() == QLatin1String("paused") || r->state() == QLatin1String("starting")) r->stop();
            else r->readSelection();
        }
    }
    else if (act == "dnd") { if (NotificationServer *n = NotificationServer::instance()) n->setDoNotDisturb(!n->doNotDisturb()); }
    else if (act == "desktop-left") { if (m_workspace > 0) setWorkspace(m_workspace - 1); }
    else if (act == "desktop-right") { if (m_workspace + 1 < m_workspaceCount) setWorkspace(m_workspace + 1); }
    else if (act == "screenshot-screen") shot("--screen", false);
    else if (act == "screenshot-area") shot("--area", false);
    else if (act == "screenshot-bar") shot("--bar", false);
    else if (act == "screenshot-screen-copy") shot("--screen", true);
    else if (act == "screenshot-area-copy") shot("--area", true);
    else if (act == "volume-up") setVolume(step(m_sound, 5));
    else if (act == "volume-down") setVolume(step(m_sound, -5));
    else if (act == "mute") toggleMute();
    else if (act == "mic-mute") runDetached({"wpctl", "set-mute", "@DEFAULT_AUDIO_SOURCE@", "toggle"});
    else if (act == "brightness-up") setBrightness(qMax(1, step(m_brightness, 5)));
    else if (act == "brightness-down") setBrightness(qMax(1, step(m_brightness, -5)));
}

// Numbers in the digits chosen in Control Panel › Language & Region: ۱۲۳
// are Pakistan's Pashto numbers (ps_PK writes them; its "." and "," are kept
// for C programs), 123 Urdu's, when the formats would write the others.
// Empty: the formats' own.
static QString numbersLocale(const QString &digits, const QString &formats, const QString &langs)
{
    if (digits == QLatin1String("eastern")) {
        // The digits of the first language that has its own: Arabic's ٠١٢
        // (its own country's, else Egypt's), Hindi's ०१२ (Marathi's formats,
        // the same as India's but with Devanagari digits), else Urdu and
        // Pashto's ۰۱۲
        QString first = langs.section(u':', 0, 0);
        if (first.isEmpty()) first = qEnvironmentVariable("LANGUAGE").section(u':', 0, 0);
        first = first.section(u'.', 0, 0);
        const QString code = first.section(u'_', 0, 0);
        if (code == QLatin1String("ar"))
            return (first.contains(u'_') && QLocale(first).zeroDigit() == QStringLiteral("٠") ? first : QStringLiteral("ar_EG")) + QStringLiteral(".UTF-8");
        if (code == QLatin1String("hi")) return QStringLiteral("mr_IN.UTF-8");
        return QStringLiteral("ps_PK.UTF-8");
    }
    if (digits != QLatin1String("latin")) return {};
    QString base = formats;
    for (const char *v : {"LC_ALL", "LC_NUMERIC", "LANG"})
        if (base.isEmpty()) base = qEnvironmentVariable(v);
    return QLocale(base.section('.', 0, 0)).zeroDigit() == QLatin1String("0") ? QString() : QStringLiteral("ur_PK.UTF-8");
}

// The locales this computer has, as "locale -a" lists them ("ur_PK.utf8"),
// asked afresh: Control Panel makes those it offers when they're picked (a
// sealed Zirah has all of them already), and a running program's C library
// reads its list of locales once (/usr/lib/locale/locale-archive), so
// newlocale() here wouldn't see one made after the shell started
static QSet<QString> localesHere()
{
    QSet<QString> out;
    QProcess p;
    p.start(QStringLiteral("locale"), {QStringLiteral("-a")});
    if (!p.waitForFinished(3000)) { p.kill(); p.waitForFinished(500); return out; }
    for (const QByteArray &line : p.readAllStandardOutput().split('\n'))
        if (const QByteArray l = line.trimmed(); !l.isEmpty()) out << QString::fromLatin1(l);
    return out;
}

// NAME ("ur_PK.UTF-8", "sr_RS.UTF-8@latin") is among them (as "ur_PK.utf8");
// without the list (locale missing or stuck), as this program's C library sees it
static bool localeIn(const QSet<QString> &here, const QString &name)
{
    if (name == QLatin1String("C.UTF-8")) return true;
    if (here.isEmpty()) {
        const locale_t l = newlocale(LC_ALL_MASK, name.toLatin1().constData(), locale_t(0));
        if (!l) return false;
        freelocale(l);
        return true;
    }
    QString n = name;
    return here.contains(n.replace(QLatin1String(".UTF-8"), QLatin1String(".utf8")));
}

// The language variables for the chosen languages, formats, digits and
// letters (Control Panel › Language & Region), each naming a locale this
// computer has (sessionlocale.h): LANG=en.UTF-8 for "English" alone left every
// program in plain ASCII (the combined check of 0.9.10 Beta)
QList<QPair<QByteArray, QString>> ShellController::regionEnv() const
{
    QList<QPair<QByteArray, QString>> out;
    const QString langs = m_prefs.value("region.languages").toString();
    QString formats = m_prefs.value("region.formats").toString();
    const QSet<QString> here = langs.isEmpty() && formats.isEmpty() ? QSet<QString>() : localesHere();
    const auto localeHere = [&here](const QString &name) { return localeIn(here, name); };
    if (!formats.isEmpty() && !localeHere(formats)) formats.clear();
    if (const QString lang = zirah::sessionlocale::lang(langs, formats, localeHere); !lang.isEmpty()) {
        out << qMakePair(QByteArray("LANG"), lang);
        out << qMakePair(QByteArray("LANGUAGE"), langs);
    }
    QString numbers = numbersLocale(m_prefs.value("region.digits").toString(), formats, langs);
    if (!numbers.isEmpty() && !localeHere(numbers)) numbers.clear();
    if (!formats.isEmpty())
        for (const char *lc : {"LC_TIME", "LC_NUMERIC", "LC_MONETARY", "LC_PAPER", "LC_MEASUREMENT", "LC_ADDRESS", "LC_TELEPHONE", "LC_NAME"})
            if (qstrcmp(lc, "LC_NUMERIC") != 0 || numbers.isEmpty()) out << qMakePair(QByteArray(lc), formats);
    if (!numbers.isEmpty()) out << qMakePair(QByteArray("LC_NUMERIC"), numbers);
    const QString letters = m_prefs.value("region.letters").toString();
    if (letters == QLatin1String("nastaliq") || letters == QLatin1String("naskh")) out << qMakePair(QByteArray("ZIRAH_LETTERS"), letters);
    return out;
}

// Apps started from here on: the chosen languages, formats and pointer size
void ShellController::applyRegion()
{
    // Formats, digits and letters that aren't chosen (any more) aren't set:
    // digits put back to the language's own no longer leave LC_NUMERIC on
    // Eastern ones. (LANG stays as it is until a language is chosen.)
    const auto env = regionEnv();
    for (const char *k : {"LC_TIME", "LC_NUMERIC", "LC_MONETARY", "LC_PAPER", "LC_MEASUREMENT", "LC_ADDRESS", "LC_TELEPHONE", "LC_NAME", "ZIRAH_LETTERS"})
        if (std::none_of(env.cbegin(), env.cend(), [&](const auto &e) { return e.first == k; })) qunsetenv(k);
    for (const auto &[key, value] : env) qputenv(key.constData(), value.toUtf8());
    // The pointer's size (Keyboard & Mouse, Accessibility: Wayfire's input/cursor_size)
    qputenv("XCURSOR_SIZE", QByteArray::number(pointerSize()));
}

// The same for the next login: zirah-session reads this file (only when it changed)
void ShellController::writeSessionEnv()
{
    QString text = QStringLiteral("# Written by the Zirah shell (Control Panel › Language & Region, › Accessibility).\n"
                                  "# zirah-session reads it at login.\n");
    text += QStringLiteral("XCURSOR_SIZE=%1\n").arg(pointerSize());
    for (const auto &[key, value] : regionEnv()) text += QString::fromLatin1(key) + u'=' + value + u'\n';
    const QString path = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/zirah/session.env";
    QFile old(path);
    if (old.open(QIODevice::ReadOnly) && old.read(64 * 1024) == text.toUtf8()) return;
    old.close();
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) { f.write(text.toUtf8()); f.commit(); }
}


// ---- Control Panel › Privacy › Used today ----------------------------------
// ~/.local/state/zirah/privacy-log.json: [{what: camera|mic|screen, app, from, to}],
// the last 8 days, kept on this computer only
static QString privacyLogPath()
{
    return qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + "/.local/state") + "/zirah/privacy-log.json";
}

void ShellController::logUse(const QSet<QString> &now)
{
    const QDateTime t = QDateTime::currentDateTime();
    QJsonArray ended;
    for (auto it = m_inUse.begin(); it != m_inUse.end();) {
        if (now.contains(it.key())) { ++it; continue; }
        ended.append(QJsonObject{{"what", it.key().section('|', 0, 0)}, {"app", it.key().section('|', 1)},
                                 {"from", it.value().toString(Qt::ISODate)}, {"to", t.toString(Qt::ISODate)}});
        if (LockerDiary *d = LockerDiary::instance()) d->used(it.key().section('|', 0, 0), it.key().section('|', 1), it.value(), t);
        it = m_inUse.erase(it);
    }
    for (const QString &k : now) if (!m_inUse.contains(k)) m_inUse.insert(k, t);
    // What's in use right now is in the log too (until: still going), so the
    // page shows it as it happens
    QFile f(privacyLogPath());
    QJsonArray log;
    if (f.open(QIODevice::ReadOnly)) { log = QJsonDocument::fromJson(f.read(4 << 20)).array(); f.close(); }
    QJsonArray kept;
    const QString oldest = t.addDays(-8).toString(Qt::ISODate);
    for (const auto &v : std::as_const(log)) {
        const QJsonObject o = v.toObject();
        if (o.value("to").toString().isEmpty()) continue;            // last time's "still going": replaced below
        if (o.value("to").toString() >= oldest) kept.append(o);
    }
    for (const auto &e : std::as_const(ended)) kept.append(e);
    for (auto it = m_inUse.cbegin(); it != m_inUse.cend(); ++it)
        kept.append(QJsonObject{{"what", it.key().section('|', 0, 0)}, {"app", it.key().section('|', 1)}, {"from", it.value().toString(Qt::ISODate)}, {"to", ""}});
    if (ended.isEmpty() && kept.size() == log.size() && m_inUse.isEmpty()) return;
    QDir().mkpath(QFileInfo(privacyLogPath()).path());
    QSaveFile out(privacyLogPath());
    if (out.open(QIODevice::WriteOnly)) { out.write(QJsonDocument(kept).toJson(QJsonDocument::Compact)); out.commit(); }
}

void ShellController::muteMicrophones(bool mute, bool all)
{
    // wpctl lists the sources ("Sources:" under Audio, "47. Built-in Audio…")
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [p, mute, all] {
        const QStringList lines = QString::fromUtf8(p->readAllStandardOutput()).split('\n');
        bool inSources = false;
        static const QRegularExpression idRe("^[\\s│├└─*]*\\s(\\d+)\\.\\s");
        for (const QString &line : lines) {
            if (line.contains("Sources:")) { inSources = true; continue; }
            if (inSources && (line.contains("Filters:") || line.contains("Streams:") || line.contains("Sinks:") || line.trimmed() == "Video" || line.contains("Devices:"))) inSources = false;
            if (!inSources) continue;
            const auto m = idRe.match(line);
            if (m.hasMatch() && (all || mute)) QProcess::startDetached("wpctl", {"set-mute", m.captured(1), mute ? "1" : "0"});
        }
        p->deleteLater();
    });
    p->start("wpctl", {"status"});
}

int ShellController::pointerSize() const
{
    const int n = m_session ? m_session->option("input/cursor_size").toInt() : 0;
    return n >= 16 && n <= 96 ? n : 24;
}

void ShellController::pointerChanged()
{
    writeSessionEnv();
    applyRegion();
}
