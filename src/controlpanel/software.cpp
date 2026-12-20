#include "software.h"
#include "opener.h"
#include "storeentry.h"
#include "sysfacts.h"

#include <QDateTime>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTimer>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QProcess>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>
#include <QtConcurrent>

#include <pwd.h>
#include <unistd.h>

namespace
{
QHash<QString, QString> readEntry(const QString &file)
{
    QHash<QString, QString> kv;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text) || f.size() > 256 * 1024) return kv;
    bool inside = false;
    for (const QString &raw : QString::fromUtf8(f.readAll()).split('\n')) {
        const QString line = raw.trimmed();
        if (line.startsWith('[')) { inside = line == "[Desktop Entry]"; continue; }
        const int eq = line.indexOf('=');
        if (inside && eq > 0 && !line.startsWith('#')) kv.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
    }
    return kv;
}
QString localized(const QHash<QString, QString> &kv, const QString &key)
{
    const QString lang = QLocale::system().name(), shortLang = lang.section('_', 0, 0);
    for (const QString &k : {key + "[" + lang + "]", key + "[" + shortLang + "]", key})
        if (kv.contains(k)) return kv.value(k);
    return {};
}

struct Category { const char *id; const char *label; QStringList types; };
const QList<Category> &categories()
{
    static const QList<Category> list{
        {"web", QT_TRANSLATE_NOOP("Software", "Web pages and links"), {"x-scheme-handler/https", "x-scheme-handler/http", "text/html", "application/xhtml+xml"}},
        {"text", QT_TRANSLATE_NOOP("Software", "Text files"), {"text/plain"}},
        {"folders", QT_TRANSLATE_NOOP("Software", "Folders"), {"inode/directory"}},
        {"images", QT_TRANSLATE_NOOP("Software", "Images"), {"image/png", "image/jpeg", "image/gif", "image/webp", "image/svg+xml"}},
        {"pdf", QT_TRANSLATE_NOOP("Software", "PDF documents"), {"application/pdf"}},
        {"music", QT_TRANSLATE_NOOP("Software", "Music"), {"audio/mpeg", "audio/ogg", "audio/flac", "audio/x-wav"}},
        {"video", QT_TRANSLATE_NOOP("Software", "Videos"), {"video/mp4", "video/webm", "video/x-matroska"}},
        {"mail", QT_TRANSLATE_NOOP("Software", "Email links"), {"x-scheme-handler/mailto"}}};
    return list;
}
// An installed app's Icon= (for the page's pictures), or ""
QString iconOf(const QString &id)
{
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation))
        if (QFileInfo::exists(dir + "/" + id + ".desktop")) return readEntry(dir + "/" + id + ".desktop").value("Icon");
    return {};
}
QString userMimeapps() { return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/mimeapps.list"; }
QString userAutostart() { return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/autostart"; }

// Installed apps with their package and size (dpkg), on a worker thread
QVariantList collectApps()
{
    struct App { QString id, name, comment, path, icon; bool mine = false; qint64 fileSize = -1; };
    QList<App> apps;
    QSet<QString> seen;
    static const QSet<QString> hidden = [] {
        QSet<QString> ids;
        QFile f("/usr/share/ferrix/hidden-apps");
        if (f.open(QIODevice::ReadOnly | QIODevice::Text))
            for (const QString &l : QString::fromUtf8(f.readAll()).split('\n'))
                if (!l.trimmed().isEmpty() && !l.startsWith('#')) ids << l.trimmed();
        return ids;
    }();
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)) {
        for (const QFileInfo &fi : QDir(dir).entryInfoList({"*.desktop"}, QDir::Files, QDir::Name)) {
            const QString id = fi.completeBaseName();
            if (seen.contains(id)) continue;
            seen.insert(id);
            const auto kv = readEntry(fi.filePath());
            if (kv.value("Type", "Application") != "Application" || kv.value("NoDisplay") == "true" || kv.value("Hidden") == "true") continue;
            if (hidden.contains(id)) continue;
            if (kv.contains("OnlyShowIn") && !kv.value("OnlyShowIn").split(';', Qt::SkipEmptyParts).contains("Ferrix")) continue;
            const QString origin = ferrix::entryOrigin(fi.filePath(), kv.value("X-Flatpak"), kv.value("X-Ferrix-Wayland-Switches"));
            if (origin.isEmpty()) continue;   // Ferrix's copy for a store app that's gone
            App a{id, localized(kv, "Name"), localized(kv, "Comment"), origin, kv.value("Icon")};
            // A single-file app Ferrix's installer put in ~/Applications, just for you
            if (kv.value("X-Ferrix-Installed") == "appimage") {
                a.mine = true;
                const QFileInfo file(kv.value("X-Ferrix-File"));
                if (file.isFile()) a.fileSize = file.size();
            }
            apps << a;
        }
    }
    // Which package each came from, and how big the package is
    QHash<QString, QString> pkgOf;
    {
        QStringList paths;
        for (const App &a : apps) paths << a.path;
        QProcess p;
        p.start("dpkg-query", QStringList{"-S"} + paths);
        p.waitForFinished(8000);
        for (const QString &l : QString::fromUtf8(p.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts)) {
            const int sep = l.lastIndexOf(": ");
            if (sep > 0) pkgOf.insert(l.mid(sep + 2), l.left(sep).section(',', 0, 0).section(':', 0, 0));
        }
    }
    QHash<QString, qint64> sizeOf;
    {
        QProcess p;
        p.start("dpkg-query", {"-W", "-f", "${Package}\t${Installed-Size}\n"});
        p.waitForFinished(8000);
        for (const QString &l : QString::fromUtf8(p.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts))
            sizeOf.insert(l.section('\t', 0, 0), l.section('\t', 1).toLongLong() * 1024);
    }
    // Everything the Ferrix image came with stays (the uninstall helper refuses it too)
    QSet<QString> base;
    {
        QFile f("/usr/share/ferrix/base-packages");
        if (f.open(QIODevice::ReadOnly | QIODevice::Text))
            for (const QString &l : QString::fromUtf8(f.readAll()).split('\n', Qt::SkipEmptyParts)) base.insert(l.section(':', 0, 0).trimmed());
    }
    QVariantList out;
    for (const App &a : apps) {
        const QString pkg = pkgOf.value(a.path);
        const bool ferrixApp = a.id.startsWith("org.ferrix.") || (!pkg.isEmpty() && base.contains(pkg));
        // Where it came from, in plain words (whether it can be removed shows on
        // the right); never the package format
        QString kind = a.id.startsWith("org.ferrix.") ? QObject::tr("Ferrix app")
                     : ferrixApp ? QObject::tr("App")
                     : a.mine ? QObject::tr("App · just for you")
                     : (pkg.isEmpty() ? QObject::tr("Added by you") : QObject::tr("App · for everyone"));
        const qint64 bytes = a.fileSize >= 0 ? a.fileSize : sizeOf.value(pkg, -1);
        const QString size = bytes >= 0 ? ferrix::humanSize(bytes) : QString();
        out << QVariantMap{{"id", a.id}, {"name", a.name}, {"comment", a.comment}, {"kind", kind}, {"builtIn", ferrixApp},
                           {"size", size}, {"bytes", bytes}, {"icon", a.icon}, {"path", a.path}, {"package", pkg}};
    }
    std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        if (x.value("builtIn") != y.value("builtIn")) return x.value("builtIn").toBool();
        return x.value("name").toString().localeAwareCompare(y.value("name").toString()) < 0;
    });
    return out;
}

