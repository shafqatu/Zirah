#include "uninstall.h"
#include "chromiumflags.h"

#include "polkitagent.h"
#include "shell.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QtConcurrent/QtConcurrentRun>

#include <grp.h>
#include <pwd.h>
#include <unistd.h>

namespace
{
const char *kHelper = "/usr/libexec/zirah/zirah-software-helper";
const char *kAction = "org.zirah.software.remove";
// Apps in Linux boxes: the Installer's two and the person's own (src/lockers/appsbox.cpp)
const char *kAppsBox = "/usr/libexec/zirah/zirah-apps-box";
// Windows apps (src/windows/CONTRACT.md): the person's own, removed with no password
const char *kWindows = "/usr/bin/zirah-windows";
// Zirah Store's own helper for apps installed for everyone (Stage A's
// interface: polkit org.zirah.store.admin, always the administrator)
const char *kStoreAdmin = "/usr/libexec/zirah-store-admin";
const char *kStoreAction = "org.zirah.store.admin";
Uninstaller *s_instance = nullptr;

QString run(const QString &program, const QStringList &args, int *status = nullptr, int ms = 20000)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.start(program, args);
    if (!p.waitForFinished(ms)) {
        if (status) *status = -1;
        return {};
    }
    if (status) *status = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    return QString::fromUtf8(p.readAllStandardOutput());
}

// "38 MB", "4.2 MB", "500 kB": one decimal only between 1 and 10 of a unit
QString sizeText(qint64 bytes)
{
    const bool decimal = (bytes >= 1'000'000 && bytes < 10'000'000) || (bytes >= 1'000'000'000 && bytes < 10'000'000'000);
    return QLocale().formattedDataSize(bytes, decimal ? 1 : 0, QLocale::DataSizeSIFormat);
}

QSet<QString> basePackages()
{
    QSet<QString> out;
    QFile f("/usr/share/zirah/base-packages");
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return out;
    for (const QString &line : QString::fromUtf8(f.readAll()).split('\n'))
        if (!line.trimmed().isEmpty()) out << line.trimmed().section(':', 0, 0);
    return out;
}

// Who types the password: the person, if they are an administrator, else the first administrator
QString administrator()
{
    const uid_t me = getuid();
    const passwd *pw = getpwuid(me);
    const QString myName = pw ? QString::fromUtf8(pw->pw_name) : QString();
    auto display = [](const passwd *p) {
        const QString gecos = QString::fromUtf8(p->pw_gecos).section(',', 0, 0).trimmed();
        return gecos.isEmpty() ? QString::fromUtf8(p->pw_name) : gecos;
    };
    if (const group *g = getgrnam("sudo")) {
        QStringList members;
        for (char **m = g->gr_mem; m && *m; ++m) members << QString::fromUtf8(*m);
        if (members.contains(myName) || (pw && pw->pw_gid == g->gr_gid)) return display(pw);
        for (const QString &m : members)
            if (const passwd *p = getpwnam(m.toUtf8().constData())) return display(p);
    }
    return {};
}

qint64 folderSize(const QString &path)
{
    qint64 total = 0;
    int count = 0;
    QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::System | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext() && ++count < 200000) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

// "[Desktop Entry]" keys of an app's entry
QHash<QString, QString> desktopEntry(const QString &file)
{
    QHash<QString, QString> kv;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text) || f.size() > 256 * 1024) return kv;
    bool inside = false;
    for (const QString &raw : QString::fromUtf8(f.readAll()).split('\n')) {
        const QString line = raw.trimmed();
        if (line.startsWith('[')) { inside = line == QStringLiteral("[Desktop Entry]"); continue; }
        const int eq = line.indexOf('=');
        if (inside && eq > 0 && !line.startsWith('#')) kv.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
    }
    return kv;
}

// A folder in a box's home that really is there. What runs in the box can make its .config a
// link to the person's own, and then "its settings" would be theirs
bool insideHome(const QString &folder, const QString &home)
{
    const QString at = QFileInfo(folder).canonicalFilePath(), top = QFileInfo(home).canonicalFilePath();
    return !at.isEmpty() && !top.isEmpty() && (at == top || at.startsWith(top + '/'));
}

