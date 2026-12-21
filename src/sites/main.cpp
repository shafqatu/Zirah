// zirah-site: web apps (Control Panel › Web Apps; Make App in Firefox).
//
//   zirah-site list                      the apps, as JSON (Control Panel reads it)
//   zirah-site enable ID                 turn one on: profile, icon, video module, .desktop, dock
//   zirah-site disable ID [--sign-out]   turn it off; --sign-out also forgets its sign-in
//   zirah-site run ID [URL]              start it (the .desktop file's Exec)
//   zirah-site cmd ID back|forward|reload|open|home|quit
//                                         the top bar's menu, passed to the running app
//   zirah-site move ID BROWSER|default   open it in another browser from now on (a Chrome,
//                                         Edge, Brave or Chromium that's installed, or Firefox),
//                                         or with the others again; a running app starts again there
//   zirah-site make URL NAME             an app of any https site (Make App)
//   zirah-site video [--check|--update]  Google's video module: ask, install or update
//
// Your browser (src/common/browsers.h, Control Panel › Browser): a web app opens
// in the browser links open in, unless it was moved or web apps stay in Firefox.
// In Firefox it is walled by AppArmor (zirah.site.<id>); in a Chromium-type
// browser from Flathub, Flatpak's sandbox walls the browser, and the app has a
// profile of its own inside it (~/.var/app/<flatpak id>/data/zirah-sites/<id>):
// its own window (--app), its own sign-in, the system's title bar.
//
// Started by Firefox as /usr/libexec/zirah/zirah-webapps-bridge, it is the
// native-messaging host of the Make App add-on (webapps@zirah).
//
// enable, make and video print one JSON object per line while they work
// ({"step": ...}) and end with {"ok": true|false, ...}.
#include "../downloads-firefox/bridge/framing.h"
#include "browsers.h"
#include "chromiumflags.h"
#include "icon.h"
#include "site.h"
#include "widevine.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QTextStream>
#include <QUrl>

#include <csignal>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/resource.h>
#include <unistd.h>

#include <vector>

using namespace zirah::sites;
namespace browsers = zirah::browsers;