// ---- everything installed, wherever it lives ------------------------------------------
QByteArray runOut(const QString &program, const QStringList &args, int ms = 30000)
{
    QProcess p;
    p.start(program, args);
    if (!p.waitForStarted(5000)) return {};
    if (!p.waitForFinished(ms)) { p.kill(); p.waitForFinished(1000); return {}; }
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0 ? p.readAllStandardOutput() : QByteArray();
}

// flatpak's sizes as it prints them: "412.3 MB", "1,2 GB", "980 kB"
qint64 flatpakSize(const QString &text)
{
    // (GLib puts a no-break space between the number and the unit)
    QString t = text;
    t.replace(QChar(0x00A0), u' ').replace(QChar(0x202F), u' ');
    const QStringList p = t.trimmed().split(' ', Qt::SkipEmptyParts);
    if (p.size() < 2) return 0;
    const double v = QString(p.at(0)).replace(',', '.').toDouble();
    const QString u = p.at(1).toLower();
    const double m = u.startsWith("kb") ? 1e3 : u.startsWith("mb") ? 1e6 : u.startsWith("gb") ? 1e9 : u.startsWith("tb") ? 1e12 : 1;
    return qint64(v * m);
}

// A store app's publisher and licence, from its own AppStream file
QPair<QString, bool> storeFacts(const QString &root, const QString &id)
{
    for (const QString &name : {id + ".metainfo.xml", id + ".appdata.xml"}) {
        QFile f(root + "/app/" + id + "/current/active/files/share/metainfo/" + name);
        if (!f.exists()) f.setFileName(root + "/app/" + id + "/current/active/files/share/appdata/" + name);
        if (!f.open(QIODevice::ReadOnly) || f.size() > 1024 * 1024) continue;
        const QString xml = QString::fromUtf8(f.readAll());
        static const QRegularExpression dev1("<developer[^>]*>\\s*<name>([^<]+)</name>"), dev2("<developer_name>([^<]+)</developer_name>"),
            lic("<project_license>([^<]+)</project_license>");
        QString developer = dev1.match(xml).captured(1).trimmed();
        if (developer.isEmpty()) developer = dev2.match(xml).captured(1).trimmed();
        return {developer, lic.match(xml).captured(1).contains("LicenseRef-proprietary")};
    }
    return {{}, false};
}

QString personName()
{
    const passwd *pw = getpwuid(getuid());
    if (!pw) return {};
    const QString gecos = QString::fromUtf8(pw->pw_gecos).section(',', 0, 0).trimmed();
    return (gecos.isEmpty() ? QString::fromUtf8(pw->pw_name) : gecos).section(' ', 0, 0);
}

QVariantMap row(const QString &home, const QString &name, const QString &sub, qint64 bytes)
{
    return {{"key", home + ':' + name}, {"home", home}, {"name", name}, {"sub", sub}, {"bytes", double(qMax<qint64>(0, bytes))},
            {"appId", QString()}, {"icon", QString()}, {"badge", QString()}, {"hue", QString()}, {"label", QString()},
            {"part", false}, {"why", QString()}, {"action", "none"}, {"removeId", QString()}};
}

// The apps from Linux boxes that are in Applications, as Lockers and the
// Installer put them there (src/lockers: ferrix-box-BOX-APP.desktop, X-Ferrix-Box*)
struct BoxApp { QString id, name, comment, icon, box, system, letter, hue; };
QList<BoxApp> boxApps()
{
    QList<BoxApp> out;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/applications";
    for (const QFileInfo &fi : QDir(dir).entryInfoList({"ferrix-box-*.desktop"}, QDir::Files, QDir::Name)) {
        const auto kv = readEntry(fi.filePath());
        const QString box = kv.value("X-Ferrix-Box");
        if (box.isEmpty() || kv.value("NoDisplay") == "true" || kv.value("Hidden") == "true") continue;
        QString name = localized(kv, "Name");
        if (name.isEmpty()) name = kv.value("X-Ferrix-Box-App");
        out << BoxApp{fi.completeBaseName(), name, localized(kv, "Comment"), kv.value("Icon"), box,
                      kv.value("X-Ferrix-Box-System"), kv.value("X-Ferrix-Box-Letter").left(1), kv.value("X-Ferrix-Box-Hue")};
    }
    return out;
}

// A box as Podman knows it. Asking starts nothing; the sizes are the ones
// Podman measures on the disk, the Linux it was made from included (image)
struct BoxFacts { QString system, apps, image, home; qint64 bytes = 0, imageBytes = 0; QDateTime made; QStringList folders; };
QMap<QString, BoxFacts> boxFacts(bool *known)
{
    QMap<QString, BoxFacts> out;
    *known = false;
    if (QStandardPaths::findExecutable("podman").isEmpty()) return out;
    const QStringList ask{"ps", "--all", "--no-trunc", "--filter", "label=org.ferrix.box=1", "--format", "json"};
    QByteArray said = runOut("podman", ask + QStringList{"--size"}, 60000);
    if (said.isEmpty()) said = runOut("podman", ask);   // (a size can't be had while a box is being made or removed)
    const QJsonDocument doc = QJsonDocument::fromJson(said);
    *known = doc.isArray() || said.trimmed() == "null";
    const QString person = QDir::homePath();
    for (const auto &v : doc.array()) {
        const QJsonObject c = v.toObject(), labels = c.value("Labels").toObject(), size = c.value("Size").toObject();
        const QString name = c.value("Names").toArray().first().toString();
        if (name.isEmpty()) continue;
        BoxFacts b;
        b.system = labels.value("org.ferrix.box.system").toString();
        b.apps = labels.value("org.ferrix.box.apps").toString();
        b.home = labels.value("org.ferrix.box.home").toString();
        b.image = c.value("ImageID").toString();
        b.bytes = qMax<qint64>(0, size.value("rootFsSize").toInteger());
        b.imageBytes = qMax<qint64>(0, b.bytes - size.value("rwSize").toInteger());
        if (const qint64 made = c.value("Created").toInteger(); made > 0) b.made = QDateTime::fromSecsSinceEpoch(made);
        // The person's folders it sees (the rest are its own home, its windows, its sound and Ferrix's fonts)
        for (const auto &m : c.value("Mounts").toArray()) {
            const QString to = m.toString();
            if (to.startsWith(person + '/') || to.startsWith("/media/") || to.startsWith("/mnt/") || to.startsWith("/run/media/")) b.folders << QFileInfo(to).fileName();
        }
        b.folders.sort(Qt::CaseInsensitive);
        out.insert(name, b);
    }
    return out;
}