// The app's own folders in the home folder (or a box's home): settings, data, caches
QStringList dataFolders(const QVariantMap &app, const QString &package, const QString &kind, const QString &homeIn = {},
                        const QStringList &alsoNamed = {})
{
    const QString home = homeIn.isEmpty() ? QDir::homePath() : homeIn;
    QStringList out;
    if (kind == "flatpak") {
        const QString d = home + "/.var/app/" + app.value("id").toString();
        if (QFileInfo(d).isDir()) out << d;
        return out;
    }
    QSet<QString> names;
    auto addName = [&](QString n) {
        n = n.trimmed().toLower();
        static const QSet<QString> generic{"bin", "sbin", "share", "lib", "app", "apps", "data", "config", "cache", "local",
                                           "zirah", "env", "sh", "bash", "zsh", "python3", "python", "java", "flatpak"};
        if (n.size() >= 3 && !generic.contains(n) && !n.contains('/')) names << n;
    };
    addName(package);
    const QString id = app.value("id").toString();
    addName(id);
    addName(id.section('.', -1));
    addName(QFileInfo(app.value("exec").toString()).fileName());
    addName(app.value("wmClass").toString());
    for (const QString &n : alsoNamed) addName(n);
    const QStringList parents{home + "/.config", home + "/.local/share", home + "/.cache", home + "/.local/state", home};
    for (const QString &parent : parents) {
        if (!homeIn.isEmpty() && !insideHome(parent, homeIn)) continue;
        const bool hiddenOnly = parent == home;   // in the home folder itself, only ~/.name
        for (const QFileInfo &fi : QDir(parent).entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
            QString n = fi.fileName();
            if (hiddenOnly) {
                if (!n.startsWith('.')) continue;
                n = n.mid(1);
            }
            if (names.contains(n.toLower())) out << fi.filePath();
        }
    }
    out.removeDuplicates();
    return out;
}

// A Windows app (an entry with X-Zirah-Installed=windows): the whole app goes,
// with every program it has in Applications and its C: drive. The card says
// so: "Remove Notepad++ and its files?", and how many other programs go too.
QVariantMap windowsLookUp(QVariantMap info, const QString &win, const QString &home)
{
    info.insert("kind", "windows");
    info.insert("windowsId", win);
    info.insert("kindText", QObject::tr("Windows app"));
    // Its programs: every entry of the person's with the same app id
    QStringList ids, names;
    const QDir apps(home + "/.local/share/applications");
    for (const QFileInfo &fi : apps.entryInfoList({"zirah-windows-*.desktop"}, QDir::Files, QDir::Name)) {
        const QHash<QString, QString> kv = desktopEntry(fi.filePath());
        if (kv.value("X-Zirah-Installed") != QLatin1String("windows") || kv.value("X-Zirah-Windows") != win) continue;
        ids << fi.completeBaseName();
        names << kv.value("Name");
    }
    if (!ids.contains(info.value("appId").toString())) ids << info.value("appId").toString();
    info.insert("appIds", ids);
    info.insert("programs", qMax(1, int(ids.size())));
    // The app's own name and size (app.json), which can differ from this program's
    QFile f(home + "/.local/share/zirah/windows/apps/" + win + "/app.json");
    if (f.open(QIODevice::ReadOnly) && f.size() < 4 * 1024 * 1024) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        if (!o.value("name").toString().isEmpty()) info.insert("name", o.value("name").toString());
        info.insert("version", o.value("version").toString());
        const qint64 bytes = qint64(o.value("size").toDouble());
        if (bytes > 0) { info.insert("sizeText", sizeText(bytes)); info.insert("freedText", sizeText(bytes)); }
    }
    info.insert("dataFolders", QStringList());   // its settings are on its C: drive, which goes with it
    return info;
}

// Did the Installer put it in its box (src/lockers/appsbox.cpp keeps the record)?
bool installersOwn(const QHash<QString, QString> &entry, const QString &box, const QString &id, const QString &home)
{
    if (!entry.value("X-Zirah-Box-Package").isEmpty() || entry.value("X-Zirah-Installed") == QLatin1String("appimage")) return true;
    QFile f(home + "/.local/share/zirah/boxes/" + box + "/apps.json");
    if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) return false;
    for (const auto &v : QJsonDocument::fromJson(f.readAll()).object().value("apps").toArray())
        for (const auto &e : v.toObject().value("apps").toArray())
            if (e.toObject().value("id").toString() == id) return true;
    return false;
}