namespace
{
constexpr const char *kFirefox = "/usr/lib/firefox-esr/firefox-esr";
constexpr const char *kAddonId = "webapps@zirah";

void say(const QJsonObject &o)
{
    std::fputs(QJsonDocument(o).toJson(QJsonDocument::Compact).constData(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

int done(bool ok, const QString &error = {}, const QJsonObject &more = {})
{
    QJsonObject o = more;
    o.insert(QStringLiteral("ok"), ok);
    if (!error.isEmpty()) o.insert(QStringLiteral("error"), error);
    say(o);
    return ok ? 0 : 1;
}

QJsonObject toJson(const Site &s)
{
    QJsonObject o{
        {QStringLiteral("id"), s.id},
        {QStringLiteral("appId"), s.appId()},
        {QStringLiteral("name"), s.name},
        {QStringLiteral("category"), s.category},
        {QStringLiteral("caption"), s.caption},
        {QStringLiteral("host"), QUrl(s.start).host()},
        {QStringLiteral("protectedVideo"), s.needsProtectedVideo()},
        {QStringLiteral("own"), s.own},
        {QStringLiteral("on"), isOn(s)},
        {QStringLiteral("letter"), s.name.left(1).toUpper()},
    };
    o.insert(QStringLiteral("icon"), QFileInfo::exists(iconPath(s)) ? iconPath(s) : QString());
    // Where it opens (Control Panel › Browser, the top bar's app menu)
    o.insert(QStringLiteral("browser"), browsers::forSite(s.id, s.needsProtectedVideo()));
    o.insert(QStringLiteral("moved"), browsers::readChoice().moved.value(s.id));
    QJsonArray needs;
    for (const QString &n : s.needs) needs << n;
    o.insert(QStringLiteral("needs"), needs);
    return o;
}

void setPinned(const Site &s, bool on)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                    QStringLiteral("org.zirah.Shell"), QStringLiteral("SetPinned"));
    m << s.appId() << on;
    QDBusConnection::sessionBus().call(m, QDBus::Block, 3000);
}

// The browser processes of a web app in a Chromium-type browser: the ones started
// with its profile, inside the Flatpak's sandbox (not bwrap and Flatpak's own, which
// would end the sandbox at once, without the browser closing properly)
QList<int> chromiumProcesses(const Site &s)
{
    // Chrome writes its processes' command lines again as one line, with spaces
    QList<QByteArray> needles;
    for (const browsers::Browser &b : browsers::all())
        if (!b.builtIn()) needles << QByteArray("--user-data-dir=") + browsers::profileDir(b, s.id).toUtf8();
    QList<int> pids;
    for (const QString &pid : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs)) {
        bool num = false;
        const int p = pid.toInt(&num);
        if (!num || p == ::getpid()) continue;
        if (QFileInfo(QStringLiteral("/proc/%1").arg(p)).ownerId() != ::getuid()) continue;
        QFile cmd(QStringLiteral("/proc/%1/cmdline").arg(p));
        if (!cmd.open(QIODevice::ReadOnly)) continue;
        const QByteArray line = cmd.readAll() + '\0';
        QByteArray first = line.left(line.indexOf('\0'));
        if (first.contains(' ')) first = first.left(first.indexOf(' '));
        const QByteArray program = QFileInfo(QString::fromLocal8Bit(first)).fileName().toLocal8Bit();
        if (program == "bwrap" || program == "flatpak" || program == "flatpak-spawn" || program == "xdg-dbus-proxy") continue;
        for (const QByteArray &n : needles) {
            const qsizetype at = line.indexOf(n);
            const char after = at >= 0 ? line.at(at + n.size()) : 'x';   // line ends in '\0', so there's one
            if (after == '\0' || after == ' ') { pids << p; break; }
        }
    }
    return pids;
}

// Every process of a running web app: its systemd units, any Firefox started with its
// name elsewhere, and the browser it runs in from Flathub
void stopRunning(const Site &s)
{
    QProcess::execute(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("stop"), QStringLiteral("app-zirah-") + s.appId() + QStringLiteral("-*")});
    const QByteArray needle = QByteArray("--name") + '\0' + s.appId().toUtf8() + '\0';
    for (const QString &pid : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs)) {
        bool num = false;
        const int p = pid.toInt(&num);
        if (!num || p == ::getpid()) continue;
        QFile cmd(QStringLiteral("/proc/%1/cmdline").arg(p));
        if (!cmd.open(QIODevice::ReadOnly)) continue;
        const QByteArray line = cmd.readAll() + '\0';
        if (line.startsWith(kFirefox) && line.contains(needle) && QFileInfo(QStringLiteral("/proc/%1").arg(p)).ownerId() == ::getuid()) ::kill(p, SIGTERM);
    }
    // Chrome and the like close their windows on SIGTERM; a few seconds, then for good
    QList<int> left = chromiumProcesses(s);
    for (const int p : left) ::kill(p, SIGTERM);
    for (int i = 0; i < 50 && !left.isEmpty(); ++i) {
        ::usleep(100 * 1000);
        left = chromiumProcesses(s);
    }
    for (const int p : left) ::kill(p, SIGKILL);
}

bool anyProtectedOn()
{
    for (const Site &s : all())
        if (s.needsProtectedVideo() && isOn(s)) return true;
    return false;
}

int list()
{
    QJsonArray apps;
    for (const Site &s : all()) apps << toJson(s);
    bool known = false;
    const bool available = widevine::knownAvailable(&known);
    say(QJsonObject{{QStringLiteral("apps"), apps},
                    {QStringLiteral("video"), QJsonObject{{QStringLiteral("available"), available},
                                                          {QStringLiteral("known"), known},
                                                          {QStringLiteral("installed"), widevine::installedVersion()}}}});
    return 0;
}

bool getVideo(QString *error)
{
    say(QJsonObject{{QStringLiteral("step"), QStringLiteral("video-check")}});
    const widevine::Offer offer = widevine::ask();
    if (!offer.error.isEmpty() && widevine::installedVersion().isEmpty()) {
        *error = QStringLiteral("Couldn't reach Mozilla's update service: ") + offer.error;
        return false;
    }
    if (!offer.error.isEmpty()) return true;   // offline: keep the copy there is
    if (!offer.offered) {
        *error = QStringLiteral("not-available");
        return false;
    }
    if (widevine::installedVersion() == offer.version) return true;
    qint64 last = -1;
    return widevine::install(offer, [&last, &offer](qint64 doneBytes, qint64) {
        const qint64 mb = doneBytes / (1024 * 1024);
        if (mb == last) return;
        last = mb;
        say(QJsonObject{{QStringLiteral("step"), QStringLiteral("video")}, {QStringLiteral("done"), doneBytes}, {QStringLiteral("total"), offer.size}});
    }, error);
}