QVariantMap collectInstalled(const QVariantList &apps)
{
    QVariantList items;
    QVariantMap boxes;
    const QString who = personName();
    // Ferrix Store (system-wide, for everyone) and the person's own Flatpak
    // installs (flatpak --user: "Just for you", theirs to remove, no password)
    qint64 storeBytes = 0, userBytes = 0;
    int storeApps = 0, userApps = 0;
    for (const QString &scope : {QStringLiteral("--system"), QStringLiteral("--user")}) {
        if (QStandardPaths::findExecutable("flatpak").isEmpty()) break;
        const bool system = scope == "--system";
        const QString home = system ? QStringLiteral("store") : QStringLiteral("user");
        const QString root = system ? QStringLiteral("/var/lib/flatpak") : QDir::homePath() + "/.local/share/flatpak";
        for (const QString &l : QString::fromUtf8(runOut("flatpak", {"list", scope, "--app", "--columns=application,name,version,size,origin"})).split('\n', Qt::SkipEmptyParts)) {
            const QStringList f = l.split('\t');
            if (f.size() < 5) continue;
            const auto [developer, proprietary] = storeFacts(root, f.at(0));
            const bool community = f.at(4).contains("community");
            // The person's own come from whatever remote they added: no "checked" there
            const QString maker = developer.isEmpty() ? f.at(0) : developer;
            QVariantMap r = row(home, f.at(1),
                                system ? maker + " · " + (community ? QObject::tr("Community") : QObject::tr("checked"))
                                       : QObject::tr("%1 · installed by %2 · from %3").arg(maker, who.isEmpty() ? QObject::tr("you") : who, f.at(4)),
                                flatpakSize(f.at(3)));
            r.insert("appId", f.at(0));
            r.insert("icon", f.at(0));
            r.insert("label", proprietary ? QObject::tr("Proprietary") : community ? QObject::tr("Community") : QString());
            r.insert("action", "remove");
            r.insert("removeId", f.at(0));
            r.insert("diary", "flatpak:" + f.at(0));   // its page in Security Center › Diary
            r.insert("version", f.at(2));
            (system ? storeBytes : userBytes) += flatpakSize(f.at(3));
            ++(system ? storeApps : userApps);
            items << r;
        }
        qint64 runtimes = 0;
        for (const QString &l : QString::fromUtf8(runOut("flatpak", {"list", scope, "--runtime", "--columns=application,size"})).split('\n', Qt::SkipEmptyParts))
            runtimes += flatpakSize(l.section('\t', 1));
        if (runtimes > 0) {
            QVariantMap r = row(home, system ? QObject::tr("Shared runtimes") : QObject::tr("Your shared runtimes"),
                                system ? QObject::tr("Used by the store’s apps") : QObject::tr("Used by your own apps"), runtimes);
            r.insert("part", true);
            r.insert("why", QObject::tr("Go with the last app"));
            items << r;
            (system ? storeBytes : userBytes) += runtimes;
        }
    }
    // The Installer's boxes
    QMap<QString, QPair<qint64, int>> boxTotals;
    QSet<QString> listed;   // the apps of theirs that have a row, by entry
    const QJsonObject list = QJsonDocument::fromJson(runOut("/usr/libexec/ferrix/ferrix-apps-box", {"list"}, 120000)).object();
    for (const auto &v : list.value("boxes").toArray()) {
        const QJsonObject b = v.toObject();
        const QString home = b.value("system").toString();
        int count = 0;
        QStringList repos;
        for (const auto &av : b.value("apps").toArray()) {
            const QJsonObject a = av.toObject();
            const QString kind = a.value("kind").toString();
            const QString repo = a.value("repo").toString();
            if (!repo.isEmpty() && !repos.contains(repo)) repos << repo;
            QString sub = kind == "deb" ? (repo.isEmpty() ? QObject::tr("From a .deb · updates with the box") : QObject::tr("From a .deb · its repository: %1").arg(repo))
                        : kind == "rpm" ? (repo.isEmpty() ? QObject::tr("From an .rpm · updates with the box") : QObject::tr("From an .rpm · its repository: %1").arg(repo))
                        : kind == "appimage" ? QObject::tr("Single-file app, kept in Apps")
                        : QObject::tr("Added in Lockers");
            const QJsonArray entries = a.value("apps").toArray();
            for (const auto &e : entries) listed << e.toObject().value("id").toString();
            const QString id = entries.isEmpty() ? QString() : entries.first().toObject().value("id").toString();
            QString name = a.value("name").toString();
            if (name.isEmpty()) name = a.value("package").toString();
            QVariantMap r = row(home, name, sub, qint64(a.value("bytes").toDouble()));
            r.insert("key", home + ':' + (id.isEmpty() ? name : id));
            r.insert("appId", id);
            r.insert("icon", a.value("icon").toString());
            r.insert("badge", b.value("letter").toString());
            r.insert("hue", b.value("hue").toString());
            r.insert("version", a.value("version").toString());
            if (!id.isEmpty()) { r.insert("action", "remove"); r.insert("removeId", id); r.insert("diary", "box:" + b.value("name").toString() + ':' + id); }
            else if (!a.value("package").toString().isEmpty()) {
                // No window of its own (its commands are in Ferrix Terminal): removed here, not by the shell
                r.insert("action", "removePackage");
                r.insert("removeId", "pkg:" + b.value("name").toString() + ':' + a.value("package").toString());
                QStringList cmds;
                for (const auto &c : a.value("commands").toArray()) cmds << c.toString();
                if (!cmds.isEmpty()) r.insert("sub", QObject::tr("%1 · in Ferrix Terminal: %2").arg(sub, cmds.join(", ")));
            } else r.insert("why", QObject::tr("No app of its own"));
            items << r;
            ++count;
        }
        if (b.value("exists").toBool()) {
            QVariantMap r = row(home, QObject::tr("%1 in the box").arg(b.value("os").toString()), QObject::tr("Shared by the box’s apps"),
                                qint64(b.value("baseBytes").toDouble()));
            r.insert("part", true);
            // (the last of the Installer's; with none of those left, the box stays until it's removed in Lockers)
            r.insert("why", count > 0 ? QObject::tr("Goes with the last app") : QObject::tr("Goes with the box"));
            r.insert("hue", b.value("hue").toString());
            items << r;
        }
        boxTotals[home] = {qint64(b.value("bytes").toDouble()), count};
        const QDateTime made = QDateTime::fromString(b.value("made").toString().left(19), Qt::ISODate);
        const QDateTime updated = QDateTime::fromString(b.value("lastUpdate").toString().left(19), Qt::ISODate);
        QStringList folders;
        for (const auto &fv : b.value("folders").toArray()) folders << fv.toString();
        boxes.insert(home, QVariantMap{{"title", b.value("title").toString()}, {"os", b.value("os").toString()}, {"letter", b.value("letter").toString()},
                                       {"hue", b.value("hue").toString()}, {"made", made.isValid() ? QLocale().toString(made.date(), "d MMM") : QString()},
                                       {"updated", updated.isValid() ? QObject::tr("last at %1: %2 packages").arg(QLocale().toString(updated.time(), "HH:mm")).arg(b.value("lastCount").toInt())
                                                                     : QObject::tr("not yet")},
                                       {"repos", repos}, {"folders", folders}, {"home", b.value("home").toString()}, {"mic", b.value("mic").toBool(true)},
                                       {"name", b.value("name").toString()}, {"exists", b.value("exists").toBool()}, {"who", who}});
    }
    // The person's own boxes, made in Lockers: each a home of its own, with its
    // apps that are in Applications. No box is started for this, so an app's
    // size isn't known: the box's is, as a whole
    QVariantList ownHomes;
    {
        const QHash<QString, QString> installers{{"debian-apps", "debian"}, {"fedora-apps", "fedora"}};
        bool known = false;
        QMap<QString, BoxFacts> facts = boxFacts(&known);
        QMap<QString, QList<BoxApp>> appsOf;
        for (const BoxApp &a : boxApps()) appsOf[a.box] << a;
        auto add = [&items](const QString &home, const BoxApp &a, const QString &sub) {
            QVariantMap r = row(home, a.name, sub, 0);
            r.insert("key", home + ':' + a.id);
            r.insert("appId", a.id);
            r.insert("icon", a.icon);
            r.insert("badge", a.letter);
            r.insert("hue", a.hue);
            r.insert("action", "remove");
            r.insert("removeId", a.id);
            r.insert("diary", "box:" + a.box + ':' + a.id);
            items << r;
        };
        QSet<QString> counted;   // the images that are in a box's size already
        for (auto it = installers.begin(); it != installers.end(); ++it) {
            // An app Lockers added to one of the Installer's boxes isn't in its record
            for (const BoxApp &a : appsOf.take(it.key())) {
                if (listed.contains(a.id)) continue;
                add(it.value(), a, QObject::tr("Added in Lockers"));
                ++boxTotals[it.value()].second;
            }
            if (facts.contains(it.key())) counted << facts.take(it.key()).image;
        }
        QStringList names = facts.keys();
        for (const QString &n : appsOf.keys()) if (!names.contains(n)) names << n;
        std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) { return a.localeAwareCompare(b) < 0; });
        for (const QString &name : std::as_const(names)) {
            const BoxFacts b = facts.value(name);
            if (!b.apps.isEmpty()) continue;
            const QList<BoxApp> its = appsOf.value(name);
            const bool gone = known && !facts.contains(name);
            QString system = b.system, letter, hue;
            if (!its.isEmpty()) {
                letter = its.first().letter;
                hue = its.first().hue;
                if (system.isEmpty()) system = its.first().system;
            } else {
                // Lockers' own note of it (src/lockers/boxanswers.h)
                QFile f(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/ferrix/lockers/commands/" + name + ".json");
                if (f.open(QIODevice::ReadOnly) && f.size() < 32 * 1024 * 1024) {
                    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
                    letter = o.value("letter").toString().left(1);
                    hue = o.value("hue").toString();
                }
            }
            if (system.isEmpty()) system = QObject::tr("Linux box");
            if (letter.isEmpty()) letter = system.left(1).toUpper();
            if (hue.isEmpty()) hue = "#64748B";
            const QString home = "box:" + name;
            for (const BoxApp &a : its) add(home, a, a.comment.isEmpty() ? QObject::tr("Added in Lockers") : a.comment);
            if (b.bytes > 0) {
                QVariantMap r = row(home, QObject::tr("%1 with its apps").arg(system), QObject::tr("The whole box, measured together"), b.bytes);
                r.insert("part", true);
                r.insert("why", QObject::tr("Goes with the box"));
                r.insert("hue", hue);
                items << r;
            }
            // Two boxes made from the same Linux share it on the disk: the ring counts it once
            const qint64 shared = !b.image.isEmpty() && counted.contains(b.image) ? b.imageBytes : 0;
            counted << b.image;
            const int count = int(its.size());
            ownHomes << QVariantMap{{"key", home}, {"name", name}, {"own", true},
                                    {"where", gone ? QObject::tr("The box is gone, so its apps can’t open") : QObject::tr("%1 · in Lockers").arg(system)},
                                    {"bytes", double(b.bytes)}, {"ring", double(b.bytes - shared)}, {"count", count},
                                    {"countText", count == 0 ? QObject::tr("No apps yet") : count == 1 ? QObject::tr("1 app") : QObject::tr("%1 apps").arg(count)},
                                    {"hue", hue}, {"letter", letter}};
            QString place = b.home;
            if (place.startsWith(QDir::homePath() + '/')) place = place.mid(QDir::homePath().size() + 1);
            boxes.insert(home, QVariantMap{{"own", true}, {"title", name}, {"name", name}, {"os", system}, {"letter", letter}, {"hue", hue}, {"who", who},
                                           {"made", b.made.isValid() ? QLocale().toString(b.made.date(), "d MMM") : QString()},
                                           {"folders", b.folders}, {"home", place}, {"exists", !gone}, {"known", known && !gone}});
        }
    }
    // Add-ons (Stage C: ferrix-updated's list, or this boot's file)
    qint64 addonBytes = 0;
    int addonCount = 0;
    QByteArray addons;
    {
        QDBusMessage m = QDBusMessage::createMethodCall("org.ferrix.Updates", "/org/ferrix/Updates", "org.ferrix.Updates1", "Addons");
        const QDBusMessage reply = QDBusConnection::systemBus().call(m, QDBus::Block, 4000);
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) addons = reply.arguments().first().toString().toUtf8();
        if (addons.isEmpty()) {
            QFile f("/run/ferrix/addons.json");
            if (f.open(QIODevice::ReadOnly) && f.size() < 1024 * 1024) addons = f.readAll();
        }
    }
    for (const auto &v : QJsonDocument::fromJson(addons).array()) {
        const QJsonObject a = v.toObject();
        const QString state = a.value("state").toString();
        if (!a.value("installed").toBool() && state != "removing") continue;
        // The copy in use is the running version's ("current"), not the newest
        // one kept: after going back, or with an update downloaded, the newest
        // is for another version (0.9.2's showed while 0.9.1 ran, e2e 4 Dec)
        const QString running = a.value("current").toString();
        const bool forRunning = !running.isEmpty() && (a.value("forCurrent").toBool() || a.value("versions").toArray().contains(running));
        const QString sub = state == "ready" ? QObject::tr("Comes in at the next restart")
                          : state == "waiting" ? QObject::tr("Waiting for the next Ferrix version")
                          : state == "bad" ? (a.value("reason").toString().isEmpty() ? QObject::tr("Didn’t load") : a.value("reason").toString())
                          : state == "removing" ? QObject::tr("Goes at the next restart")
                          : forRunning ? QObject::tr("Signed add-on for Ferrix %1").arg(running) : QObject::tr("Signed add-on");
        QString title = a.value("title").toString(a.value("name").toString());
        if (!a.value("driver").toString().isEmpty()) title += ' ' + a.value("driver").toString();
        QVariantMap r = row("addon", title, sub, qint64(a.value("size").toDouble()));
        r.insert("icon", a.value("icon").toString("drivers"));
        r.insert("fx", a.value("icon").toString("drivers"));
        // A driver is looked after on the Drivers page; any other add-on
        // (QEMU for Lockers' virtual machines) is removed from here
        if (a.value("kind").toString() != QLatin1String("other")) {
            r.insert("action", "drivers");
        } else if (state != "removing") {
            r.insert("action", "removeAddon");
            r.insert("removeId", a.value("name").toString());
        }
        r.insert("label", a.value("nonfree").toBool() ? QObject::tr("Non-free") : QString());
        items << r;
        addonBytes += qint64(a.value("size").toDouble());
        ++addonCount;
    }
    // Ferrix's own apps and any others the system has
    int ferrixCount = 0;
    for (const QVariant &v : apps) {
        const QVariantMap a = v.toMap();
        const QString id = a.value("id").toString(), path = a.value("path").toString();
        // (Windows apps have a home of their own: WindowsApps, below)
        if (id.startsWith("ferrix-box-") || id.startsWith("ferrix-windows-") || path.contains("/flatpak/exports/")) continue;
        QVariantMap r = row("ferrix", a.value("name").toString(), a.value("builtIn").toBool() ? QObject::tr("Part of Ferrix") : a.value("kind").toString(),
                            qint64(qMax(0.0, a.value("bytes").toDouble())));
        r.insert("appId", id);
        r.insert("icon", a.value("icon"));
        if (a.value("builtIn").toBool()) r.insert("why", QObject::tr("Part of Ferrix"));
        else { r.insert("action", "remove"); r.insert("removeId", id); }
        items << r;
        ++ferrixCount;
    }
    auto countText = [](int n, const char *one, const char *many) { return n == 1 ? QObject::tr(one) : QObject::tr(many).arg(n); };
    auto here = [&boxes, &boxTotals](const QString &key) { return boxes.contains(key) || boxTotals.value(key).second > 0; };
    const QString yours = who.isEmpty() ? QObject::tr("Yours") : QObject::tr("%1’s").arg(who);
    QVariantList homes{
        QVariantMap{{"key", "store"}, {"name", QObject::tr("Ferrix Store")}, {"where", QObject::tr("For everyone · /var/lib/flatpak")},
                    {"bytes", double(storeBytes)}, {"count", storeApps}, {"countText", countText(storeApps, "1 app", "%1 apps")}, {"hue", "#6366F1"}, {"fx", "software"}},
        QVariantMap{{"key", "debian"}, {"name", QObject::tr("Debian apps box")},
                    {"where", here("debian") ? QObject::tr("%1, in Lockers · updates itself").arg(yours) : QObject::tr("Made with your first .deb")},
                    {"bytes", double(boxTotals.value("debian").first)}, {"count", boxTotals.value("debian").second},
                    {"countText", here("debian") ? countText(boxTotals.value("debian").second, "1 app", "%1 apps") : QObject::tr("Not yet")},
                    {"hue", "#BE123C"}, {"letter", "D"}},
        QVariantMap{{"key", "fedora"}, {"name", QObject::tr("Fedora box")},
                    {"where", here("fedora") ? QObject::tr("%1, in Lockers · updates itself").arg(yours) : QObject::tr("Made with your first .rpm")},
                    {"bytes", double(boxTotals.value("fedora").first)}, {"count", boxTotals.value("fedora").second},
                    {"countText", here("fedora") ? countText(boxTotals.value("fedora").second, "1 app", "%1 apps") : QObject::tr("Not yet")},
                    {"hue", "#2563EB"}, {"letter", "F"}}};
    homes += ownHomes;
    homes += QVariantList{
        QVariantMap{{"key", "user"}, {"name", QObject::tr("Just for you")}, {"where", QObject::tr("%1, installed with flatpak --user").arg(yours)},
                    {"bytes", double(userBytes)}, {"count", userApps}, {"countText", countText(userApps, "1 app", "%1 apps")}, {"hue", "#0D9488"},
                    {"letter", who.isEmpty() ? QStringLiteral("Y") : who.left(1).toUpper()}},
        QVariantMap{{"key", "addon"}, {"name", QObject::tr("Add-ons")}, {"where", QObject::tr("In the system, for everyone")},
                    {"bytes", double(addonBytes)}, {"count", addonCount}, {"countText", addonCount ? countText(addonCount, "1 add-on", "%1 add-ons") : QObject::tr("None")},
                    {"hue", "#EA580C"}, {"fx", "drivers"}},
        QVariantMap{{"key", "ferrix"}, {"name", QObject::tr("Came with Ferrix")}, {"where", QObject::tr("The sealed system, for everyone")},
                    {"bytes", 0.0}, {"count", ferrixCount}, {"countText", countText(ferrixCount, "1 app", "%1 apps")}, {"hue", "#475569"}, {"fx", "controlpanel"}}};
    return {{"homes", homes}, {"items", items}, {"boxes", boxes}};
}
}

