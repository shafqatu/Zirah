#pragma once
// Your browser (Control Panel › Browser, Welcome's "Your web browser", the
// canvas board BrowserChoice): the browser links open in, and web apps too.
// Firefox ESR is built in and always stays, as the fallback; Chrome, Edge,
// Brave and Chromium come from Flathub through Zirah Store's helper
// (zirah-store-helper browser ID) and are kept up to date with the other
// store apps. Edge is made for Intel and AMD chips only.
//
// The person's choice is ~/.config/zirah/browser.conf (QSettings, INI),
// which Welcome writes at the first start:
//
//   [Browser]
//   Choice=firefox|chrome|edge|brave|chromium
//   WebApps=true|false      web apps open in that browser too (false: Firefox)
//   Pending=true            picked, not installed yet: zirah-browser gets it
//                           at login, and links open in Firefox until then
//   [WebApps]
//   <web app id>=<browser id>   one web app moved to another browser
//
// Which browser links really open in is the mimeapps default for
// x-scheme-handler/https (as Control Panel › Software › "Web pages and links"
// sets it): yours() reads it, makeDefault() writes it.
//
// Qt Core only (zirah-site and zirah-browser use it too); the QML side is
// browserlist.h.
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace zirah::browsers
{
struct Browser
{
    QString id;           // firefox, chrome, edge, brave, chromium
    QString name;         // Firefox, Chrome… (product names: not translated)
    QString letter;       // its made-up letter tile (no real logos anywhere)
    QString color;        // the tile's colour
    QString flatpakId;    // empty for Firefox (built in)
    QString desktopId;    // firefox-esr, com.google.Chrome…: the mimeapps default
    QString maker;        // Google, Microsoft, Brave, the Chromium project
    QString packaging;    // "builtin", "volunteers" (Chrome, Edge), "maker" (Brave), "open" (Chromium)
    QString flagsName;    // the Flathub wrapper's flags file: chrome, edge, brave, chromium
    QString windowPrefix; // what starts an --app window's Wayland app id (appWindowClass)
    qint64 downloadBytes = 0, diskBytes = 0;   // Flathub, 16 Dec 2026 (the app alone)
    QString runtimeBranch;                      // its org.freedesktop.Platform: 25.08, 26.08
    qint64 sharedBytes = 0;                     // that runtime's download with its GL and codec parts, when it isn't here yet
    bool x86Only = false;
    bool protectedVideo = true;   // Widevine for Netflix and the like (Flathub's Chromium has none)
    bool builtIn() const { return flatpakId.isEmpty(); }
};

/** Firefox, then Chrome, Edge, Brave and Chromium. */
const QList<Browser> &all();
const Browser *find(const QString &id);
const Browser *byFlatpak(const QString &flatpakId);
const Browser *byDesktop(const QString &desktopId);

/** "x86_64" or "aarch64" (ZIRAH_BROWSERS_ARCH in tests and pictures). */
QString arch();
/** Made for this computer's kind of chip (Edge: Intel and AMD only). */
bool availableHere(const Browser &b);
/** "builtin" (Firefox), "system" (/var/lib/flatpak, Zirah Store's), "user" (~/.local/share/flatpak) or "". */
QString installedWhere(const Browser &b);
bool installed(const Browser &b);
/** Where Flatpak deploys it, or "" (for "flatpak info --show-size" and the like). */
QString deployDir(const Browser &b);
/** The download of the parts apps from Flathub share that it needs and that aren't here yet (0: here). */
qint64 sharedBytesNeeded(const Browser &b);

// ---- ~/.config/zirah/browser.conf
QString configPath();
struct Choice
{
    QString browser = QStringLiteral("firefox");
    bool webApps = true;
    bool pending = false;
    QHash<QString, QString> moved;   // web app id → browser id
};
Choice readChoice();
void setChoice(const QString &browserId, bool pending);
void setPending(bool pending);
void setWebApps(bool follow);
/** One web app in another browser; "" puts it back with the others. */
void setMoved(const QString &siteId, const QString &browserId);

// ---- where links and web apps open
/** The desktop id links open in now (mimeapps, x-scheme-handler/https), or "". */
QString linksDefault();
/** The browser links open in now: one of ours that's installed, or "" (another app). */
QString yours();
/** Make it the default for web pages and links (http, https, HTML), as Software's
 *  "Web pages and links" does, and the choice in browser.conf. */
bool makeDefault(const Browser &b, QString *error = nullptr);
/** Where web apps open unless moved: your browser (WebApps=true) or Firefox. */
QString followTarget();
/** Where this web app opens now: moved, or with the others; only a browser that's
 *  installed, made for this chip, and (for Netflix and the like) plays protected video. */
QString forSite(const QString &siteId, bool needsProtectedVideo);
/** Can this web app open in this browser here? */
bool canHost(const Browser &b, bool needsProtectedVideo);

// ---- web apps in Chromium-type browsers
/** The web app's own profile, inside the Flatpak's own data folder (its walls let it in):
 *  ~/.var/app/<flatpak id>/data/zirah-sites/<site id>. */
QString profileDir(const Browser &b, const QString &siteId);
/** The Wayland app id the browser gives a window opened with --app=URL in a profile
 *  of its own (it pays no heed to --class there): Chromium's "chrome-web.whatsapp.com__-Default",
 *  Chrome's "com.google.Chrome.flextop.chrome-web.whatsapp.com__-Default" (both seen 16 Dec). */
QString appWindowClass(const Browser &b, const QUrl &start);

// ---- Zirah's helpers in the browser (Passwords, Downloads; another program's)
/** /usr/lib/zirah/zirah-browser-helpers when it's there (ZIRAH_BROWSER_HELPERS in tests), or "". */
QString helpersProgram();
/** "zirah-browser-helpers setup <flatpak id>", when the program is there; quietly nothing otherwise. */
void setupHelpers(const Browser &b);

// ---- getting a browser (zirah-browser get), as Zirah Store's other jobs
/** $XDG_RUNTIME_DIR/zirah/store-jobs: one JSON per app being installed outside the
 *  store's window, which Zirah Store shows as its own jobs. */
QString jobsDir();
QString jobFile(const Browser &b);
/** The transient user unit that gets it: zirah-browser-get-<id>. */
QString jobUnit(const Browser &b);
}