// When the app last looked for its icon and found none (it then keeps its
// letter tile and looks again when opened, at most once a day: a site that
// was slow or down when it was turned on, or that changed since)
QString iconTriedPath(const Site &s) { return appDir(s) + QStringLiteral("/icon-tried"); }

void noteIconTried(const Site &s)
{
    QFile f(iconTriedPath(s));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(QByteArray::number(QDateTime::currentSecsSinceEpoch()) + '\n');
}

bool iconDue(const Site &s)
{
    if (QFileInfo::exists(iconPath(s))) return false;
    const QFileInfo tried(iconTriedPath(s));
    return !tried.exists() || tried.lastModified().secsTo(QDateTime::currentDateTime()) > 24 * 3600;
}

// zirah-site icon ID: look again; found, the app's tile becomes its icon
int icon(const Site &s)
{
    if (!s.valid() || !isOn(s) || QFileInfo::exists(iconPath(s))) return 0;
    noteIconTried(s);
    QString why;
    if (!fetchIcon(QUrl(s.start), iconPath(s), &why, s.signIn, s.iconHint)) return done(false, why);
    QFile::remove(letterPath(s));
    QFile::remove(iconTriedPath(s));
    QString error;
    if (!writeDesktop(s, &error)) return done(false, error);
    return done(true, {}, toJson(s));
}