SoftwareCatalog::SoftwareCatalog(QObject *parent) : QObject(parent)
{
    // The list follows installs and removals (the shell's dialog, the
    // Installer, Ferrix Store), a moment after they settle, and boxes made or
    // removed in Lockers (Podman's folder changes then, not when one starts or
    // stops, nor when it's asked for the list)
    auto *watcher = new QFileSystemWatcher(this);
    auto *again = new QTimer(this);
    again->setSingleShot(true);
    again->setInterval(1500);
    connect(again, &QTimer::timeout, this, &SoftwareCatalog::refresh);
    for (const QString &d : {QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/applications",
                             QStringLiteral("/var/lib/flatpak/exports/share/applications"), QStringLiteral("/run/ferrix"),
                             QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/containers/storage/overlay-containers"})
        if (QFileInfo(d).isDir()) watcher->addPath(d);
    connect(watcher, &QFileSystemWatcher::directoryChanged, again, qOverload<>(&QTimer::start));
    refresh();
}

void SoftwareCatalog::refresh()
{
    loadDefaults();
    loadStartup();
    auto *w = new QFutureWatcher<QVariantList>(this);
    connect(w, &QFutureWatcher<QVariantList>::finished, this, [this, w] {
        m_apps = w->result();
        m_ready = true;
        w->deleteLater();
        emit appsChanged();
        refreshInstalled();
    });
    w->setFuture(QtConcurrent::run(collectApps));
}

void SoftwareCatalog::refreshInstalled()
{
    if (m_collecting) { m_again = true; return; }
    m_collecting = true;
    auto *w = new QFutureWatcher<QVariantMap>(this);
    connect(w, &QFutureWatcher<QVariantMap>::finished, this, [this, w] {
        const QVariantMap r = w->result();
        w->deleteLater();
        m_homes = r.value("homes").toList();
        m_installed = r.value("items").toList();
        m_boxes = r.value("boxes").toMap();
        m_installedReady = true;
        m_collecting = false;
        emit installedChanged();
        if (m_again) { m_again = false; refreshInstalled(); }
    });
    // A file of made-up software, for pictures (FERRIX_SOFTWARE_SAMPLE)
    if (const QString sample = qEnvironmentVariable("FERRIX_SOFTWARE_SAMPLE"); !sample.isEmpty()) {
        w->setFuture(QtConcurrent::run([sample] {
            QFile f(sample);
            if (!f.open(QIODevice::ReadOnly)) return QVariantMap();
            return QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
        }));
        return;
    }
    w->setFuture(QtConcurrent::run(collectInstalled, m_apps));
}

void SoftwareCatalog::removePackage(const QString &removeId)
{
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code) {
        QString why;
        for (const QByteArray &l : p->readAllStandardOutput().split('\n')) {
            const QJsonObject o = QJsonDocument::fromJson(l).object();
            if (o.contains("error")) why = o.value("error").toString();
        }
        p->deleteLater();
        emit removed(code == 0, code == 0 ? QString() : (why.isEmpty() ? tr("Nothing was removed.") : why));
        refreshInstalled();
    });
    p->start("/usr/libexec/ferrix/ferrix-apps-box", {"remove", removeId});
}