// An app in a Linux box the person made in Lockers. Its entry here is only a
// way in, so the box is asked what uninstalling it there takes away (it's
// started for that, when it was off).
QVariantMap ownBoxLookUp(const QVariantMap &app, QVariantMap info, const QHash<QString, QString> &entry, const QString &home)
{
    const QString box = entry.value("X-Zirah-Box"), key = entry.value("X-Zirah-Box-App");
    info.insert("kind", "ownbox");
    info.insert("box", box);
    info.insert("boxSystem", entry.value("X-Zirah-Box-System"));
    info.insert("letter", entry.value("X-Zirah-Box-Letter"));
    info.insert("hue", entry.value("X-Zirah-Box-Hue"));
    info.insert("kindText", QObject::tr("In your box %1").arg(box));
    const QJsonObject o = QJsonDocument::fromJson(run(QString::fromLatin1(kAppsBox), {"look", info.value("appId").toString()}, nullptr, 5 * 60 * 1000).trimmed().toUtf8()).object();
    const QString state = o.value("state").toString(QStringLiteral("down"));
    auto list = [&o](const char *name) { return o.value(QLatin1String(name)).toVariant().toStringList(); };
    info.insert("boxState", state);
    info.insert("boxStarted", o.value("started").toBool());
    info.insert("why", o.value(o.contains("error") ? "error" : "why").toString());
    info.insert("blocked", state == QLatin1String("down") || state == QLatin1String("stuck"));
    const QString package = o.value("package").toString();
    info.insert("package", package);
    if (state != QLatin1String("package")) return info;
    info.insert("version", o.value("version").toString().section(':', -1).section('-', 0, 0));
    info.insert("needsIt", list("needs"));
    info.insert("otherApps", list("apps"));
    info.insert("parts", o.value("parts").toInt());
    info.insert("someParts", o.value("someParts").toBool());
    const qint64 bytes = qint64(o.value("bytes").toDouble());
    if (bytes > 0) { info.insert("sizeText", sizeText(bytes)); info.insert("freedText", sizeText(bytes)); }
    // Its settings, in the box's own home
    const QStringList data = dataFolders(app, package, "box", home + "/Linux files/" + box, {key, key.section('.', -1)});
    qint64 dataBytes = 0;
    for (const QString &d : data) dataBytes += folderSize(d);
    if (dataBytes > 0) { info.insert("dataFolders", data); info.insert("dataText", sizeText(dataBytes)); }
    return info;
}

