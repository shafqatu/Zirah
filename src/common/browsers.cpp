#include "browsers.h"
#include "opener.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>

#include <functional>

namespace zirah::browsers
{
namespace
{
// The four kinds of web page a browser opens by default (Software's "Web pages and links")
const QStringList kLinkTypes{QStringLiteral("x-scheme-handler/https"), QStringLiteral("x-scheme-handler/http"),
                             QStringLiteral("text/html"), QStringLiteral("application/xhtml+xml")};

QString systemFlatpak()
{
    const QByteArray env = qgetenv("FLATPAK_SYSTEM_DIR");
    return env.isEmpty() ? QStringLiteral("/var/lib/flatpak") : QString::fromLocal8Bit(env);
}

QString userFlatpak()
{
    const QByteArray env = qgetenv("FLATPAK_USER_DIR");
    return env.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/flatpak")
                         : QString::fromLocal8Bit(env);
}

bool deployed(const QString &root, const QString &flatpakId)
{
    return QFileInfo::exists(root + QStringLiteral("/app/") + flatpakId + QStringLiteral("/current/active/metadata"));
}

constexpr qint64 MB = 1000 * 1000;   // as Flathub counts them
}

const QList<Browser> &all()
{
    static const QList<Browser> list = [] {
        QList<Browser> l;
        Browser firefox;
        firefox.id = QStringLiteral("firefox");
        firefox.name = QStringLiteral("Firefox");
        firefox.letter = QStringLiteral("F");
        firefox.color = QStringLiteral("#EA580C");
        firefox.desktopId = QStringLiteral("firefox-esr");
        firefox.maker = QStringLiteral("Mozilla");
        firefox.packaging = QStringLiteral("builtin");
        l << firefox;

        Browser chrome;
        chrome.id = QStringLiteral("chrome");
        chrome.name = QStringLiteral("Chrome");
        chrome.letter = QStringLiteral("C");
        chrome.color = QStringLiteral("#2563EB");
        chrome.flatpakId = chrome.desktopId = QStringLiteral("com.google.Chrome");
        chrome.maker = QStringLiteral("Google");
        chrome.packaging = QStringLiteral("volunteers");
        chrome.flagsName = QStringLiteral("chrome");
        chrome.windowPrefix = QStringLiteral("com.google.Chrome.flextop.chrome");   // seen 16 Dec (Flathub's wrapper adds its own id)
        chrome.downloadBytes = 162 * MB;
        chrome.diskBytes = 185 * MB;
        chrome.runtimeBranch = QStringLiteral("26.08");
        chrome.sharedBytes = 940 * MB;
        l << chrome;

        Browser edge;
        edge.id = QStringLiteral("edge");
        edge.name = QStringLiteral("Edge");
        edge.letter = QStringLiteral("E");
        edge.color = QStringLiteral("#0D9488");
        edge.flatpakId = edge.desktopId = QStringLiteral("com.microsoft.Edge");
        edge.maker = QStringLiteral("Microsoft");
        edge.packaging = QStringLiteral("volunteers");
        edge.flagsName = QStringLiteral("edge");
        edge.windowPrefix = QStringLiteral("com.microsoft.Edge.flextop.msedge");   // as Chrome's; not seen yet (x86-64 only)
        edge.downloadBytes = 217 * MB;
        edge.diskBytes = 242 * MB;
        edge.runtimeBranch = QStringLiteral("25.08");
        edge.sharedBytes = 940 * MB;
        edge.x86Only = true;
        l << edge;

        Browser brave;
        brave.id = QStringLiteral("brave");
        brave.name = QStringLiteral("Brave");
        brave.letter = QStringLiteral("B");
        brave.color = QStringLiteral("#DC2626");
        brave.flatpakId = brave.desktopId = QStringLiteral("com.brave.Browser");
        brave.maker = QStringLiteral("Brave");
        brave.packaging = QStringLiteral("maker");
        brave.flagsName = QStringLiteral("brave");
        brave.windowPrefix = QStringLiteral("com.brave.Browser.flextop.brave");   // as Chrome's; not seen yet
        brave.downloadBytes = 237 * MB;
        brave.diskBytes = 537 * MB;
        brave.runtimeBranch = QStringLiteral("25.08");
        brave.sharedBytes = 940 * MB;
        l << brave;

        Browser chromium;
        chromium.id = QStringLiteral("chromium");
        chromium.name = QStringLiteral("Chromium");
        chromium.letter = QStringLiteral("C");
        chromium.color = QStringLiteral("#475569");
        chromium.flatpakId = chromium.desktopId = QStringLiteral("org.chromium.Chromium");
        chromium.maker = QStringLiteral("the Chromium project");
        chromium.packaging = QStringLiteral("open");
        chromium.flagsName = QStringLiteral("chromium");
        chromium.windowPrefix = QStringLiteral("chrome");   // seen 16 Dec
        chromium.downloadBytes = 187 * MB;
        chromium.diskBytes = 481 * MB;
        chromium.runtimeBranch = QStringLiteral("25.08");
        chromium.sharedBytes = 940 * MB;   // (measured on arm64, 16 Dec: 1124 MB in all with Chromium)
        chromium.protectedVideo = false;
        l << chromium;
        return l;
    }();
    return list;
}

const Browser *find(const QString &id)
{
    for (const Browser &b : all())
        if (b.id == id) return &b;
    return nullptr;
}

const Browser *byFlatpak(const QString &flatpakId)
{
    if (flatpakId.isEmpty()) return nullptr;
    for (const Browser &b : all())
        if (b.flatpakId == flatpakId) return &b;
    return nullptr;
}

const Browser *byDesktop(const QString &desktopId)
{
    if (desktopId.isEmpty()) return nullptr;
    for (const Browser &b : all())
        if (b.desktopId == desktopId) return &b;
    return nullptr;
}

QString arch()
{
    const QByteArray env = qgetenv("ZIRAH_BROWSERS_ARCH");
    if (!env.isEmpty()) return QString::fromLatin1(env);
    const QString cpu = QSysInfo::currentCpuArchitecture();
    if (cpu == QLatin1String("arm64")) return QStringLiteral("aarch64");
    return cpu;
}

bool availableHere(const Browser &b) { return !b.x86Only || arch() == QLatin1String("x86_64"); }

QString installedWhere(const Browser &b)
{
    if (b.builtIn()) return QStringLiteral("builtin");
    if (deployed(systemFlatpak(), b.flatpakId)) return QStringLiteral("system");
    if (deployed(userFlatpak(), b.flatpakId)) return QStringLiteral("user");
    return {};
}

bool installed(const Browser &b) { return !installedWhere(b).isEmpty(); }

QString deployDir(const Browser &b)
{
    const QString where = installedWhere(b);
    if (where == QLatin1String("system")) return systemFlatpak() + QStringLiteral("/app/") + b.flatpakId + QStringLiteral("/current/active");
    if (where == QLatin1String("user")) return userFlatpak() + QStringLiteral("/app/") + b.flatpakId + QStringLiteral("/current/active");
    return {};
}

qint64 sharedBytesNeeded(const Browser &b)
{
    if (b.builtIn() || b.runtimeBranch.isEmpty()) return 0;
    const QString rel = QStringLiteral("/runtime/org.freedesktop.Platform/") + arch() + QLatin1Char('/') + b.runtimeBranch + QStringLiteral("/active");
    if (QFileInfo::exists(systemFlatpak() + rel) || QFileInfo::exists(userFlatpak() + rel)) return 0;
    return b.sharedBytes;
}

// ---- browser.conf ---------------------------------------------------------------

QString configPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/browser.conf");
}