QString SoftwareCatalog::openStore()
{
    if (ferrix::launchApp("org.ferrix.Store")) return {};
    return tr("Ferrix Store isn't on this computer yet.");
}

QString SoftwareCatalog::openInLockers(const QString &box)
{
    if (ferrix::launchApp("org.ferrix.Lockers", box.isEmpty() ? QStringList() : QStringList{box})) return {};
    return tr("Lockers isn't on this computer.");
}

void SoftwareCatalog::loadDefaults()
{
    m_defaults.clear();
    for (const Category &c : categories()) {
        QSet<QString> ids;
        QStringList options;
        for (const QString &t : c.types)
            for (const QString &id : ferrix::appsForType(t))
                if (!ids.contains(id)) { ids.insert(id); options << id; }
        QVariantList opts;
        for (const QString &id : options) opts << QVariantMap{{"value", id}, {"label", ferrix::appName(id)}, {"icon", iconOf(id)}};
        const QString current = ferrix::defaultAppForTypes(c.types);
        m_defaults << QVariantMap{{"id", c.id}, {"label", QCoreApplication::translate("Software", c.label)},
                                  {"current", current}, {"currentIcon", current.isEmpty() ? QString() : iconOf(current)}, {"options", opts}};
    }
    emit defaultsChanged();
}