int enable(const Site &s, bool pin)
{
    if (!s.valid()) return done(false, QStringLiteral("No such web app"));
    QDir().mkpath(appDir(s));
    QFile::setPermissions(appDir(s), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    if (s.needsProtectedVideo()) {
        QString error;
        if (!getVideo(&error)) return done(false, error, QJsonObject{{QStringLiteral("id"), s.id}});
    }
    if (!QFileInfo::exists(iconPath(s))) {
        say(QJsonObject{{QStringLiteral("step"), QStringLiteral("icon")}});
        QString why;
        if (!fetchIcon(QUrl(s.start), iconPath(s), &why, s.signIn, s.iconHint)) {   // none: a Zirah letter tile
            writeLetterTile(s);
            noteIconTried(s);
        }
    }
    QString error;
    if (!writeUserJs(s, widevine::gmpPath(), &error) || !writeDesktop(s, &error)) return done(false, error);
    if (pin) setPinned(s, true);
    return done(true, {}, toJson(s));
}

int disable(const Site &s, bool signOut)
{
    if (!s.valid()) return done(false, QStringLiteral("No such web app"));
    stopRunning(s);
    QFile::remove(desktopPath(s.id));
    setPinned(s, false);
    // An own site is removed whole; a listed one keeps its sign-in unless asked
    if (signOut || s.own) {
        QDir(appDir(s)).removeRecursively();
        // …and its sign-ins in the browsers from Flathub, and where it was moved
        for (const browsers::Browser &b : browsers::all())
            if (!b.builtIn()) QDir(browsers::profileDir(b, s.id)).removeRecursively();
        browsers::setMoved(s.id, {});
    }
    if (!anyProtectedOn()) widevine::remove();
    return done(true, {}, QJsonObject{{QStringLiteral("id"), s.id}});
}

bool inOwnUnit(const Site &s)
{
    QFile f(QStringLiteral("/proc/self/cgroup"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    return f.readAll().contains(QByteArray("/app-zirah-") + s.appId().toUtf8() + '-');
}

bool apparmorOn()
{
    QFile f(QStringLiteral("/sys/module/apparmor/parameters/enabled"));
    return f.open(QIODevice::ReadOnly) && f.readAll().startsWith('Y');
}

// Firefox keeps its list of profiles (and crash reports) in $XDG_CONFIG_HOME/mozilla
// or ~/.mozilla: the main Firefox's, which the wall keeps out of reach. Each web
// app gets a config folder of its own, with links to the few shared settings
// Firefox reads; the wall still decides what behind each link may be read.
QString ownConfig(const Site &s)
{
    const QString dir = appDir(s) + QStringLiteral("/config");
    QDir().mkpath(dir);
    const QByteArray env = qgetenv("XDG_CONFIG_HOME");
    const QString shared = env.startsWith('/') ? QString::fromLocal8Bit(env) : QDir::homePath() + QStringLiteral("/.config");
    for (const char *name : {"zirah", "gtk-3.0", "gtk-4.0", "dconf", "fontconfig", "user-dirs.dirs", "user-dirs.locale", "mimeapps.list", "zirah-mimeapps.list"}) {
        const QString link = dir + QLatin1Char('/') + QLatin1String(name), target = shared + QLatin1Char('/') + QLatin1String(name);
        const QFileInfo li(link);
        if (li.isSymLink() && li.symLinkTarget() == target) continue;
        if (li.isSymLink() || li.isFile()) QFile::remove(link);
        if (!li.isDir() || li.isSymLink()) QFile::link(target, link);
    }
    return dir;
}

// Chromium's settings for the app's own profile, before it starts: the system's
// title bar ("Use system title bar and borders"), no first-run questions. Only
// these keys are set; the rest of what Chromium keeps there stays as it is.
void prepareChromiumProfile(const QString &dir)
{
    QDir().mkpath(dir + QStringLiteral("/Default"));
    QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    const QString first = dir + QStringLiteral("/First Run");
    if (!QFileInfo::exists(first)) {
        QFile f(first);
        if (f.open(QIODevice::WriteOnly)) f.close();
    }
    const QString path = dir + QStringLiteral("/Default/Preferences");
    QJsonObject prefs;
    {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) prefs = QJsonDocument::fromJson(f.readAll()).object();
    }
    QJsonObject browser = prefs.value(QStringLiteral("browser")).toObject();
    QJsonObject before = prefs;
    browser.insert(QStringLiteral("custom_chrome_frame"), false);
    browser.insert(QStringLiteral("check_default_browser"), false);
    browser.insert(QStringLiteral("has_seen_welcome_page"), true);
    prefs.insert(QStringLiteral("browser"), browser);
    if (prefs == before && QFileInfo::exists(path)) return;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(prefs).toJson(QJsonDocument::Compact));
    f.commit();
}

// The shell knows a window's app by the .desktop file's StartupWMClass. Firefox names
// the window after the app (org.zirah.Site.<id>); a Chromium-type browser names an
// --app window after its address (browsers::appWindowClass), so the line follows
// where the app opens.
void setWindowClass(const Site &s, const QString &windowClass)
{
    const QString path = desktopPath(s.id);
    QFile in(path);
    if (windowClass.isEmpty() || !in.open(QIODevice::ReadOnly)) return;
    QStringList lines = QString::fromUtf8(in.readAll()).split(QLatin1Char('\n'));
    in.close();
    const QString want = QStringLiteral("StartupWMClass=") + windowClass;
    bool found = false, changed = false;
    for (QString &l : lines) {
        if (!l.startsWith(QLatin1String("StartupWMClass="))) continue;
        found = true;
        if (l != want) { l = want; changed = true; }
    }
    if (!found) {
        // After the [Desktop Entry] group's last line
        int at = lines.size();
        while (at > 0 && lines.at(at - 1).isEmpty()) --at;
        lines.insert(at, want);
        changed = true;
    }
    if (!changed) return;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(lines.join(QLatin1Char('\n')).toUtf8());
    f.commit();
}

// In Chrome, Edge, Brave or Chromium from Flathub: its own window (--app) with its own
// profile, under Zirah's title bar. Flatpak puts it in a scope of its own
// (app-flatpak-<id>-….scope), so the firewall knows it as that browser.
int runInChromium(const Site &s, const browsers::Browser &b, const QString &start)
{
    const QString profile = browsers::profileDir(b, s.id);
    prepareChromiumProfile(profile);
    // Zirah Passwords and Downloads: a browser reads their bridge manifests from each
    // profile folder, and setup (src/browser-helpers) puts them in every web app's; a
    // profile made just now hasn't had them yet
    if (!QFileInfo::exists(profile + QStringLiteral("/NativeMessagingHosts/org.zirah.passwords.json")))
        browsers::setupHelpers(b);
    // A link handed to an app that's already open makes a window of its own there: the
    // first window keeps the name the shell knows
    if (start == s.start || chromiumProcesses(s).isEmpty()) setWindowClass(s, browsers::appWindowClass(b, QUrl(start)));
    zirah::chromium::applyToFlatpak(b.flatpakId);
    QStringList args{QStringLiteral("run"), QStringLiteral("--branch=stable"), b.flatpakId,
                     QStringLiteral("--user-data-dir=") + profile, QStringLiteral("--class=") + s.appId(),
                     QStringLiteral("--no-first-run"), QStringLiteral("--no-default-browser-check"), QStringLiteral("--app=") + start};
    args << zirah::chromium::switches();
    QList<QByteArray> bytes;
    for (const QString &a : args) bytes << a.toLocal8Bit();
    std::vector<char *> argv{const_cast<char *>("/usr/bin/flatpak")};
    for (QByteArray &a : bytes) argv.push_back(a.data());
    argv.push_back(nullptr);
    ::execv(argv[0], argv.data());
    std::perror("zirah-site: couldn't start the browser");
    return 1;
}

int run(const Site &s, const QString &url)
{
    if (!s.valid()) {
        std::fputs("zirah-site: no such web app\n", stderr);
        return 2;
    }
    // Your browser, or the one it was moved to; Firefox when that isn't there
    if (const browsers::Browser *b = browsers::find(browsers::forSite(s.id, s.needsProtectedVideo())); b && !b->builtIn()) {
        if (iconDue(s)) {
            noteIconTried(s);
            QProcess::startDetached(QStringLiteral("/usr/bin/zirah-site"), {QStringLiteral("icon"), s.id});
        }
        QString start = s.start;
        if (!url.isEmpty() && QUrl(url).scheme() == QLatin1String("https")) start = url;
        return runInChromium(s, *b, start);
    }
    // In a unit named after the app, as the shell starts apps, so the firewall
    // and Network Monitor know it by its own name
    // Still on its letter tile: look for the icon again, beside the app (the
    // shell's dock starts it straight in its own unit, so here, before that)
    if (iconDue(s)) {
        noteIconTried(s);
        QProcess::startDetached(QStringLiteral("/usr/bin/zirah-site"), {QStringLiteral("icon"), s.id});
    }
    if (!inOwnUnit(s)) {
        setWindowClass(s, s.appId());   // in Firefox again, after another browser
        const QString unit = QStringLiteral("app-zirah-%1-%2").arg(s.appId()).arg(QString::number(::getpid() % 1000000).rightJustified(6, QLatin1Char('0')));
        QStringList args{QStringLiteral("--user"), QStringLiteral("--quiet"), QStringLiteral("--collect"), QStringLiteral("--unit=") + unit,
                         QStringLiteral("--slice=app.slice"), QStringLiteral("--property=ExitType=cgroup"), QStringLiteral("--"),
                         QStringLiteral("/usr/bin/zirah-site"), QStringLiteral("run"), s.id};
        if (!url.isEmpty()) args << url;
        return QProcess::execute(QStringLiteral("systemd-run"), args) == 0 ? 0 : 1;
    }
    QString error;
    if (!writeUserJs(s, widevine::gmpPath(), &error)) {
        std::fprintf(stderr, "zirah-site: %s\n", qPrintable(error));
        return 1;
    }
    QString start = s.start;
    if (!url.isEmpty() && QUrl(url).scheme() == QLatin1String("https")) start = url;
    ::setenv("ZIRAH_SITE", s.id.toUtf8().constData(), 1);
    ::setenv("ZIRAH_SITE_FILE", s.file.toUtf8().constData(), 1);
    ::setenv("XDG_CONFIG_HOME", ownConfig(s).toUtf8().constData(), 1);
    // And its own cache: Firefox makes $XDG_CACHE_HOME/mozilla at start, and
    // fails ("Profile Missing") when the wall refuses ~/.cache/mozilla
    const QString cache = appDir(s) + QStringLiteral("/cache");
    QDir().mkpath(cache);
    ::setenv("XDG_CACHE_HOME", cache.toUtf8().constData(), 1);
    if (s.needsProtectedVideo() && !widevine::gmpPath().isEmpty()) ::setenv("MOZ_GMP_PATH", widevine::gmpPath().toUtf8().constData(), 1);
    else ::unsetenv("MOZ_GMP_PATH");
    ::unsetenv("MOZ_APP_REMOTINGNAME");

    const QByteArray name = s.appId().toUtf8(), profile = profileDir(s).toUtf8(), page = start.toUtf8(), wall = apparmorProfile(s).toUtf8();
    if (apparmorOn()) {
        // aa-exec refuses (and nothing starts) if the app's profile isn't loaded
        const char *argv[] = {"/usr/bin/aa-exec", "-p", wall.constData(), "--", kFirefox, "--name", name.constData(), "--profile", profile.constData(), page.constData(), nullptr};
        ::execv(argv[0], const_cast<char **>(argv));
    } else {
        const char *argv[] = {kFirefox, "--name", name.constData(), "--profile", profile.constData(), page.constData(), nullptr};
        ::execv(argv[0], const_cast<char **>(argv));
    }
    std::perror("zirah-site: couldn't start Firefox");
    return 1;
}

int command(const Site &s, const QString &what)
{
    static const QStringList known{QStringLiteral("back"), QStringLiteral("forward"), QStringLiteral("reload"), QStringLiteral("open"), QStringLiteral("home")};
    if (s.valid() && what == QLatin1String("quit")) {
        stopRunning(s);
        return 0;
    }
    if (!s.valid() || !known.contains(what)) return 2;
    QSaveFile f(profileDir(s) + QStringLiteral("/zirah-site-cmd"));
    if (!f.open(QIODevice::WriteOnly)) return 1;
    f.write(what.toUtf8() + '\n');
    return f.commit() ? 0 : 1;
}

// Open it in another browser from now on; a running copy closes and opens again there.
// Each browser keeps its own sign-in, so the person signs in once more there.
int move(const Site &s, const QString &to)
{
    if (!s.valid()) return done(false, QStringLiteral("No such web app"));
    const bool back = to == QLatin1String("default") || to.isEmpty();
    const browsers::Browser *b = back ? nullptr : browsers::find(to);
    if (!back && !b) return done(false, QStringLiteral("No such browser"));
    if (b && !browsers::canHost(*b, s.needsProtectedVideo()))
        return done(false, b->protectedVideo ? QStringLiteral("%1 isn’t installed").arg(b->name)
                                             : QStringLiteral("%1 can’t play protected video").arg(b->name));
    const QString before = browsers::forSite(s.id, s.needsProtectedVideo());
    browsers::setMoved(s.id, b ? b->id : QString());
    const QString after = browsers::forSite(s.id, s.needsProtectedVideo());
    bool restarted = false;
    if (before != after && isOn(s)) {
        bool wasRunning = !chromiumProcesses(s).isEmpty();
        if (!wasRunning) {
            QProcess p;
            p.start(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("--quiet"), QStringLiteral("is-active"),
                                                  QStringLiteral("app-zirah-") + s.appId() + QStringLiteral("-*")});
            p.waitForFinished(5000);
            wasRunning = p.exitCode() == 0;
        }
        if (wasRunning) {
            stopRunning(s);
            QProcess::startDetached(QStringLiteral("/usr/bin/zirah-site"), {QStringLiteral("run"), s.id});
            restarted = true;
        }
    }
    return done(true, {}, QJsonObject{{QStringLiteral("id"), s.id}, {QStringLiteral("browser"), after}, {QStringLiteral("restarted"), restarted}});
}