Choice readChoice()
{
    Choice c;
    QSettings s(configPath(), QSettings::IniFormat);
    const QString pick = s.value(QStringLiteral("Browser/Choice"), QStringLiteral("firefox")).toString().trimmed().toLower();
    if (find(pick)) c.browser = pick;
    c.webApps = s.value(QStringLiteral("Browser/WebApps"), true).toBool();
    c.pending = s.value(QStringLiteral("Browser/Pending"), false).toBool() && c.browser != QLatin1String("firefox");
    s.beginGroup(QStringLiteral("WebApps"));
    for (const QString &site : s.childKeys()) {
        const QString to = s.value(site).toString().trimmed().toLower();
        if (find(to)) c.moved.insert(site, to);
    }
    s.endGroup();
    return c;
}

namespace
{
void save(const std::function<void(QSettings &)> &change)
{
    QDir().mkpath(QFileInfo(configPath()).absolutePath());
    QSettings s(configPath(), QSettings::IniFormat);
    change(s);
    s.sync();
}
}

void setChoice(const QString &browserId, bool pending)
{
    if (!find(browserId)) return;
    save([&](QSettings &s) {
        s.setValue(QStringLiteral("Browser/Choice"), browserId);
        if (pending && browserId != QLatin1String("firefox")) s.setValue(QStringLiteral("Browser/Pending"), true);
        else s.remove(QStringLiteral("Browser/Pending"));
        if (!s.contains(QStringLiteral("Browser/WebApps"))) s.setValue(QStringLiteral("Browser/WebApps"), true);
    });
}

void setPending(bool pending)
{
    save([&](QSettings &s) {
        if (pending) s.setValue(QStringLiteral("Browser/Pending"), true);
        else s.remove(QStringLiteral("Browser/Pending"));
    });
}