QString SoftwareCatalog::setDefault(const QString &categoryId, const QString &appId)
{
    const Category *cat = nullptr;
    for (const Category &c : categories()) if (categoryId == c.id) cat = &c;
    if (!cat || !ferrix::appsForType(cat->types.first()).contains(appId)) {
        bool any = false;
        if (cat) for (const QString &t : cat->types) any = any || ferrix::appsForType(t).contains(appId);
        if (!any) return tr("That app can't open these.");
    }
    // Rewrite [Default Applications] in ~/.config/mimeapps.list, keeping
    // everything else in the file as it was.
    QStringList lines;
    {
        QFile f(userMimeapps());
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) lines = QString::fromUtf8(f.readAll()).split('\n');
    }
    while (!lines.isEmpty() && lines.last().isEmpty()) lines.removeLast();
    int section = lines.indexOf("[Default Applications]");
    if (section < 0) { if (!lines.isEmpty()) lines << ""; lines << "[Default Applications]"; section = lines.size() - 1; }
    int end = section + 1;
    while (end < lines.size() && !lines.at(end).startsWith('[')) ++end;
    for (const QString &type : cat->types) {
        const QString line = type + "=" + appId + ".desktop;";
        bool replaced = false;
        for (int i = section + 1; i < end; ++i)
            if (lines.at(i).startsWith(type + "=")) { lines[i] = line; replaced = true; }
        if (!replaced) { lines.insert(end, line); ++end; }
    }
    QDir().mkpath(QFileInfo(userMimeapps()).path());
    QSaveFile f(userMimeapps());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return tr("Couldn't save the change.");
    f.write((lines.join('\n') + "\n").toUtf8());
    if (!f.commit()) return tr("Couldn't save the change.");
    loadDefaults();
    return {};
}

void SoftwareCatalog::loadStartup()
{
    m_startup.clear();
    QStringList dirs{userAutostart()};
    for (const QString &d : QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation))
        if (!dirs.contains(d + "/autostart")) dirs << d + "/autostart";
    QSet<QString> seen;
    for (int i = 0; i < dirs.size(); ++i) {
        for (const QFileInfo &fi : QDir(dirs.at(i)).entryInfoList({"*.desktop"}, QDir::Files, QDir::Name)) {
            if (seen.contains(fi.fileName())) continue;
            seen.insert(fi.fileName());
            if (fi.fileName() == "xdg-user-dirs.desktop") continue;   // part of the session
            const auto kv = readEntry(fi.filePath());
            if (kv.contains("OnlyShowIn") && !kv.value("OnlyShowIn").split(';', Qt::SkipEmptyParts).contains("Ferrix")) continue;
            if (kv.value("NotShowIn").split(';', Qt::SkipEmptyParts).contains("Ferrix")) continue;
            const bool system = QFileInfo::exists(dirs.value(1) + "/" + fi.fileName()) || i > 0;
            const bool on = kv.value("Hidden") != "true" && kv.value("X-GNOME-Autostart-enabled") != "false";
            QString name = localized(kv, "Name");
            if (name.isEmpty()) name = fi.completeBaseName();
            m_startup << QVariantMap{{"file", fi.fileName()}, {"name", name}, {"comment", localized(kv, "Comment")},
                                     {"on", on}, {"system", system}, {"icon", kv.value("Icon")}};
        }
    }
    emit startupChanged();
}