int make(const QString &url, const QString &name)
{
    QString error;
    const Site s = makeOwn(url, name, &error);
    if (!s.valid()) return done(false, error);
    return enable(s, false);
}

int video(const QString &how)
{
    if (how == QLatin1String("--check")) {
        const widevine::Offer o = widevine::ask();
        return done(o.error.isEmpty(), o.error, QJsonObject{{QStringLiteral("available"), o.offered}, {QStringLiteral("version"), o.version}});
    }
    if (how == QLatin1String("--update") && !anyProtectedOn()) return done(true);   // nothing needs it
    QString error;
    const bool ok = getVideo(&error);
    return done(ok, error, QJsonObject{{QStringLiteral("installed"), widevine::installedVersion()}});
}

// ---- the Make App add-on's host -------------------------------------------------------------
bool parentIsFirefox()
{
    const QString parent = QFileInfo(QStringLiteral("/proc/%1/exe").arg(::getppid())).symLinkTarget();
    return parent == QLatin1String(kFirefox);
}

int nativeHost(int argc, char *argv[])
{
    if (::isatty(0) || ::isatty(1)) {
        std::fputs("zirah-webapps-bridge: Firefox starts this for the Make App add-on; it isn't run by hand.\n", stderr);
        return 2;
    }
    if (argc < 3 || std::strcmp(argv[2], kAddonId) != 0 || !parentIsFirefox()) return 2;
    std::signal(SIGPIPE, SIG_IGN);
    const int flags = ::fcntl(0, F_GETFL);
    if (flags < 0 || ::fcntl(0, F_SETFL, flags | O_NONBLOCK) < 0) return 1;
    // A QGuiApplication (offscreen) because icons are decoded with QImage
    ::setenv("QT_QPA_PLATFORM", "offscreen", 1);
    QGuiApplication app(argc, argv);
    zirah::downloads::Framing io(0, 1);
    io.onClosed = [&app] { app.quit(); };
    io.onMessage = [&io](QByteArray &json) {
        const QJsonObject m = QJsonDocument::fromJson(json).object();
        const QString type = m.value(QLatin1String("type")).toString();
        const QUrl url(m.value(QLatin1String("url")).toString());
        QJsonObject reply{{QStringLiteral("type"), type}};
        if (type == QLatin1String("state")) {
            // Is this site an app already?
            QString appId;
            for (const Site &s : all())
                if (isOn(s) && (s.stays.contains(url.host().toLower()))) appId = s.id;
            reply.insert(QStringLiteral("ok"), url.scheme() == QLatin1String("https"));
            reply.insert(QStringLiteral("app"), appId);
        } else if (type == QLatin1String("make")) {
            QString error;
            const Site s = makeOwn(url.toString(), m.value(QLatin1String("name")).toString(), &error);
            if (s.valid()) {
                if (!fetchIcon(url, iconPath(s), nullptr)) {
                    writeLetterTile(s);
                    noteIconTried(s);
                }
                if (!writeUserJs(s, QString(), &error) || !writeDesktop(s, &error)) QDir(appDir(s)).removeRecursively();
            }
            reply.insert(QStringLiteral("ok"), s.valid() && error.isEmpty());
            if (s.valid() && error.isEmpty()) {
                reply.insert(QStringLiteral("id"), s.id);
                reply.insert(QStringLiteral("name"), s.name);
            } else {
                reply.insert(QStringLiteral("error"), error);
            }
        } else {
            reply.insert(QStringLiteral("ok"), false);
        }
        io.send(QJsonDocument(reply).toJson(QJsonDocument::Compact));
    };
    return app.exec();
}
}

