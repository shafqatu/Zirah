#include "opener.h"
#include "diarytell.h"
#include "gamelaunch.h"
#include "launchtoken.h"

#include <unistd.h>
#include "once.h"
#include "packagekind.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMimeDatabase>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>

#include <functional>

namespace zirah
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("zirah::Opener", s); }

struct DesktopApp
{
    QString id, path, name, exec, icon;
    QStringList mimeTypes;
    bool terminal = false;
    bool noDisplay = false;
};

// Key/value pairs of one [Section] of an ini-style freedesktop file.
QHash<QString, QString> readSection(const QString &file, const QString &section)
{
    QHash<QString, QString> kv;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return kv;
    QTextStream in(&f);
    bool inside = false;
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.startsWith('[')) { inside = line == "[" + section + "]"; continue; }
        if (!inside || line.isEmpty() || line.startsWith('#')) continue;
        const int eq = line.indexOf('=');
        if (eq > 0) kv.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
    }
    return kv;
}

// Installed apps by desktop id; user entries win over system ones. Read
// again when an applications folder changes (an app installed or removed).
const QHash<QString, DesktopApp> &installedApps()
{
    static QHash<QString, DesktopApp> apps;
    static QString stamp = "-";
    QString now;
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation))
        now += dir + QString::number(QFileInfo(dir).lastModified().toMSecsSinceEpoch()) + ";";
    if (now == stamp) return apps;
    stamp = now;
    apps.clear();
    std::function<void(const QString &, const QString &)> scan = [&](const QString &dir, const QString &prefix) {
        for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            if (fi.isDir()) { scan(fi.filePath(), prefix + fi.fileName() + "-"); continue; }
            if (fi.suffix() != "desktop") continue;
            const QString id = prefix + fi.completeBaseName();
            if (apps.contains(id)) continue;
            const QHash<QString, QString> kv = readSection(fi.filePath(), "Desktop Entry");
            DesktopApp a;
            a.id = id;
            a.path = fi.filePath();
            a.name = kv.value("Name");
            a.exec = kv.value("Exec");
            a.icon = kv.value("Icon");
            a.terminal = kv.value("Terminal") == "true";
            a.noDisplay = kv.value("NoDisplay") == "true";
            a.mimeTypes = kv.value("MimeType").split(';', Qt::SkipEmptyParts);
            // Hidden entries are deleted ones; keep them so they shadow system copies.
            if (kv.value("Hidden") == "true" || kv.value("Type", "Application") != "Application") a.exec.clear();
            apps.insert(id, a);
        }
    };
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)) scan(dir, {});
    return apps;
}

bool usable(const QString &id)
{
    const DesktopApp a = installedApps().value(id);
    if (a.exec.isEmpty()) return false;
    const QString program = QProcess::splitCommand(a.exec).value(0);
    return !program.isEmpty() && (!QStandardPaths::findExecutable(program).isEmpty() || QFileInfo(program).isExecutable());
}

// The mimeapps.list files, most important first (freedesktop.org spec).
QStringList mimeappsLists()
{
    QStringList files;
    const QStringList configDirs = QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation);
    for (const QString &d : configDirs) files << d + "/zirah-mimeapps.list" << d + "/mimeapps.list";
    for (const QString &d : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation))
        files << d + "/zirah-mimeapps.list" << d + "/mimeapps.list";
    return files;
}

// Field codes per the Desktop Entry spec; the file is always one argument,
// never passed through a shell.
QStringList commandFor(const DesktopApp &app, const QString &path)
{
    QStringList argv;
    bool placed = false;
    for (const QString &arg : QProcess::splitCommand(app.exec)) {
        if (arg == "%f" || arg == "%F" || arg == "%u" || arg == "%U") { argv << path; placed = true; continue; }
        if (arg == "%i" || arg == "%d" || arg == "%D" || arg == "%n" || arg == "%N" || arg == "%v" || arg == "%m") continue;
        // Codes inside an argument ("--open=%u"), in one pass, so the file's
        // own name is never read for codes: a "%%" in it stays as it is, and
        // the app gets exactly the file that was checked
        QString out;
        for (qsizetype i = 0; i < arg.size(); ++i) {
            if (arg.at(i) != u'%' || i + 1 == arg.size()) { out += arg.at(i); continue; }
            switch (arg.at(++i).unicode()) {
            case '%': out += u'%'; break;
            case 'f': case 'F': case 'u': case 'U': out += path; placed = true; break;
            case 'c': out += app.name; break;
            case 'k': out += app.path; break;
            default: break;   // %i, %d, %n, %v, %m and unknown codes: nothing
            }
        }
        argv << out;
    }
    if (!placed) argv << path;
    if (app.terminal) {
        // Terminal apps run in Zirah Terminal (foot if it's missing)
        QString term = QStandardPaths::findExecutable("zirah-terminal");
        if (term.isEmpty()) term = QStandardPaths::findExecutable("foot");
        if (!term.isEmpty()) argv = QStringList{term, term.endsWith("foot") ? "--" : "-e"} + argv;
    }
    return argv;
}
}