void setWebApps(bool follow)
{
    save([&](QSettings &s) { s.setValue(QStringLiteral("Browser/WebApps"), follow); });
}

void setMoved(const QString &siteId, const QString &browserId)
{
    if (siteId.isEmpty() || siteId.contains(QLatin1Char('/')) || siteId.contains(QLatin1Char('\\'))) return;
    save([&](QSettings &s) {
        const QString key = QStringLiteral("WebApps/") + siteId;
        if (browserId.isEmpty() || !find(browserId)) s.remove(key);
        else s.setValue(key, browserId);
    });
}

// ---- where links and web apps open -------------------------------------------------

QString linksDefault() { return zirah::defaultAppForType(QStringLiteral("x-scheme-handler/https")); }

QString yours()
{
    const QString desktop = linksDefault();
    if (desktop.isEmpty()) return QStringLiteral("firefox");   // nothing set: Firefox, as /usr/share/applications/mimeapps.list says
    const Browser *b = byDesktop(desktop);
    if (!b) return {};
    return installed(*b) && availableHere(*b) ? b->id : QStringLiteral("firefox");
}

bool makeDefault(const Browser &b, QString *error)
{
    if (!installed(b)) {
        if (error) *error = QStringLiteral("%1 isn’t installed").arg(b.name);
        return false;
    }
    for (const QString &type : kLinkTypes)
        if (!zirah::setDefaultApp(type, b.desktopId)) {
            if (error) *error = QStringLiteral("Couldn’t save the change to ~/.config/mimeapps.list");
            return false;
        }
    setChoice(b.id, false);
    return true;
}

QString followTarget()
{
    if (!readChoice().webApps) return QStringLiteral("firefox");
    const QString y = yours();
    return y.isEmpty() ? QStringLiteral("firefox") : y;
}

bool canHost(const Browser &b, bool needsProtectedVideo)
{
    return installed(b) && availableHere(b) && (!needsProtectedVideo || b.protectedVideo);
}

QString forSite(const QString &siteId, bool needsProtectedVideo)
{
    const Choice c = readChoice();
    if (const Browser *m = find(c.moved.value(siteId)); m && canHost(*m, needsProtectedVideo)) return m->id;
    if (const Browser *f = find(followTarget()); f && canHost(*f, needsProtectedVideo)) return f->id;
    return QStringLiteral("firefox");
}

QString appWindowClass(const Browser &b, const QUrl &start)
{
    if (b.windowPrefix.isEmpty()) return QString();
    // Chromium: GenerateApplicationNameFromURL (host + "_" + path), then what can't be in a
    // file name becomes "_" (ReplaceIllegalCharactersInPath), then program-…-profile folder
    QString name = start.host() + QLatin1Char('_') + start.path(QUrl::FullyEncoded);
    for (QChar &ch : name)
        if (ch.unicode() < 0x20 || ch.unicode() == 0x7f || QStringLiteral("\"~*/:<>?\\|").contains(ch)) ch = QLatin1Char('_');
    return b.windowPrefix + QLatin1Char('-') + name + QStringLiteral("-Default");
}

QString profileDir(const Browser &b, const QString &siteId)
{
    if (b.builtIn()) return {};
    return QDir::homePath() + QStringLiteral("/.var/app/") + b.flatpakId + QStringLiteral("/data/zirah-sites/") + siteId;
}

// ---- helpers ----------------------------------------------------------------------

QString helpersProgram()
{
    const QByteArray env = qgetenv("ZIRAH_BROWSER_HELPERS");
    const QString path = env.isEmpty() ? QStringLiteral("/usr/lib/zirah/zirah-browser-helpers") : QString::fromLocal8Bit(env);
    const QFileInfo fi(path);
    return fi.isFile() && fi.isExecutable() ? path : QString();
}

void setupHelpers(const Browser &b)
{
    const QString program = helpersProgram();
    if (program.isEmpty() || b.builtIn() || !installed(b)) return;
    QProcess p;
    p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    p.setStandardOutputFile(QProcess::nullDevice());
    p.start(program, {QStringLiteral("setup"), b.flatpakId});
    if (!p.waitForFinished(60000)) p.kill(), p.waitForFinished(2000);
}

// ---- jobs -------------------------------------------------------------------------

QString jobsDir()
{
    QString run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (run.isEmpty()) run = QDir::tempPath();
    return run + QStringLiteral("/zirah/store-jobs");
}

QString jobFile(const Browser &b) { return jobsDir() + QLatin1Char('/') + b.flatpakId + QStringLiteral(".json"); }

QString jobUnit(const Browser &b) { return QStringLiteral("zirah-browser-get-") + b.id; }
}