QVariantMap lookUp(const QVariantMap &app, const QString &from)
{
    QVariantMap info = app;
    info.insert("appId", app.value("id"));
    info.insert("from", from);
    const QString path = app.value("path").toString();
    const QString home = QDir::homePath();
    const QString id = app.value("id").toString();
    if (id.startsWith("org.zirah.Site.") && !path.isEmpty()) {
        // A web app (Control Panel › Web Apps): zirah-site turns it off; its
        // sign-in can stay for next time, except for a site made with Make App
        const QString site = id.mid(QLatin1String("org.zirah.Site.").size());
        info.insert("kind", "site");
        info.insert("site", site);
        info.insert("own", site.startsWith("own-"));
        info.insert("kindText", QObject::tr("Web app"));
        if (!site.startsWith("own-")) info.insert("dataFolders", QStringList{QStringLiteral("sign-in")});
        return info;
    }
    if (id.startsWith("org.zirah.") || path.isEmpty()) {
        info.insert("kind", "builtin");
        return info;
    }
    if (path.startsWith(home + "/")) {
        const QHash<QString, QString> entry = desktopEntry(path);
        static const QRegularExpression winId(QStringLiteral("^[a-z0-9-]{1,40}$"));
        const QString win = entry.value("X-Zirah-Windows");
        if (entry.value("X-Zirah-Installed") == QLatin1String("windows") && winId.match(win).hasMatch())
            return windowsLookUp(info, win, home);
    }
    QString kind, package;
    const QHash<QString, QString> own = path.startsWith(home + "/") ? desktopEntry(path) : QHash<QString, QString>();
    const QString box = own.value("X-Zirah-Box");
    const bool installers = box == "debian-apps" || box == "fedora-apps";
    // (an app Lockers added to one of the Installer's boxes isn't in its record)
    if (!box.isEmpty() && (!installers || !installersOwn(own, box, id, home))) return ownBoxLookUp(app, info, own, home);
    if (installers) {
        // An app in the person's own apps box: no password (the box is
        // theirs); its package and the parts only it needed go, and the box
        // with its last app. Its settings live in the box's home.
        kind = "box";
        info.insert("box", box);
        info.insert("boxTitle", box == "fedora-apps" ? QObject::tr("Fedora box") : QObject::tr("Debian apps box"));
        info.insert("letter", own.value("X-Zirah-Box-Letter"));
        info.insert("hue", own.value("X-Zirah-Box-Hue"));
        info.insert("kindText", QObject::tr("From the %1").arg(info.value("boxTitle").toString()));
        package = own.value("X-Zirah-Box-Package");
        info.insert("package", package);
        QFile rec(home + "/.local/share/zirah/boxes/" + box + "/apps.json");
        if (rec.open(QIODevice::ReadOnly) && rec.size() < 4 * 1024 * 1024) {
            const QJsonObject o = QJsonDocument::fromJson(rec.readAll()).object();
            for (const auto &v : o.value("apps").toArray()) {
                const QJsonObject a = v.toObject();
                bool mine = !package.isEmpty() && a.value("package").toString() == package;
                for (const auto &e : a.value("apps").toArray()) mine = mine || e.toObject().value("id").toString() == id;
                if (!mine) continue;
                const qint64 bytes = qint64(a.value("bytes").toDouble());
                if (bytes > 0) { info.insert("sizeText", sizeText(bytes)); info.insert("freedText", sizeText(bytes)); }
                info.insert("parts", a.value("parts").toArray().size());
                info.insert("repo", a.value("repo").toString());
                info.insert("version", a.value("version").toString());
                info.insert("appImage", a.value("kind").toString() == "appimage");
                // (an app the person added in Lockers keeps the box: removeBoxIfEmpty in appsbox.cpp)
                QStringList others = QDir(home + "/.local/share/applications").entryList({"zirah-box-" + box + "-*.desktop"}, QDir::Files);
                for (const auto &e : a.value("apps").toArray()) others.removeAll(e.toObject().value("id").toString() + ".desktop");
                others.removeAll(id + ".desktop");
                info.insert("lastApp", o.value("apps").toArray().size() == 1 && others.isEmpty());
            }
        }
        const QString boxHome = home + "/Linux files/" + box;
        QStringList data = dataFolders(app, package, "box", boxHome);
        qint64 dataBytes = 0;
        for (const QString &d : data) dataBytes += folderSize(d);
        if (dataBytes == 0) data.clear();   // only empty folders: nothing worth asking about
        info.insert("kind", kind);
        info.insert("dataFolders", data);
        info.insert("dataText", data.isEmpty() ? QString() : sizeText(dataBytes));
        return info;
    }
    if (path.contains("/flatpak/exports/")) {
        kind = "flatpak";
        const bool system = !path.startsWith(home + "/");
        info.insert("system", system);
        // Installed for everyone from Zirah Store, or by this person alone (flatpak --user: theirs, no password)
        info.insert("kindText", system ? QObject::tr("From Zirah Store") : QObject::tr("Just for you"));
        // A store app is gone for every account, so an administrator decides
        // (Zirah Store's own helper; without it, Flatpak asks polkit itself)
        if (system && QFileInfo(QString::fromLatin1(kStoreAdmin)).isExecutable()) {
            info.insert("storeAdmin", true);
            info.insert("admin", administrator());
            info.insert("needsAdmin", true);
        }
    } else if (path.startsWith(home + "/")) {
        kind = "local";
        const QHash<QString, QString> entry = desktopEntry(path);
        if (entry.value("X-Zirah-Installed") == QStringLiteral("appimage")) {
            // A single-file app Zirah's installer put in ~/Applications: just
            // for this person, so no administrator; the entry and the app
            // itself go to the Trash together
            info.insert("kindText", QObject::tr("App"));
            const QString file = QFileInfo(entry.value("X-Zirah-File")).absoluteFilePath();
            if (!file.isEmpty() && file.startsWith(home + "/") && QFileInfo(file).isFile()) {
                info.insert("appFile", file);
                info.insert("sizeText", sizeText(QFileInfo(file).size()));
            }
            package = id.startsWith(QLatin1String("zirah-app-")) ? id.mid(QLatin1String("zirah-app-").size()) : id;   // its settings folders are named after it
            info.insert("version", QString());
        } else {
            info.insert("kindText", QObject::tr("Your own app entry"));
        }
    } else {
        int status = 0;
        const QString owner = run("dpkg-query", {"-S", path}, &status);
        package = owner.section(':', 0, 0).trimmed();
        if (status != 0 || package.isEmpty() || package.contains(' ') || basePackages().contains(package)) {
            info.insert("kind", "builtin");
            return info;
        }
        kind = "deb";
        info.insert("package", package);
        info.insert("kindText", QObject::tr("App"));
        const QStringList f = run("dpkg-query", {"-W", "-f", "${Version}\t${Installed-Size}", package}).split('\t');
        info.insert("version", f.value(0).section('-', 0, 0).section(':', -1));
        const qint64 kib = f.value(1).toLongLong();
        if (kib > 0) info.insert("sizeText", sizeText(kib * 1024));
        // What goes with it, as the helper itself works it out (the same code
        // decides what "remove" takes away): packages that need it, and
        // packages only it needed
        int planStatus = 0;
        const QString plan = run(kHelper, {"plan", package}, &planStatus);
        if (planStatus == 3) {
            info.insert("kind", "builtin");
            info.insert("reason", plan.trimmed());
            return info;
        }
        if (planStatus != 0) {
            info.insert("error", QObject::tr("Zirah can’t work out what removing it would take away."));
        }
        QStringList needsIt, onlyIt;
        qint64 freed = 0;
        for (const QString &line : plan.split('\n', Qt::SkipEmptyParts)) {
            const QStringList f = line.split('\t');
            if (f.size() < 4) continue;
            freed += f.at(2).toLongLong() * 1024;
            if (f.at(3) == "needs-it") needsIt << f.at(0);
            else if (f.at(3) == "only-it") onlyIt << f.at(0);
        }
        info.insert("needsIt", needsIt);
        info.insert("onlyIt", onlyIt);
        info.insert("freedText", freed > 0 ? sizeText(freed) : QString());
        info.insert("admin", administrator());
        info.insert("needsAdmin", true);
    }
    info.insert("kind", kind);
    QStringList data = dataFolders(app, package, kind);
    qint64 dataBytes = 0;
    for (const QString &d : data) dataBytes += folderSize(d);
    if (dataBytes == 0) data.clear();   // only empty folders: nothing worth asking about
    info.insert("dataFolders", data);
    info.insert("dataText", data.isEmpty() ? QString() : sizeText(dataBytes));
    return info;
}
}   // namespace