int main(int argc, char *argv[])
{
    if (QFileInfo(QString::fromLocal8Bit(argv[0])).fileName() == QLatin1String("zirah-webapps-bridge")) return nativeHost(argc, argv);
    const struct rlimit none{0, 0};
    ::setrlimit(RLIMIT_CORE, &none);
    const QString cmd = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString();
    const QString a = argc > 2 ? QString::fromLocal8Bit(argv[2]) : QString();
    const QString b = argc > 3 ? QString::fromLocal8Bit(argv[3]) : QString();
    if (cmd == QLatin1String("run")) {
        QCoreApplication app(argc, argv);   // no event loop: it execs Firefox
        return run(find(a), b);
    }
    // Icons are decoded with QImage, which wants a QGuiApplication; no screen is used
    ::setenv("QT_QPA_PLATFORM", "offscreen", 1);
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-site"));
    if (cmd == QLatin1String("list")) return list();
    if (cmd == QLatin1String("enable")) return enable(find(a), !a.startsWith(QLatin1String("own-")));
    if (cmd == QLatin1String("icon")) return icon(find(a));
    if (cmd == QLatin1String("disable")) return disable(find(a), b == QLatin1String("--sign-out"));
    if (cmd == QLatin1String("cmd")) return command(find(a), b);
    if (cmd == QLatin1String("move")) return move(find(a), b);
    if (cmd == QLatin1String("make")) return make(a, b);
    if (cmd == QLatin1String("video")) return video(a);
    std::fputs("usage: zirah-site list | enable ID | disable ID [--sign-out] | run ID [URL] | cmd ID back|forward|reload|open|home|quit\n"
               "                   | move ID BROWSER|default | make URL NAME | video [--check|--update]\n", stderr);
    return 2;
}
