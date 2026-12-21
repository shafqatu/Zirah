#include "appinfo.h"

#include <QDBusConnectionInterface>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>

#include <climits>
#include <unistd.h>

namespace portal
{
namespace
{
QHash<QString, DesktopEntry> g_entries;
qint64 g_loadedAt = 0;

// Exec= split into words; quoting as the desktop entry spec has it, field codes dropped
QStringList splitExec(const QString &line)
{
    QStringList words;
    QString word;
    bool quoted = false, any = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar c = line.at(i);
        if (quoted && c == '\\' && i + 1 < line.size()) { word += line.at(++i); continue; }
        if (c == '"') { quoted = !quoted; any = true; continue; }
        if (!quoted && c.isSpace()) {
            if (any || !word.isEmpty()) words << word;
            word.clear();
            any = false;
            continue;
        }
        word += c;
    }
    if (any || !word.isEmpty()) words << word;
    QStringList out;
    for (const QString &w : std::as_const(words))
        if (!(w.size() == 2 && w.startsWith('%'))) out << w;
    // "env VAR=value program …" runs program
    while (!out.isEmpty() && (out.first() == QLatin1String("env") || out.first().contains('='))) out.removeFirst();
    return out;
}

DesktopEntry readEntry(const QString &path, const QString &id)
{
    QFile f(path);
    DesktopEntry e;
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return e;
    const QString locale = QLocale::system().name();            // "en_GB"
    const QString lang = locale.section('_', 0, 0);              // "en"
    QString name, nameLang, nameLocale;
    bool inMain = false, hidden = false;
    QTextStream in(&f);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        if (line.startsWith('[')) { inMain = line == QLatin1String("[Desktop Entry]"); continue; }
        if (!inMain) continue;
        const int eq = line.indexOf('=');
        if (eq < 0) continue;
        const QString key = line.left(eq).trimmed();
        const QString value = line.mid(eq + 1).trimmed();
        if (key == QLatin1String("Name")) name = value;
        else if (key == QStringLiteral("Name[%1]").arg(locale)) nameLocale = value;
        else if (key == QStringLiteral("Name[%1]").arg(lang)) nameLang = value;
        else if (key == QLatin1String("Icon")) e.icon = value;
        else if (key == QLatin1String("Exec")) e.exec = splitExec(value);
        else if (key == QLatin1String("StartupWMClass")) e.wmClass = value;
        else if (key == QLatin1String("Hidden")) hidden = value == QLatin1String("true");
    }
    if (hidden || name.isEmpty()) return {};
    e.id = id;
    e.name = !nameLocale.isEmpty() ? nameLocale : (!nameLang.isEmpty() ? nameLang : name);
    return e;
}

void load()
{
    // A miss reads the folders again, at most every 30 s (apps get installed while we run)
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (g_loadedAt && now - g_loadedAt < 30) return;
    g_loadedAt = now;
    g_entries.clear();
    // The person's own folder first: their entries win, as everywhere else
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)) {
        QDirIterator it(dir, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            // Desktop ids of files in subfolders join the folder names with '-'
            QString id = QDir(dir).relativeFilePath(path);
            id.chop(8);
            id.replace('/', '-');
            if (g_entries.contains(id)) continue;
            const DesktopEntry e = readEntry(path, id);
            if (e.valid()) g_entries.insert(id, e);
        }
    }
}

DesktopEntry lookup(const QString &id)
{
    if (id.isEmpty()) return {};
    load();
    auto it = g_entries.constFind(id);
    if (it != g_entries.constEnd()) return *it;
    // Not there: maybe just installed
    g_loadedAt = 0;
    load();
    return g_entries.value(id);
}

// \x2d and friends, as systemd escapes unit names
QString unescapeUnit(const QString &s)
{
    QString out;
    for (int i = 0; i < s.size(); ++i) {
        if (s.at(i) == '\\' && i + 3 < s.size() && s.at(i + 1) == 'x') {
            bool ok = false;
            const int code = s.mid(i + 2, 2).toInt(&ok, 16);
            if (ok) { out += QChar(code); i += 3; continue; }
        }
        out += s.at(i);
    }
    return out;
}

// "firefox-esr-123456" → "firefox-esr": Zirah's launcher ends unit names with a random number
QString withoutNumberSuffix(const QString &id)
{
    static const QRegularExpression suffix(QStringLiteral("^(.+)-[0-9]+$"));
    const auto m = suffix.match(id);
    return m.hasMatch() ? m.captured(1) : QString();
}
}

DesktopEntry DesktopEntries::byId(const QString &id)
{
    QString clean = id;
    if (clean.endsWith(QLatin1String(".desktop"))) clean.chop(8);
    return lookup(clean);
}

DesktopEntry DesktopEntries::forWindow(const QString &waylandAppId)
{
    if (waylandAppId.isEmpty()) return {};
    if (DesktopEntry e = lookup(waylandAppId); e.valid()) return e;
    const QString lower = waylandAppId.toLower();
    DesktopEntry best;
    for (const DesktopEntry &e : std::as_const(g_entries)) {
        if (e.id.compare(waylandAppId, Qt::CaseInsensitive) == 0) return e;
        if (!e.wmClass.isEmpty() && e.wmClass.compare(waylandAppId, Qt::CaseInsensitive) == 0) return e;
        const QString exe = e.exec.isEmpty() ? QString() : QFileInfo(e.exec.first()).fileName().toLower();
        if (exe == lower) best = e;
        else if (!best.valid() && (e.id.toLower().endsWith('.' + lower) || lower.endsWith('.' + e.id.toLower()))) best = e;
    }
    return best;
}