Uninstaller::Uninstaller(QObject *parent) : QObject(parent) { s_instance = this; }

Uninstaller *Uninstaller::instance() { return s_instance; }

void Uninstaller::setState(const QString &s, const QString &error)
{
    m_state = s;
    m_error = error;
    emit changed();
}

void Uninstaller::ask(const QString &appId, const QString &from)
{
    if (m_state == "busy") { emit stillBusy(); return; }   // one at a time
    ShellController *shell = ShellController::instance();
    const QVariantMap app = shell ? shell->app(appId) : QVariantMap();
    if (app.isEmpty()) return;
    shell->closePanels();
    if (m_state == "ask") letBoxRest(m_info);   // another app's card was open
    const int generation = ++m_generation;
    m_info = {{"appId", appId}, {"name", app.value("name")}, {"icon", app.value("icon")}, {"from", from}};
    // (a box that's off has to start first, so say where Zirah is looking)
    if (const QString box = app.value("box").toString(); !box.isEmpty() && box != "debian-apps" && box != "fedora-apps")
        m_info.insert("kindText", tr("In your box %1").arg(box));
    m_doneText.clear();
    setState("loading");
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher, generation] {
        watcher->deleteLater();
        if (generation != m_generation || m_state != "loading") { letBoxRest(watcher->result()); return; }
        m_info = watcher->result();
        setState(m_info.value("kind").toString() == "builtin" ? "builtin" : "ask");
    });
    watcher->setFuture(QtConcurrent::run(lookUp, app, from));
}

void Uninstaller::confirm(const QString &password, bool deleteData)
{
    if (m_state != "ask" || m_info.value("blocked").toBool()) return;
    m_deleteData = deleteData;
    const bool needsAdmin = m_info.value("needsAdmin").toBool();
    if (needsAdmin && password.isEmpty()) {
        setState("ask", tr("Type the password first."));
        return;
    }
    AdminAgent *agent = AdminAgent::instance();
    // A wrong password earlier: the request is still waiting for another
    if (m_process && agent) {
        if (agent->retryPrepared(password)) setState("busy");
        return;
    }
    if (needsAdmin && (!agent || !agent->registered())) {
        setState("ask", tr("Zirah can’t ask for passwords in this session, so nothing was removed."));
        return;
    }
    if (needsAdmin) agent->prepare(m_info.value("storeAdmin").toBool() ? kStoreAction : kAction, password);
    setState("busy");
    runRemoval();
}

