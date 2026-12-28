#include "language.h"
#include "apps.h"

#include "diarytell.h"
#include "gamelaunch.h"
#include "launchtoken.h"
#include "onstick.h"
#include "storeentry.h"
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>
#include <QDebug>

#include <climits>

QVariantMap AppEntry::toMap() const
{
    return {{"id", id}, {"name", name}, {"comment", comment}, {"keywords", keywords}, {"icon", icon},
            {"categories", categories}, {"terminal", terminal}, {"path", path},
            {"exec", exec.value(0)}, {"wmClass", wmClass},
            {"box", box}, {"boxLetter", boxLetter}, {"boxHue", boxHue}, {"windowsApp", windows}};
}

Apps::Apps(QObject *parent) : QObject(parent) { reload(); }

static QString localized(const QHash<QString, QString> &kv, const QString &key)
{
    // The shell's own language when it speaks one (Urdu, Pashto: src/language),
    // so the names match the rest of the desktop; otherwise the system's
    const QString own = zirah::language::current();
    const QString lang = own.isEmpty() || own == u"en" ? QLocale::system().name() : own;   // en_US, ur
    const QString shortLang = lang.section('_', 0, 0);       // en
    for (const QString &k : {key + "[" + lang + "]", key + "[" + shortLang + "]", key})
        if (kv.contains(k)) return kv.value(k);
    return {};
}

// Entries Zirah keeps out of the launcher: helpers that an app installs for
// itself (servers, preference dialogs) rather than things people open. One
// desktop id per line; users can add their own in ~/.config/zirah/hidden-apps.
static QSet<QString> hiddenIds()
{
    QSet<QString> ids;
    for (const QString &path : {QString("/usr/share/zirah/hidden-apps"),
                                QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/zirah/hidden-apps"}) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        for (const QString &line : QString::fromUtf8(f.readAll()).split('\n')) {
            const QString t = line.trimmed();
            if (!t.isEmpty() && !t.startsWith('#')) ids.insert(t);
        }
    }
    return ids;
}

void Apps::readDir(const QString &dir, const QString &prefix)
{
    static const QSet<QString> hidden = hiddenIds();
    QDir d(dir);
    for (const QFileInfo &fi : d.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (fi.isDir()) { readDir(fi.filePath(), prefix + fi.fileName() + "-"); continue; }
        if (!fi.fileName().endsWith(".desktop")) continue;
        const QString id = prefix + fi.completeBaseName();
        if (m_byId.contains(id)) continue;   // earlier directories win (user over system)

        QFile f(fi.filePath());
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        QTextStream in(&f);
        QHash<QString, QString> kv;
        bool inEntry = false;
        while (!in.atEnd()) {
            const QString line = in.readLine().trimmed();
            if (line.startsWith('[')) { inEntry = (line == "[Desktop Entry]"); continue; }
            if (!inEntry || line.isEmpty() || line.startsWith('#')) continue;
            const int eq = line.indexOf('=');
            if (eq > 0) kv.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
        }
        if (kv.value("Type", "Application") != "Application") continue;
        if (kv.value("NoDisplay") == "true" || kv.value("Hidden") == "true") continue;
        if (hidden.contains(id)) continue;   // Zirah's curated list, see /usr/share/zirah/hidden-apps
        if (zirah::stickOnlyHere(kv.value("X-Zirah-StickOnly"))) continue;   // Install Zirah, off the stick
        if (kv.contains("OnlyShowIn")) {
            const QStringList only = kv.value("OnlyShowIn").split(';', Qt::SkipEmptyParts);
            if (!only.contains("Zirah")) continue;
        }
        if (kv.value("NotShowIn").split(';', Qt::SkipEmptyParts).contains("Zirah")) continue;
        if (kv.contains("TryExec")) {
            const QString t = kv.value("TryExec");
            if (QStandardPaths::findExecutable(t).isEmpty() && !QFile::exists(t)) continue;
        }
        AppEntry e;
        e.id = id;
        // (a store app's copy in the person's folder: the store's, and nothing once the app is gone)
        e.path = zirah::entryOrigin(fi.filePath(), kv.value("X-Flatpak"), kv.value("X-Zirah-Wayland-Switches"));
        if (e.path.isEmpty()) continue;
        e.name = localized(kv, "Name");
        e.comment = localized(kv, "Comment");
        e.keywords = (localized(kv, "Keywords") + u';' + kv.value("Keywords")).split(u';', Qt::SkipEmptyParts);
        e.keywords.removeDuplicates();
        e.icon = kv.value("Icon");
        e.wmClass = kv.value("StartupWMClass");
        e.categories = kv.value("Categories").split(';', Qt::SkipEmptyParts);
        e.terminal = kv.value("Terminal") == "true";
        e.box = kv.value("X-Zirah-Box");
        e.boxLetter = kv.value("X-Zirah-Box-Letter").left(1);
        e.boxHue = kv.value("X-Zirah-Box-Hue");
        if (kv.value("X-Zirah-Installed") == QLatin1String("windows")) e.windows = kv.value("X-Zirah-Windows");
        // Exec: drop field codes (%f %u %F %U %i %c %k and friends), keep quoting.
        QString exec = kv.value("Exec");
        exec.replace(QRegularExpression("%[fFuUdDnNickvm]"), "");
        e.exec = QProcess::splitCommand(exec.simplified());
        if (e.exec.isEmpty() || e.name.isEmpty()) continue;
        m_byId.insert(id, m_entries.size());
        m_entries.append(e);
    }
}