void DesktopEntries::reload()
{
    g_loadedAt = 0;
}

QString senderFromHandle(const QString &handle)
{
    // /org/freedesktop/portal/desktop/{request,session}/<sender>/<token>, where
    // <sender> is the unique name without ':' and with '.' turned into '_'
    static const QRegularExpression re(QStringLiteral("^/org/freedesktop/portal/desktop/(?:request|session)/([0-9_]+)/[A-Za-z0-9_]+$"));
    const auto m = re.match(handle);
    if (!m.hasMatch()) return {};
    QString s = m.captured(1);
    s.replace('_', '.');
    return ':' + s;
}

int pidOfBusName(const QDBusConnection &bus, const QString &name)
{
    if (name.isEmpty() || !bus.interface()) return 0;
    const QDBusReply<uint> pid = bus.interface()->servicePid(name);
    return pid.isValid() ? int(pid.value()) : 0;
}

QString exeOfPid(int pid)
{
    if (pid <= 0) return {};
    char buf[PATH_MAX];
    const QByteArray link = "/proc/" + QByteArray::number(pid) + "/exe";
    const ssize_t n = ::readlink(link.constData(), buf, sizeof buf - 1);
    if (n <= 0) return {};
    QString exe = QString::fromLocal8Bit(buf, int(n));
    if (exe.endsWith(QLatin1String(" (deleted)"))) exe.chop(10);   // updated while running: still that program
    return exe;
}

QString unitOfPid(int pid)
{
    if (pid <= 0) return {};
    QFile f(QStringLiteral("/proc/%1/cgroup").arg(pid));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    // cgroup v2: one line "0::/user.slice/…/app.slice/app-zirah-foo-123456.service[/sub]"
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (!line.startsWith("0::")) continue;
        const QStringList parts = QString::fromUtf8(line.mid(3)).split('/', Qt::SkipEmptyParts);
        for (auto it = parts.crbegin(); it != parts.crend(); ++it)
            if (it->endsWith(QLatin1String(".service")) || it->endsWith(QLatin1String(".scope"))) return *it;
    }
    return {};
}

QString appIdFromUnit(const QString &unit)
{
    // The same rules as xdg-desktop-portal (app[-<launcher>]-<id>-<random>.scope,
    // app[-<launcher>]-<id>[@<random>].service), plus Zirah's own launcher,
    // which names services app-zirah-<id>-<random>.service
    static const QRegularExpression zirah(QStringLiteral("^app-zirah-(.+)-[0-9]+\\.service$"));
    static const QRegularExpression scope(QStringLiteral("^app-(?:[[:alnum:]]+\\-)?(.+?)(?:\\-[[:alnum:]]*)(?:\\.scope|\\.slice)$"));
    static const QRegularExpression service(QStringLiteral("^app-(?:[[:alnum:]]+\\-)?(.+?)(?:@[[:alnum:]]*|\\-autostart)?\\.service$"));
    for (const QRegularExpression *re : {&zirah, &scope, &service}) {
        const auto m = re->match(unit);
        if (m.hasMatch()) return unescapeUnit(m.captured(1));
    }
    return {};
}

namespace
{
// The app behind a process: appId if the caller knows it, else its unit, else its program
AppInfo identify(const QString &appId, int pid)
{
    AppInfo a;
    a.pid = pid;
    a.exe = exeOfPid(a.pid);

    QString given = appId;
    if (given.endsWith(QLatin1String(".desktop"))) given.chop(8);
    DesktopEntry e;
    if (!given.isEmpty()) {
        e = DesktopEntries::byId(given);
        if (!e.valid()) e = DesktopEntries::byId(withoutNumberSuffix(given));
    } else if (a.pid > 0) {
        // Outside a sandbox xdg-desktop-portal often knows no id: read the unit ourselves,
        // then fall back to the app whose Exec is this program
        const QString fromUnit = appIdFromUnit(unitOfPid(a.pid));
        if (!fromUnit.isEmpty()) {
            e = DesktopEntries::byId(fromUnit);
            if (!e.valid()) e = DesktopEntries::byId(withoutNumberSuffix(fromUnit));
        }
        if (!e.valid() && !a.exe.isEmpty()) {
            const DesktopEntry byExe = DesktopEntries::forWindow(QFileInfo(a.exe).fileName());
            // Only when the entry really starts this program
            if (byExe.valid() && !byExe.exec.isEmpty() && QFileInfo(byExe.exec.first()).fileName() == QFileInfo(a.exe).fileName())
                e = byExe;
        }
    }

    if (e.valid()) {
        a.id = e.id;
        a.key = e.id;
        a.name = e.name;
        a.icon = e.icon;
    } else if (!given.isEmpty()) {
        a.key = given;
        a.name = given.section('.', -1);        // "com.example.Meetly" → "Meetly"
        a.icon = given;
    } else if (!a.exe.isEmpty()) {
        a.key = a.exe;
        a.name = QFileInfo(a.exe).fileName();
    }
    return a;
}
}

AppInfo identifyApp(const QString &appId, const QString &handle, const QDBusConnection &bus)
{
    const QString busName = senderFromHandle(handle);
    AppInfo a = identify(appId, pidOfBusName(bus, busName));
    a.busName = busName;
    return a;
}

AppInfo identifyProcess(int pid)
{
    return identify(QString(), pid);
}
}