QString refusalFor(const QString &path)
{
    // Locked (no permissions at all): Downloads does this to a file whose
    // checksum didn't match what its site published
    const QFileInfo info(path);
    if (info.isFile() && info.permissions() == QFileDevice::Permissions() && info.ownerId() == ::getuid())
        return tr("“%1” is locked, so it isn't opened. Downloads locks a file that isn't what its site described "
                  "(its checksum didn't match): open Downloads to keep it or delete it.").arg(info.fileName());
    // Software packages (single-file apps too) open in the installer, which
    // only shows what's inside; they are never run from here
    if (!packageKind(path).isEmpty()) return {};
    static QMimeDatabase mimes;
    const QString mime = mimes.mimeTypeForFile(path).name();
    static const QStringList programs{
        "application/x-executable", "application/x-pie-executable", "application/x-sharedlib",
        "application/x-shellscript", "application/x-desktop", "application/vnd.appimage",
        "application/x-ms-dos-executable", "application/x-msdownload", "application/x-elf"};
    if (programs.contains(mime))
        return tr("“%1” is a program, so it isn't started from here. If you trust it, start it from Terminal.")
            .arg(QFileInfo(path).fileName());
    return {};
}

QString defaultAppFor(const QString &path)
{
    static QMimeDatabase mimes;
    const QMimeType type = mimes.mimeTypeForFile(path);
    QStringList types{type.name()};
    types += type.aliases();
    types += type.allAncestors();   // text/x-python → text/plain → application/octet-stream
    return defaultAppForTypes(types);
}

QString defaultAppForType(const QString &mime) { return defaultAppForTypes({mime}); }

QString defaultAppForTypes(const QStringList &types)
{
    // Read each list once
    struct Lists { QHash<QString, QString> defaults, added, removed; };
    QList<Lists> lists;
    for (const QString &file : mimeappsLists()) {
        if (!QFileInfo::exists(file)) continue;
        lists << Lists{readSection(file, "Default Applications"), readSection(file, "Added Associations"),
                       readSection(file, "Removed Associations")};
    }
    auto removed = [&](const QString &mime, const QString &id) {
        for (const Lists &l : lists)
            if (l.removed.value(mime).split(';', Qt::SkipEmptyParts).contains(id + ".desktop")) return true;
        return false;
    };
    for (const QString &mime : types) {
        if (mime == "application/octet-stream") break;   // "any file": no app is a sensible default
        for (const Lists &l : lists)
            for (const QString &entry : l.defaults.value(mime).split(';', Qt::SkipEmptyParts)) {
                const QString id = entry.chopped(entry.endsWith(".desktop") ? 8 : 0);
                if (usable(id)) return id;
            }
        for (const Lists &l : lists)
            for (const QString &entry : l.added.value(mime).split(';', Qt::SkipEmptyParts)) {
                const QString id = entry.chopped(entry.endsWith(".desktop") ? 8 : 0);
                if (usable(id) && !removed(mime, id)) return id;
            }
        // Any installed app that says it handles the type; Zirah's own first.
        QStringList candidates;
        for (const DesktopApp &a : installedApps())
            if (a.mimeTypes.contains(mime) && usable(a.id) && !removed(mime, a.id)) candidates << a.id;
        std::sort(candidates.begin(), candidates.end(), [](const QString &a, const QString &b) {
            const bool fa = a.startsWith("org.zirah."), fb = b.startsWith("org.zirah.");
            return fa != fb ? fa : a < b;
        });
        if (!candidates.isEmpty()) return candidates.first();
    }
    return {};
}

