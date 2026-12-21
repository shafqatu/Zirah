#include "site.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

namespace zirah::sites
{
namespace
{
QStringList strings(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &x : v.toArray())
        if (x.isString() && !x.toString().isEmpty() && x.toString().size() < 256) out << x.toString().toLower();
    return out;
}

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 256 * 1024) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

// A .desktop value: one line, no control characters
QString desktopValue(QString s)
{
    s.replace(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")), QStringLiteral(" "));
    return s.trimmed();
}

QString categoriesFor(const QString &category)
{
    if (category == QLatin1String("watch")) return QStringLiteral("AudioVideo;Video;Player;");
    if (category == QLatin1String("work")) return QStringLiteral("Office;Network;");
    if (category == QLatin1String("talk")) return QStringLiteral("Network;InstantMessaging;");
    return QStringLiteral("Network;");
}

QString jsString(const QString &s)
{
    QString o = s;
    o.replace(QLatin1Char('\\'), QLatin1String("\\\\")).replace(QLatin1Char('"'), QLatin1String("\\\""));
    return QLatin1Char('"') + o + QLatin1Char('"');
}
}

bool validId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9][a-z0-9-]{0,62}$"));
    return re.match(id).hasMatch();
}

QString catalogDir()
{
    const QByteArray test = qgetenv("ZIRAH_SITES_CATALOG");
    return test.isEmpty() ? QStringLiteral("/usr/share/zirah/sites") : QString::fromLocal8Bit(test);
}

QString dataDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/sites");
}

QString appDir(const Site &s)
{
    return s.own ? dataDir() + QStringLiteral("/own/") + s.id : dataDir() + QLatin1Char('/') + s.id;
}

QString profileDir(const Site &s) { return appDir(s) + QStringLiteral("/profile"); }
QString iconPath(const Site &s) { return appDir(s) + QStringLiteral("/icon.png"); }
QString letterPath(const Site &s) { return appDir(s) + QStringLiteral("/letter.svg"); }

bool writeLetterTile(const Site &s)
{
    // Zirah's hues (as Control Panel's tiles), picked from the id, not the site's colours
    static const char *hues[] = {"#0F766E", "#B45309", "#6D28D9", "#BE185D", "#475569", "#047857", "#4F46E5", "#0369A1", "#C2410C", "#1D4ED8"};
    uint h = 0;
    for (const QChar ch : s.id) h = (h * 31 + ch.unicode()) % 9973;
    QString letter = s.name.left(1).toUpper().toHtmlEscaped();
    if (letter.isEmpty()) letter = QStringLiteral("?");
    const QString svg = QStringLiteral(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 256 256\">"
        "<rect width=\"256\" height=\"256\" rx=\"60\" fill=\"%1\"/>"
        "<text x=\"128\" y=\"128\" dy=\".35em\" text-anchor=\"middle\" font-family=\"Inter, sans-serif\" font-size=\"128\" font-weight=\"700\" fill=\"#FFFFFF\">%2</text></svg>\n")
        .arg(QLatin1String(hues[h % 10]), letter);
    QSaveFile f(letterPath(s));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(svg.toUtf8());
    return f.commit();
}

QString desktopPath(const QString &id)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/applications/org.zirah.Site.") + id + QStringLiteral(".desktop");
}

Site fromJson(const QJsonObject &o, bool own, const QString &file)
{
    Site s;
    s.id = o.value(QLatin1String("id")).toString();
    if (!validId(s.id)) return {};
    s.name = o.value(QLatin1String("name")).toString().left(64).trimmed();
    s.category = own ? QStringLiteral("own") : o.value(QLatin1String("category")).toString();
    s.start = o.value(QLatin1String("start")).toString();
    s.caption = o.value(QLatin1String("caption")).toString().left(120);
    s.stays = strings(o.value(QLatin1String("stays")));
    s.signIn = strings(o.value(QLatin1String("signIn")));
    for (const QJsonValue &x : o.value(QLatin1String("needs")).toArray())   // (keeps its case: protectedVideo)
        if (x.isString() && x.toString().size() < 64) s.needs << x.toString();
    s.order = o.value(QLatin1String("order")).toInt(1000);
    // Only the catalog's, on https
    if (!own) {
        const QUrl hint(o.value(QLatin1String("icon")).toString());
        if (hint.scheme() == QLatin1String("https") && !hint.host().isEmpty()) s.iconHint = hint;
    }
    s.own = own;
    s.file = file;
    // An own site's id always starts with "own-", so it can't stand in for one of the catalog's
    if (own != s.id.startsWith(QLatin1String("own-"))) return {};
    return s.valid() ? s : Site{};
}