// Why an app in the person's own box wasn't uninstalled (zirah-apps-box's codes)
QString Uninstaller::boxSaid(const QString &code, const QString &why) const
{
    const QString box = m_info.value("box").toString();
    if (code == QLatin1String("changed"))
        return tr("Something changed in the box, and more would go now than this card says. So nothing was uninstalled. Close this and try again.");
    if (code == QLatin1String("busy"))
        return tr("The software manager in your box %1 can’t uninstall it right now.").arg(box) + ' ' + tr("Something else is being done with this box.");
    const QString what = code == QLatin1String("down") ? tr("Your box %1 didn’t start, so nothing can be uninstalled in it right now.").arg(box)
                                                       : tr("The software manager in your box %1 can’t uninstall it right now.").arg(box);
    return why.isEmpty() ? what : what + ' ' + tr("It says: %1").arg(why);
}

void Uninstaller::runRemoval()
{
    const QString kind = m_info.value("kind").toString();
    if (kind == "site") {
        auto *p = new QProcess(this);
        QStringList args{QStringLiteral("disable"), m_info.value("site").toString()};
        if (m_deleteData) args << QStringLiteral("--sign-out");
        connect(p, &QProcess::finished, this, [this, p](int code) {
            p->deleteLater();
            m_info.remove("dataFolders");   // zirah-site did it (or kept it)
            removed(code == 0, code == 0 ? QString() : tr("Couldn’t remove it."));
        });
        p->start(QStringLiteral("/usr/bin/zirah-site"), args);
        return;
    }
    if (kind == "local") {
        const QString path = m_info.value("path").toString();
        if (!QFile::moveToTrash(path)) { removed(false, tr("Couldn’t move its entry to the Trash.")); return; }
        // An app of yours that the entry started goes with it: one Zirah's
        // installer put in ~/Applications, or a program in your home folder
        const QString appFile = m_info.value("appFile").toString();
        if (!appFile.isEmpty() && QFileInfo(appFile).isFile()) QFile::moveToTrash(appFile);
        const QString exec = m_info.value("exec").toString();
        if (exec.startsWith(QDir::homePath() + "/") && QFileInfo(exec).isFile()) QFile::moveToTrash(exec);
        removed(true, {});
        return;
    }
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    AdminAgent *agent = AdminAgent::instance();
    QMetaObject::Connection failed;
    if (agent)
        failed = connect(agent, &AdminAgent::preparedFailed, this, [this](const QString &why) {
            if (m_state == "busy") setState("ask", why);
        });
    connect(m_process, &QProcess::finished, this, [this, failed](int code, QProcess::ExitStatus status) {
        disconnect(failed);
        const QString out = QString::fromUtf8(m_process->readAll()).trimmed();
        m_process->deleteLater();
        m_process = nullptr;
        if (AdminAgent *a = AdminAgent::instance()) a->unprepare();
        if (m_state.isEmpty()) return;   // cancelled
        // The apps box tool and the store's helper speak JSON lines; their last {"error": …} says why
        QString said;
        for (const QString &line : out.split('\n')) {
            const QJsonObject o = QJsonDocument::fromJson(line.toUtf8()).object();
            if (o.contains("error")) said = o.contains("code") ? boxSaid(o.value("code").toString(), o.value("why").toString()) : o.value("error").toString();
            if (o.value("boxGone").toBool()) m_info.insert("boxGone", true);
        }
        if (status == QProcess::NormalExit && code == 0) { removed(true, {}); return; }
        if (!said.isEmpty() && code != 126 && code != 127) { removed(false, said); return; }
        if (code == 126) { removed(false, tr("Nothing was removed: the password wasn’t given.")); return; }
        if (code == 127) { removed(false, tr("Nothing was removed: the password couldn’t be checked.")); return; }
        removed(false, out.isEmpty() ? tr("Nothing was removed (error %1).").arg(code) : out.section('\n', -3));
    });
    if (kind == "windows") {
        m_process->start(QString::fromLatin1(kWindows), {"remove", m_info.value("windowsId").toString()});
    } else if (kind == "ownbox") {
        // What the card said, so that nothing else goes
        m_process->start(QString::fromLatin1(kAppsBox), {"remove", m_info.value("appId").toString(), "--as", m_info.value("boxState").toString(),
                                                         "--with", m_info.value("needsIt").toStringList().join(',')});
    } else if (kind == "box") {
        m_process->start(QString::fromLatin1(kAppsBox), {"remove", m_info.value("appId").toString()});
    } else if (kind == "flatpak" && m_info.value("storeAdmin").toBool()) {
        m_process->start("pkexec", {QString::fromLatin1(kStoreAdmin), "remove", m_info.value("appId").toString()});
    } else if (kind == "flatpak") {
        const bool system = m_info.value("system").toBool();
        m_process->start("flatpak", {"uninstall", "--noninteractive", system ? "--system" : "--user", m_info.value("appId").toString()});
    } else {
        m_process->start("pkexec", {kHelper, "remove", m_info.value("package").toString()});
    }
}