bool launchDetached(const QStringList &command, const QString &unitHint)
{
    if (command.isEmpty()) return false;
    diaryTell(diaryWord(command));   // (only for a file handed to a Store app)
    // (a game or an X11 app: an X screen of its own and the NVIDIA card, gamelaunch.h)
    const QStringList argv = xscreen::wrap(readyFirst(command));
    const QStringList gameEnv = gamelaunch::environment(xscreen::flatpakApp(command), {});
    QString unit = unitHint;
    unit.replace(QRegularExpression("[^A-Za-z0-9_.-]"), "-");
    unit = QString("app-zirah-%1-%2").arg(unit).arg(QRandomGenerator::global()->bounded(100000, 999999));
    // The person's click lets the app (or its running copy) come forward
    const QString token = launchToken();
    const QString systemdRun = QStandardPaths::findExecutable("systemd-run");
    if (!systemdRun.isEmpty()) {
        QStringList args{"--user", "--quiet", "--collect", "--same-dir",
                         "--unit=" + unit, "--slice=app.slice", "--property=ExitType=cgroup"};
        if (!token.isEmpty()) args << "--setenv=XDG_ACTIVATION_TOKEN=" + token;
        for (const QString &e : gameEnv) args << "--setenv=" + e;
        // (the computer's log keeps this line; without it, it would name every file that's opened)
        args << "--description=" + (unitHint.isEmpty() ? argv.first().section(u'/', -1) : unitHint);
        args << "--";
        args += argv;
        QProcess p;
        p.start(systemdRun, args);
        if (p.waitForFinished(3000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) return true;
    }
    QProcess direct;
    direct.setProgram(argv.first());
    direct.setArguments(argv.mid(1));
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove("XDG_ACTIVATION_TOKEN");
    if (!token.isEmpty()) env.insert("XDG_ACTIVATION_TOKEN", token);
    for (const QString &e : gameEnv) env.insert(e.section(u'=', 0, 0), e.section(u'=', 1));
    direct.setProcessEnvironment(env);
    return direct.startDetached();
}

QStringList appsForType(const QString &mime)
{
    QStringList ids;
    for (const DesktopApp &a : installedApps())
        if (a.mimeTypes.contains(mime) && usable(a.id)) ids << a.id;
    std::sort(ids.begin(), ids.end(), [](const QString &a, const QString &b) {
        return appName(a).localeAwareCompare(appName(b)) < 0;
    });
    return ids;
}

QString appName(const QString &id)
{
    const DesktopApp a = installedApps().value(id);
    return a.name.isEmpty() ? id : a.name;
}

QString startupName(const QString &id)
{
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation)) {
        const QString name = readSection(dir + "/autostart/" + id + ".desktop", "Desktop Entry").value("Name");
        if (!name.isEmpty()) return name;
    }
    return installedApps().value(id).name;
}

QString appIcon(const QString &id)
{
    return installedApps().value(id).icon;
}

bool setDefaultApp(const QString &mime, const QString &id)
{
    // ~/.config/mimeapps.list, [Default Applications] mime=id.desktop; the
    // other lines are kept as they are
    const QString file = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/mimeapps.list";
    QStringList lines;
    {
        QFile f(file);
        if (f.open(QIODevice::ReadOnly | QIODevice::Text))
            lines = QString::fromUtf8(f.readAll()).split('\n');
    }
    while (!lines.isEmpty() && lines.last().trimmed().isEmpty()) lines.removeLast();
    const QString entry = mime + "=" + id + ".desktop;";
    int section = -1, end = int(lines.size());
    for (int i = 0; i < lines.size(); ++i) {
        const QString t = lines.at(i).trimmed();
        if (t.startsWith('[')) {
            if (section >= 0) { end = i; break; }
            if (t == QLatin1String("[Default Applications]")) section = i;
        }
    }
    if (section < 0) {
        if (!lines.isEmpty()) lines << QString();
        lines << "[Default Applications]" << entry;
    } else {
        bool replaced = false;
        for (int i = section + 1; i < end; ++i)
            if (lines.at(i).trimmed().startsWith(mime + "=")) { lines[i] = entry; replaced = true; break; }
        if (!replaced) lines.insert(end, entry);
    }
    QDir().mkpath(QFileInfo(file).path());
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) return false;
    f.write((lines.join('\n') + '\n').toUtf8());
    return true;
}

QString appForProgram(const QString &program)
{
    const QString name = QFileInfo(program).fileName();
    if (name.isEmpty()) return {};
    // The app's own entry before a hidden one that runs the same program (Zirah Office's
    // read-only viewer is zirah-office too: a password prompt named it, by the hash's order)
    for (const bool hidden : {false, true}) {
        for (const DesktopApp &a : installedApps()) {
            if (a.noDisplay != hidden) continue;
            const QString exe = QProcess::splitCommand(a.exec).value(0);
            if (exe.isEmpty()) continue;
            if (exe == program || QFileInfo(exe).fileName() == name) return a.id;
        }
    }
    return {};
}

QStringList appCommand(const QString &id, const QString &fileOrUrl)
{
    if (!usable(id)) return {};
    return commandFor(installedApps().value(id), fileOrUrl);
}