QList<Site> all()
{
    QList<Site> out;
    const QDir cat(catalogDir());
    for (const QString &f : cat.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        const Site s = fromJson(readJson(cat.filePath(f)), false, cat.filePath(f));
        if (s.valid() && f == s.id + QStringLiteral(".json")) out << s;
    }
    std::stable_sort(out.begin(), out.end(), [](const Site &a, const Site &b) { return a.order < b.order; });
    QList<Site> own;
    const QDir mine(dataDir() + QStringLiteral("/own"));
    for (const QString &d : mine.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString file = mine.filePath(d) + QStringLiteral("/site.json");
        const Site s = fromJson(readJson(file), true, file);
        if (s.valid() && s.id == d) own << s;
    }
    std::stable_sort(own.begin(), own.end(), [](const Site &a, const Site &b) { return a.name.localeAwareCompare(b.name) < 0; });
    return out + own;
}

Site find(const QString &id)
{
    if (!validId(id)) return {};
    if (id.startsWith(QLatin1String("own-"))) {
        const QString file = dataDir() + QStringLiteral("/own/") + id + QStringLiteral("/site.json");
        const Site s = fromJson(readJson(file), true, file);
        return s.id == id ? s : Site{};
    }
    const QString file = catalogDir() + QLatin1Char('/') + id + QStringLiteral(".json");
    const Site s = fromJson(readJson(file), false, file);
    return s.id == id ? s : Site{};
}

bool isOn(const Site &s) { return QFileInfo::exists(desktopPath(s.id)); }