QString SoftwareCatalog::setStartup(const QString &file, bool on)
{
    if (file.contains('/') || !file.endsWith(".desktop")) return tr("That isn't a startup entry.");
    const QString mine = userAutostart() + "/" + file;
    QString source = mine;
    if (!QFileInfo::exists(mine)) {
        for (const QString &d : QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation))
            if (QFileInfo::exists(d + "/autostart/" + file)) { source = d + "/autostart/" + file; break; }
    }
    QStringList lines;
    {
        QFile f(source);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return tr("Couldn't read the startup entry.");
        lines = QString::fromUtf8(f.readAll()).split('\n');
    }
    // Hidden=true turns it off (a copy in your folder shadows the system's)
    int entry = lines.indexOf("[Desktop Entry]");
    if (entry < 0) return tr("Couldn't read the startup entry.");
    int end = entry + 1;
    while (end < lines.size() && !lines.at(end).startsWith('[')) ++end;
    for (int i = end - 1; i > entry; --i)
        if (lines.at(i).startsWith("Hidden=") || lines.at(i).startsWith("X-GNOME-Autostart-enabled=")) { lines.removeAt(i); --end; }
    if (!on) lines.insert(entry + 1, "Hidden=true");
    QDir().mkpath(userAutostart());
    QSaveFile f(mine);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return tr("Couldn't save the change.");
    f.write(lines.join('\n').toUtf8());
    if (!f.commit()) return tr("Couldn't save the change.");
    loadStartup();
    return {};
}

QVariantList SoftwareCatalog::startupCandidates() const
{
    QSet<QString> listed;
    for (const QVariant &v : m_startup) listed << v.toMap().value("file").toString();
    QVariantList out;
    for (const QVariant &v : m_apps) {
        const QVariantMap a = v.toMap();
        if (listed.contains(a.value("id").toString() + ".desktop")) continue;
        out << QVariantMap{{"value", a.value("id")}, {"label", a.value("name")}};
    }
    return out;
}

QString SoftwareCatalog::addStartup(const QString &appId)
{
    QString source;
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation))
        if (QFileInfo::exists(dir + "/" + appId + ".desktop")) { source = dir + "/" + appId + ".desktop"; break; }
    if (source.isEmpty() || appId.contains('/')) return tr("That app isn't installed.");
    QDir().mkpath(userAutostart());
    const QString target = userAutostart() + "/" + appId + ".desktop";
    QFile::remove(target);
    if (!QFile::copy(source, target)) return tr("Couldn't add it.");
    QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    loadStartup();
    return {};
}

QString SoftwareCatalog::removeStartup(const QString &file)
{
    if (file.contains('/') || !file.endsWith(".desktop")) return tr("That isn't a startup entry.");
    QFile::remove(userAutostart() + "/" + file);
    loadStartup();
    return {};
}

// ---- Windows apps ----------------------------------------------------------------------
namespace
{
const char *kWindows = "/usr/bin/ferrix-windows";

bool validWindowsId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9-]{1,40}$"));
    return re.match(id).hasMatch();
}

// WIN: the person's Windows apps (src/windows/CONTRACT.md)
QString windowsRoot() { return QDir::homePath() + QStringLiteral("/.local/share/ferrix/windows"); }

// A command's last {"error": …}, in its own words
QString errorIn(const QByteArray &out)
{
    QString why;
    for (const QByteArray &l : out.split('\n')) {
        const QJsonObject o = QJsonDocument::fromJson(l.trimmed()).object();
        if (o.contains(QLatin1String("error"))) why = o.value(QLatin1String("error")).toString();
    }
    return why;
}

// An icon of the app's own (icons/<n>.png in its folder), or "" when it isn't
// there: the page draws a letter tile then
QString iconIn(const QString &dir, const QString &icon)
{
    if (icon.isEmpty() || icon.contains(QLatin1String(".."))) return {};
    const QString path = icon.startsWith(u'/') ? icon : dir + u'/' + icon;
    return QFileInfo(path).isFile() ? path : QString();
}

// The settings with what the command leaves out filled in
QVariantMap withDefaults(QVariantMap s)
{
    const QVariantMap usual{{"frame", true}, {"scale", "sharp"}, {"graphics", "auto"}, {"windows", "10"}, {"network", true},
                            {"folders", QStringList{"Desktop", "Documents", "Downloads", "Music", "Pictures", "Videos"}}, {"drives", true}};
    for (auto it = usual.cbegin(); it != usual.cend(); ++it)
        if (!s.contains(it.key())) s.insert(it.key(), it.value());
    return s;
}

QVariantMap dressed(QVariantMap a)
{
    const QString id = a.value("id").toString();
    const QString dir = windowsRoot() + QStringLiteral("/apps/") + id;
    a.insert("dir", dir);
    QVariantList programs;
    for (const QVariant &v : a.value("programs").toList()) {
        QVariantMap p = v.toMap();
        p.insert("iconPath", iconIn(dir, p.value("icon").toString()));
        programs << p;
    }
    a.insert("programs", programs);
    a.insert("iconPath", programs.isEmpty() ? QString() : programs.first().toMap().value("iconPath").toString());
    const qint64 size = qint64(a.value("size").toDouble());
    a.insert("sizeText", size > 0 ? ferrix::humanSize(size) : QString());
    const QDateTime made = QDateTime::fromString(a.value("made").toString(), Qt::ISODate);
    QString added;
    if (made.isValid()) {
        const QDate d = made.toLocalTime().date();
        added = QLocale().toString(d, d.year() == QDate::currentDate().year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
    }
    a.insert("addedText", added);
    a.insert("settings", withDefaults(a.value("settings").toMap()));
    return a;
}

QString settingText(const QVariant &value)
{
    if (value.typeId() == QMetaType::Bool) return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    if (value.canConvert<QStringList>() && value.typeId() != QMetaType::QString) return value.toStringList().join(u',');
    return value.toString();
}
}   // namespace

WindowsAppsCatalog::WindowsAppsCatalog(QObject *parent) : QObject(parent)
{
    // Apps come and go with the Installer and the shell's Trash: look again a
    // moment after their entries or their folders change
    auto *watcher = new QFileSystemWatcher(this);
    auto *again = new QTimer(this);
    again->setSingleShot(true);
    again->setInterval(1500);
    connect(again, &QTimer::timeout, this, &WindowsAppsCatalog::refresh);
    for (const QString &d : {QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/applications", windowsRoot() + "/apps"})
        if (QFileInfo(d).isDir()) watcher->addPath(d);
    connect(watcher, &QFileSystemWatcher::directoryChanged, again, qOverload<>(&QTimer::start));
    refresh();
}

void WindowsAppsCatalog::refresh()
{
    // Pictures: the made-up list, read here (the command may not be there)
    if (const QString sample = qEnvironmentVariable("FERRIX_WINDOWS_SAMPLE"); !sample.isEmpty()) {
        if (m_ready) return;   // its changes live in memory
        QFile f(sample);
        listed(f.open(QIODevice::ReadOnly) && f.size() < 4 * 1024 * 1024 ? f.readAll() : QByteArray());
        return;
    }
    if (m_list) { m_listAgain = true; return; }
    m_list = new QProcess(this);
    connect(m_list, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        const QByteArray out = m_list->readAllStandardOutput();
        m_list->deleteLater();
        m_list = nullptr;
        listed(status == QProcess::NormalExit && code == 0 ? out : QByteArray());
        if (m_listAgain) { m_listAgain = false; refresh(); }
    });
    connect(m_list, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        // No command: Windows apps aren't in this copy of Ferrix
        m_list->deleteLater();
        m_list = nullptr;
        listed({});
    });
    m_list->start(QString::fromLatin1(kWindows), {QStringLiteral("list")});
}