bool launchApp(const QString &id, const QStringList &args)
{
    if (!usable(id)) return false;
    const DesktopApp app = installedApps().value(id);
    QStringList argv;
    bool placed = false;
    for (QString arg : QProcess::splitCommand(app.exec)) {
        // Where its entry wants them: a Store app gets only what's between its "@@"s
        if (!placed && (arg == "%f" || arg == "%F" || arg == "%u" || arg == "%U")) { argv += args; placed = true; continue; }
        if (arg.startsWith('%') && arg.size() == 2) continue;   // no files to pass
        arg.replace("%%", "%");
        argv << arg;
    }
    if (!placed) argv += args;
    if (app.terminal) {
        QString term = QStandardPaths::findExecutable("zirah-terminal");
        if (term.isEmpty()) term = QStandardPaths::findExecutable("foot");
        if (!term.isEmpty()) argv = QStringList{term, term.endsWith("foot") ? "--" : "-e"} + argv;
    }
    return launchDetached(argv, id);
}

// A program in a once-locker (src/once). False when it's a document, which opens as anywhere.
static bool openInLocker(const QFileInfo &info, QString *why)
{
    const QString path = info.absoluteFilePath(), kind = packageKind(path);
    const auto start = [&](const QStringList &argv) {
        if (!launchDetached(argv, QStringLiteral("once"))) *why = tr("“%1” didn’t start.").arg(info.fileName());
        return true;
    };
    if (kind == QLatin1String("windows"))
        return start({QStringLiteral("/usr/bin/zirah-windows"), QStringLiteral("open"), QStringLiteral("--here"), path});
    if (kind == QLatin1String("appimage")) {
        QFile::setPermissions(path, info.permissions() | QFileDevice::ReadOwner | QFileDevice::ExeOwner);
        return start({QStringLiteral("/usr/bin/env"), QStringLiteral("APPIMAGE_EXTRACT_AND_RUN=1"), path});   // (no FUSE in here)
    }
    if (!kind.isEmpty()) {
        *why = tr("“%1” is a package, and those need a locker of their own. Unpack the archive as usual, then open this file just this once.").arg(info.fileName());
        return true;
    }
    // A program file, or a script that says it's one: in a terminal, as when it's opened by itself
    if (once::isElfProgram(path) || (info.isExecutable() && once::isScript(path))) {
        QFile::setPermissions(path, info.permissions() | QFileDevice::ExeOwner);
        return start({QStringLiteral("/usr/bin/zirah-terminal"), QStringLiteral("-e"), path});
    }
    return false;
}

QString openDocument(const QString &path, bool asked)
{
    const QFileInfo info(path);
    if (!info.exists()) return tr("“%1” isn't there any more.").arg(info.fileName());
    // A locked software package (Downloads found its checksum didn't match):
    // the installer says why it won't install it, and offers Downloads
    static const QStringList packageSuffixes{"deb", "rpm", "appimage", "flatpak", "flatpakref",
                                             "exe", "msi", "lnk", "bat", "cmd", "msix", "appx"};   // and Windows programs
    const bool lockedPackage = info.isFile() && info.permissions() == QFileDevice::Permissions() && info.ownerId() == ::getuid()
                               && packageSuffixes.contains(info.suffix().toLower());
    if (!lockedPackage)
        if (const QString why = refusalFor(path); !why.isEmpty()) return why;
    // In a locker opened just this once (a program in an archive, say): it runs right here, as
    // there is nothing to install it into
    if (qEnvironmentVariableIsSet("ZIRAH_ONCE") && info.isFile())
        if (QString why; openInLocker(info, &why)) return why;
    if (lockedPackage || !packageKind(path).isEmpty()) {
        // The package's window: the app inside beside Applications. Nothing
        // is installed until the person drags it there and says yes.
        if (launchApp(QStringLiteral("org.zirah.Installer"), {info.absoluteFilePath()})) return {};
        const QString installer = QStandardPaths::findExecutable(QStringLiteral("zirah-installer"));
        if (!installer.isEmpty() && launchDetached({installer, info.absoluteFilePath()}, QStringLiteral("org.zirah.Installer"))) return {};
        return tr("Zirah's installer is missing, so software packages can't be opened.");
    }
    // Security Center › Just this once: the question comes before the app
    if (!asked && info.isFile() && !once::whyAsk(info.absoluteFilePath()).isEmpty()
        && launchDetached({QString::fromLatin1(once::kProgram), QStringLiteral("ask"), info.absoluteFilePath()}, QStringLiteral("org.zirah.Once")))
        return {};
    const QString id = defaultAppFor(info.absoluteFilePath());
    if (id.isEmpty()) return tr("No app on this computer can open “%1”.").arg(info.fileName());
    if (!launchDetached(commandFor(installedApps().value(id), info.absoluteFilePath()), id))
        return tr("Couldn't start the app for “%1”.").arg(info.fileName());
    return {};
}
}