void Uninstaller::removed(bool ok, const QString &message)
{
    if (!ok) {
        setState("ask", message);
        return;
    }
    const QString name = m_info.value("name").toString();
    const QStringList data = m_info.value("dataFolders").toStringList();
    QStringList notes;
    const bool ownBox = m_info.value("kind").toString() == "ownbox";
    if (ownBox && m_info.value("boxState").toString() == "package") notes << tr("It’s gone from your box %1 too.").arg(m_info.value("box").toString());
    if (ownBox && (m_info.value("boxState").toString() == "hand" || m_info.value("boxState").toString() == "vital"))
        notes << tr("The program is still in your box %1.").arg(m_info.value("box").toString());
    if (ownBox) letBoxRest(m_info);
    const QString freed = m_info.value("freedText").toString();
    if (!freed.isEmpty()) notes << tr("%1 freed.").arg(freed);
    if (m_info.value("boxGone").toBool())
        notes << tr("It was the last app in the %1, so the box went with it; its home stays in Linux files.").arg(m_info.value("boxTitle").toString());
    if (!data.isEmpty()) {
        if (m_deleteData) {
            const QString kind = m_info.value("kind").toString();
            const QString boxHome = kind == "box" || kind == "ownbox" ? QDir::homePath() + "/Linux files/" + m_info.value("box").toString() : QString();
            for (const QString &d : data)
                if (boxHome.isEmpty() || insideHome(QFileInfo(d).path(), boxHome)) QFile::moveToTrash(d);   // (it may have changed since)
            notes << tr("Its settings and data are in the Trash.");
        } else if (ownBox) {
            notes << tr("Its settings are still in the box’s home.");
        } else {
            notes << tr("Your %1 settings are still in your home folder.").arg(name);
        }
    }
    m_doneText = notes.join(' ');
    if (m_info.value("kind").toString() == "flatpak") zirah::chromium::forgetGone();   // Zirah's copy of its entry
    if (ShellController *shell = ShellController::instance()) {
        // A Windows app's programs all go: none stays in the dock
        QStringList ids = m_info.value("appIds").toStringList();
        if (ids.isEmpty()) ids << m_info.value("appId").toString();
        QStringList pinned = shell->pinned();
        qsizetype unpinned = 0;
        for (const QString &id : std::as_const(ids)) unpinned += pinned.removeAll(id);
        if (unpinned) shell->setPinned(pinned);
        shell->reloadApps();
    }
    setState("done");
}

// A box that was off and only started to look into goes off again, unless
// something runs in it by now
void Uninstaller::letBoxRest(const QVariantMap &info)
{
    if (!info.value("boxStarted").toBool()) return;
    QProcess::startDetached(QString::fromLatin1(kAppsBox), {"rest", info.value("box").toString()});
}

void Uninstaller::cancel()
{
    if (m_state == "busy") return;   // the password is being checked, or the app removed
    ++m_generation;
    const bool waiting = m_process != nullptr;
    if (m_state == "ask") letBoxRest(m_info);   // (still looking: when the look ends)
    setState("");
    if (waiting) {
        // A wrong password left the request open: close it, which ends pkexec
        if (AdminAgent *a = AdminAgent::instance()) a->cancel();
    }
}

void Uninstaller::dismiss()
{
    if (m_state == "done" || m_state == "builtin") setState("");
}