void WindowsAppsCatalog::listed(const QByteArray &json)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    m_available = o.value(QLatin1String("runtime")).isString() && !o.value(QLatin1String("runtime")).toString().isEmpty();
    QVariantList apps;
    for (const QJsonValue &v : o.value(QLatin1String("apps")).toArray()) {
        const QVariantMap a = v.toObject().toVariantMap();
        if (validWindowsId(a.value("id").toString())) apps << dressed(a);
    }
    std::sort(apps.begin(), apps.end(), [](const QVariant &x, const QVariant &y) {
        return x.toMap().value("name").toString().localeAwareCompare(y.toMap().value("name").toString()) < 0;
    });
    m_apps = apps;
    m_ready = true;
    emit changed();
}

QVariantMap WindowsAppsCatalog::appById(const QString &id) const
{
    for (const QVariant &v : m_apps)
        if (v.toMap().value("id").toString() == id) return v.toMap();
    return {};
}

void WindowsAppsCatalog::setSetting(const QString &id, const QString &key, const QVariant &value)
{
    static const QStringList keys{"frame", "scale", "graphics", "windows", "network", "folders", "drives"};
    if (!validWindowsId(id) || !keys.contains(key)) return;
    // Shown at once; the command catches up (and a refusal puts it back)
    for (QVariant &v : m_apps) {
        QVariantMap a = v.toMap();
        if (a.value("id").toString() != id) continue;
        QVariantMap s = a.value("settings").toMap();
        s.insert(key, value.typeId() == QMetaType::QVariantList ? QVariant(value.toStringList()) : value);
        a.insert("settings", s);
        v = a;
    }
    emit changed();
    if (!qEnvironmentVariableIsEmpty("FERRIX_WINDOWS_SAMPLE")) return;
    m_jobs.append({QStringLiteral("set"), id, {QStringLiteral("set"), id, key, settingText(value)}});
    runNext();
}

void WindowsAppsCatalog::reset(const QString &id)
{
    if (!validWindowsId(id)) return;
    if (!qEnvironmentVariableIsEmpty("FERRIX_WINDOWS_SAMPLE")) { emit finished(QStringLiteral("reset"), id, true, {}); return; }
    m_jobs.append({QStringLiteral("reset"), id, {QStringLiteral("reset"), id}});
    runNext();
}

void WindowsAppsCatalog::remove(const QString &id)
{
    if (!validWindowsId(id)) return;
    if (!qEnvironmentVariableIsEmpty("FERRIX_WINDOWS_SAMPLE")) {
        for (int i = 0; i < m_apps.size(); ++i)
            if (m_apps.at(i).toMap().value("id").toString() == id) { m_apps.removeAt(i); break; }
        emit changed();
        emit finished(QStringLiteral("remove"), id, true, {});
        return;
    }
    m_jobs.append({QStringLiteral("remove"), id, {QStringLiteral("remove"), id}});
    runNext();
}

// One command at a time: two changes at once would each write app.json from
// what they read before the other
void WindowsAppsCatalog::runNext()
{
    if (m_job || m_jobs.isEmpty()) return;
    const Job job = m_jobs.takeFirst();
    if (job.what != QLatin1String("set")) {
        m_busyId = job.id;
        m_busyWhat = job.what;
        emit changed();
    }
    m_job = new QProcess(this);
    connect(m_job, &QProcess::finished, this, [this, job](int code, QProcess::ExitStatus status) {
        const QByteArray out = m_job->readAllStandardOutput();
        m_job->deleteLater();
        m_job = nullptr;
        const bool ok = status == QProcess::NormalExit && code == 0;
        QString why = ok ? QString() : errorIn(out);
        if (!ok && why.isEmpty())
            why = job.what == QLatin1String("remove") ? tr("Nothing was removed.") : job.what == QLatin1String("reset") ? tr("Nothing was reset.")
                                                                                       : tr("The change wasn't saved.");
        m_busyId.clear();
        m_busyWhat.clear();
        emit finished(job.what, job.id, ok, why);
        // A change that didn't take is shown as it really is; reset and remove change the list
        if (job.what != QLatin1String("set")) emit changed();
        if (!ok || job.what != QLatin1String("set")) refresh();
        runNext();
    });
    connect(m_job, &QProcess::errorOccurred, this, [this, job](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        m_job->deleteLater();
        m_job = nullptr;
        m_busyId.clear();
        m_busyWhat.clear();
        emit finished(job.what, job.id, false, tr("Windows apps aren't included in this copy of Ferrix."));
        refresh();
        runNext();
    });
    m_job->start(QString::fromLatin1(kWindows), job.args);
}

QString WindowsAppsCatalog::open(const QString &id, int program)
{
    const QVariantMap a = appById(id);
    if (a.isEmpty()) return tr("That app isn't here any more.");
    const QVariantList programs = a.value("programs").toList();
    const int n = program >= 0 && program < programs.size() ? programs.at(program).toMap().value("n").toInt() : 0;
    const QString desktop = programs.value(program).toMap().value("desktop").toString();
    if (!desktop.isEmpty() && ferrix::launchApp(desktop)) return {};
    if (ferrix::launchDetached({QString::fromLatin1(kWindows), QStringLiteral("run"), id, QStringLiteral("--program"), QString::number(n)},
                               QStringLiteral("ferrix-windows-%1-%2").arg(id).arg(n)))
        return {};
    return tr("%1 couldn't be opened.").arg(a.value("name").toString());
}

QString WindowsAppsCatalog::showDrive(const QString &id)
{
    if (!validWindowsId(id)) return tr("That app isn't here any more.");
    const QString drive = windowsRoot() + QStringLiteral("/apps/") + id + QStringLiteral("/upper/drive_c");
    if (!QFileInfo(drive).isDir()) return tr("Its C: drive is empty so far: it fills up as the app saves things.");
    if (ferrix::launchApp(QStringLiteral("org.ferrix.Files"), {drive})) return {};
    return ferrix::openDocument(drive);
}