bool writeDesktop(const Site &s, QString *error)
{
    QDir().mkpath(QFileInfo(desktopPath(s.id)).absolutePath());
    QSaveFile f(desktopPath(s.id));
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    const QString host = QUrl(s.start).host();
    QString d;
    d += QStringLiteral("[Desktop Entry]\nType=Application\n");
    d += QStringLiteral("Name=") + desktopValue(s.name) + QLatin1Char('\n');
    d += QStringLiteral("Comment=") + desktopValue(host) + QStringLiteral(" as an app\n");
    d += QStringLiteral("Exec=/usr/bin/zirah-site run ") + s.id + QLatin1Char('\n');
    if (QFileInfo::exists(iconPath(s))) d += QStringLiteral("Icon=") + iconPath(s) + QLatin1Char('\n');
    else if (QFileInfo::exists(letterPath(s))) d += QStringLiteral("Icon=") + letterPath(s) + QLatin1Char('\n');
    d += QStringLiteral("StartupWMClass=") + s.appId() + QLatin1Char('\n');
    d += QStringLiteral("StartupNotify=true\n");
    d += QStringLiteral("Categories=") + categoriesFor(s.category) + QLatin1Char('\n');
    d += QStringLiteral("X-Zirah-Site=") + s.id + QLatin1Char('\n');
    d += QStringLiteral("X-Zirah-Site-Category=") + s.category + QLatin1Char('\n');
    f.write(d.toUtf8());
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

bool writeUserJs(const Site &s, const QString &widevineDir, QString *error)
{
    QDir().mkpath(profileDir(s));
    QFile::setPermissions(appDir(s), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QFile::setPermissions(profileDir(s), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QStringList p;
    auto pref = [&p](const char *name, const QString &value) { p << QStringLiteral("user_pref(\"%1\", %2);").arg(QLatin1String(name), value); };
    p << QStringLiteral("// Written by zirah-site for the web app %1 each time it starts; changes here are lost.").arg(s.name);
    // The app has no tabs: a link that opens a new tab gets a window of its own
    pref("browser.link.open_newwindow", QStringLiteral("2"));
    pref("browser.link.open_newwindow.restriction", QStringLiteral("0"));
    pref("browser.tabs.warnOnClose", QStringLiteral("false"));
    pref("browser.tabs.closeWindowWithLastTab", QStringLiteral("true"));
    pref("browser.sessionstore.resume_from_crash", QStringLiteral("false"));
    pref("browser.startup.couldRestoreSession.count", QStringLiteral("-1"));   // no "Open previous tabs?" bar
    pref("browser.startup.page", QStringLiteral("0"));
    pref("browser.shell.checkDefaultBrowser", QStringLiteral("false"));
    pref("browser.aboutwelcome.enabled", QStringLiteral("false"));
    pref("browser.startup.homepage_override.mstone", jsString(QStringLiteral("ignore")));
    pref("datareporting.policy.dataSubmissionPolicyBypassNotification", QStringLiteral("true"));
    pref("browser.translations.automaticallyPopup", QStringLiteral("false"));
    pref("browser.toolbars.bookmarks.visibility", jsString(QStringLiteral("never")));
    pref("browser.download.useDownloadDir", QStringLiteral("true"));
    pref("browser.download.folderList", QStringLiteral("1"));   // the Downloads folder
    // A web app is a site kept as an app on purpose, so its data stays (as
    // other browsers do for installed web apps): its request to keep it
    // (navigator.storage.persist(), which WhatsApp makes each time it opens)
    // is answered yes, without Firefox's "Allow … to store data in persistent
    // storage?" (the Acer, 16 Dec 2026). Only in web apps' own profiles;
    // Firefox itself still asks. 1 = allow (SitePermissions' default when a
    // site has no answer of its own)
    pref("permissions.default.persistent-storage", QStringLiteral("1"));
    // Protected video: one copy of Google's module for all web apps, kept current by zirah-site
    const bool drm = s.needsProtectedVideo() && !widevineDir.isEmpty();
    pref("media.eme.enabled", drm ? QStringLiteral("true") : QStringLiteral("false"));
    if (drm) {
        pref("media.gmp-widevinecdm.visible", QStringLiteral("true"));
        pref("media.gmp-widevinecdm.enabled", QStringLiteral("true"));
        pref("media.gmp-widevinecdm.version", jsString(QStringLiteral("system-installed")));
        pref("media.gmp-widevinecdm.autoupdate", QStringLiteral("false"));
    } else {
        pref("media.gmp-widevinecdm.enabled", QStringLiteral("false"));
    }
    QSaveFile f(profileDir(s) + QStringLiteral("/user.js"));
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    f.write((p.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

Site makeOwn(const QString &url, const QString &name, QString *error)
{
    const QUrl u(url);
    if (u.scheme() != QLatin1String("https") || u.host().isEmpty()) {
        if (error) *error = QStringLiteral("Only https:// sites can be made into apps");
        return {};
    }
    const QString host = u.host().toLower();
    QString title = name.simplified().left(48);
    if (title.isEmpty()) title = host;
    // id: own-<the name in plain letters>, made unique
    QString slug = title.toLower();
    slug.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), QStringLiteral("-"));
    slug = slug.mid(0, 40);
    while (slug.endsWith(QLatin1Char('-'))) slug.chop(1);
    while (slug.startsWith(QLatin1Char('-'))) slug.remove(0, 1);
    if (slug.isEmpty()) slug = QStringLiteral("site");
    QString id = QStringLiteral("own-") + slug;
    for (int n = 2; QFileInfo::exists(dataDir() + QStringLiteral("/own/") + id); ++n) id = QStringLiteral("own-%1-%2").arg(slug).arg(n);

    QStringList stays{host};
    if (host.startsWith(QLatin1String("www."))) stays << host.mid(4);
    else if (host.count(QLatin1Char('.')) == 1) stays << QStringLiteral("www.") + host;
    QUrl start = u;
    start.setFragment({});
    const QJsonObject o{
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), title},
        {QStringLiteral("category"), QStringLiteral("own")},
        {QStringLiteral("start"), start.toString()},
        {QStringLiteral("stays"), QJsonArray::fromStringList(stays)},
        {QStringLiteral("signIn"), QJsonArray()},
        {QStringLiteral("needs"), QJsonArray()},
        {QStringLiteral("caption"), host},
    };
    Site s = fromJson(o, true, QString());
    if (!s.valid()) {
        if (error) *error = QStringLiteral("That address can't be an app");
        return {};
    }
    QDir().mkpath(appDir(s));
    QFile::setPermissions(appDir(s), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    s.file = appDir(s) + QStringLiteral("/site.json");
    QSaveFile f(s.file);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return {};
    }
    f.write(QJsonDocument(o).toJson());
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return {};
    }
    return s;
}

QString apparmorProfile(const Site &s)
{
    return s.own ? QStringLiteral("zirah.site.own") : QStringLiteral("zirah.site.") + s.id;
}
}