void Apps::reload()
{
    m_entries.clear();
    m_byId.clear();
    for (const QString &base : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation))
        readDir(base);
    std::sort(m_entries.begin(), m_entries.end(),
              [](const AppEntry &a, const AppEntry &b) { return a.name.localeAwareCompare(b.name) < 0; });
    m_byId.clear();
    for (int i = 0; i < m_entries.size(); ++i) m_byId.insert(m_entries[i].id, i);
    emit changed();
}

const AppEntry *Apps::byId(const QString &id) const
{
    const int i = m_byId.value(id, -1);
    return i >= 0 ? &m_entries[i] : nullptr;
}

// A Windows app's program number: --program N in its Exec, else the -N its entry's
// name ends with (zirah-windows-<id>-<n>.desktop); unknown ones sort last
static int windowsProgramNumber(const AppEntry &e)
{
    const int at = e.exec.indexOf(QStringLiteral("--program"));
    bool ok = false;
    int n = at >= 0 ? e.exec.value(at + 1).toInt(&ok) : 0;
    if (!ok) n = e.id.section(u'-', -1).toInt(&ok);
    return ok && n >= 0 ? n : INT_MAX;
}

const AppEntry *Apps::forAppId(const QString &appId) const
{
    if (appId.isEmpty()) return nullptr;
    if (const AppEntry *e = byId(appId)) return e;
    const QString lower = appId.toLower();
    // A Windows program's window: zirah.windows.<app id>.<its program's file, lower case>
    // (src/windows/CONTRACT.md), e.g. zirah.windows.notepad-plus-plus-3f9a.notepad++.exe:
    // the entry whose StartupWMClass it is; else, as a launcher's game.exe or a helper has
    // none, the app's first program (the lowest --program number), so its windows join the
    // app's dock icon. A program opened once (once-…) has no entry: none, and the window
    // list names it by its title, never by a Linux app that happens to match.
    if (lower.startsWith(QLatin1String("zirah.windows."))) {
        const QString win = lower.section(u'.', 2, 2);
        if (win.isEmpty()) return nullptr;
        const AppEntry *first = nullptr;
        int firstNumber = 0;
        for (const AppEntry &e : m_entries) {
            if (e.windows != win) continue;
            if (!e.wmClass.isEmpty() && e.wmClass.compare(appId, Qt::CaseInsensitive) == 0) return &e;
            const int n = windowsProgramNumber(e);
            if (!first || n < firstNumber || (n == firstNumber && e.id < first->id)) { first = &e; firstNumber = n; }
        }
        return first;
    }
    const AppEntry *best = nullptr;
    for (const AppEntry &e : m_entries) {
        if (e.id.compare(appId, Qt::CaseInsensitive) == 0) return &e;
        if (!e.wmClass.isEmpty() && e.wmClass.compare(appId, Qt::CaseInsensitive) == 0) return &e;
        // Windows apps all start through zirah-windows: its name says nothing about the window
        if (!e.windows.isEmpty()) continue;
        const QString exe = QFileInfo(e.exec.value(0)).fileName().toLower();
        if (exe == lower) best = &e;
        else if (!best && (e.id.toLower().endsWith("." + lower) || lower.endsWith("." + e.id.toLower()))) best = &e;
    }
    return best;
}

bool Apps::launchCommand(const QStringList &command, const QString &unitHint) const
{
    if (command.isEmpty()) return false;
    // (a Store app being put back to an earlier day; a game or an X11 app on an X screen of its own)
    const QStringList argv = zirah::xscreen::wrap(zirah::readyFirst(command));
    const AppEntry *entry = byId(unitHint);
    const QStringList gameEnv = zirah::gamelaunch::environment(zirah::xscreen::flatpakApp(command).isEmpty() ? unitHint : zirah::xscreen::flatpakApp(command),
                                                               entry ? entry->categories : QStringList());
    QString unit = unitHint;
    unit.replace(QRegularExpression("[^A-Za-z0-9_.-]"), "-");
    unit = QString("app-zirah-%1-%2").arg(unit).arg(QRandomGenerator::global()->bounded(100000, 999999));
    // The person's click or key: the app, or its copy that is already open,
    // comes forward with it (src/common/activation.h)
    const QString token = zirah::launchToken();
    const QString systemdRun = QStandardPaths::findExecutable("systemd-run");
    if (!systemdRun.isEmpty()) {
        QStringList args{"--user", "--quiet", "--collect", "--same-dir",
                         "--unit=" + unit, "--slice=app.slice", "--property=ExitType=cgroup"};
        if (!token.isEmpty()) args << "--setenv=XDG_ACTIVATION_TOKEN=" + token;
        for (const QString &e : gameEnv) args << "--setenv=" + e;   // (the NVIDIA card: gamelaunch.h)
        // (the computer's log keeps this line; without it, it would name every file that's opened)
        args << "--description=" + (unitHint.isEmpty() ? argv.first().section(u'/', -1) : unitHint);
        args << "--";
        args += argv;
        QProcess p;
        p.start(systemdRun, args);
        if (p.waitForFinished(3000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) return true;
        qWarning() << "zirah-shell: systemd-run failed, starting directly:" << p.readAllStandardError();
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

bool Apps::launch(const AppEntry &app, const QStringList &extraArgs) const
{
    QStringList argv = app.exec + extraArgs;
    if (app.terminal) {
        // Terminal apps run in Zirah Terminal (foot if it's missing)
        QString term = QStandardPaths::findExecutable("zirah-terminal");
        if (term.isEmpty()) term = QStandardPaths::findExecutable("foot");
        if (!term.isEmpty()) argv = QStringList{term, term.endsWith("foot") ? "--" : "-e"} + argv;
    }
    return launchCommand(argv, app.id);
}
