#include "chromiumflags.h"
#include "storeentry.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace zirah::chromium {
namespace {

// Chromium-family browsers on Flathub and the flags file their wrapper
// (Flathub's "cobalt") reads from ~/.var/app/ID/config/
struct Browser { const char *id; const char *flagsFile; };
const Browser kBrowsers[] = {
    {"org.chromium.Chromium", "chromium-flags.conf"},
    {"io.github.ungoogled_software.ungoogled_chromium", "chromium-flags.conf"},
    {"com.google.Chrome", "chrome-flags.conf"},
    {"com.google.ChromeDev", "chrome-dev-flags.conf"},
    {"com.brave.Browser", "brave-flags.conf"},
    {"com.microsoft.Edge", "edge-flags.conf"},
    {"com.microsoft.EdgeDev", "edge-dev-flags.conf"},
};

const char *kMarkerKey = "X-Zirah-Wayland-Switches";
const char *kSourceKey = "X-Zirah-Wayland-Source";

QString home() { return QDir::homePath(); }
QString userApps() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/applications"); }

// The name a switch is known by, and the one that says the opposite
QString nameOf(const QString &sw) { return sw.section(QLatin1Char('='), 0, 0); }
QString oppositeOf(const QString &name)
{
    if (name == QLatin1String("--enable-wayland-ime")) return QStringLiteral("--disable-wayland-ime");
    if (name == QLatin1String("--ozone-platform-hint")) return QStringLiteral("--ozone-platform");
    return {};
}
bool hasSwitch(const QString &text, const QString &sw)
{
    const QString name = nameOf(sw), opposite = oppositeOf(name);
    const QString names = QRegularExpression::escape(name) + (opposite.isEmpty() ? QString() : QLatin1Char('|') + QRegularExpression::escape(opposite));
    const QRegularExpression re(QStringLiteral("(^|\\s|\")(%1)(=|\\s|\"|$)").arg(names));
    return re.match(text).hasMatch();
}

// A desktop entry's Exec value split on spaces outside quotes
QStringList tokens(const QString &exec)
{
    QStringList out;
    QString cur;
    bool quoted = false;
    for (int i = 0; i < exec.size(); ++i) {
        const QChar c = exec.at(i);
        if (c == QLatin1Char('"') && (i == 0 || exec.at(i - 1) != QLatin1Char('\\'))) quoted = !quoted;
        if (c == QLatin1Char(' ') && !quoted) {
            if (!cur.isEmpty()) out << cur;
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.isEmpty()) out << cur;
    return out;
}

QString unquote(QString t)
{
    if (t.size() >= 2 && t.startsWith(QLatin1Char('"')) && t.endsWith(QLatin1Char('"'))) t = t.mid(1, t.size() - 2);
    return t;
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

bool writeAll(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(data);
    return f.commit();
}

// Every Exec= line of a desktop entry with the switches after @p anchor;
// @p marker added to [Desktop Entry] (and the source's hash) when given
QByteArray editEntry(const QByteArray &text, const QString &anchor, const QString &marker, const QString &sourceHash, bool *changed)
{
    QStringList lines = QString::fromUtf8(text).split(QLatin1Char('\n'));
    bool any = false;
    for (QString &line : lines) {
        if (!line.startsWith(QLatin1String("Exec="))) continue;
        const QString value = line.mid(5);
        const QString edited = withSwitches(value, anchor);
        if (edited != value) {
            line = QStringLiteral("Exec=") + edited;
            any = true;
        }
    }
    if (!marker.isEmpty()) {
        // Drop old markers, then put the new ones under [Desktop Entry]
        lines.removeIf([](const QString &l) { return l.startsWith(QLatin1String(kMarkerKey)) || l.startsWith(QLatin1String(kSourceKey)); });
        const int at = lines.indexOf(QStringLiteral("[Desktop Entry]"));
        if (at >= 0) {
            QStringList add{QString::fromLatin1(kMarkerKey) + QLatin1Char('=') + marker};
            if (!sourceHash.isEmpty()) add << QString::fromLatin1(kSourceKey) + QLatin1Char('=') + sourceHash;
            for (int i = 0; i < add.size(); ++i) lines.insert(at + 1 + i, add.at(i));
        }
    }
    if (changed) *changed = any;
    return lines.join(QLatin1Char('\n')).toUtf8();
}

QString markerIn(const QByteArray &text)
{
    for (const QString &l : QString::fromUtf8(text).split(QLatin1Char('\n')))
        if (l.startsWith(QLatin1String(kMarkerKey) + QLatin1Char('='))) return l.section(QLatin1Char('='), 1);
    return {};
}
QString sourceIn(const QByteArray &text)
{
    for (const QString &l : QString::fromUtf8(text).split(QLatin1Char('\n')))
        if (l.startsWith(QLatin1String(kSourceKey) + QLatin1Char('='))) return l.section(QLatin1Char('='), 1);
    return {};
}

// A Flatpak's metadata, the bits wanted here
struct Deploy { QString dir, commit; QStringList sockets; QString base; bool found = false; };
Deploy deployOf(const QString &appId)
{
    Deploy d;
    for (const QString &root : {QStringLiteral("/var/lib/flatpak/app"), home() + QStringLiteral("/.local/share/flatpak/app")}) {
        const QFileInfo active(root + QLatin1Char('/') + appId + QStringLiteral("/current/active"));
        if (!active.exists()) continue;
        d.found = true;
        d.dir = active.canonicalFilePath();
        d.commit = QFileInfo(active.absoluteFilePath()).symLinkTarget();
        if (d.commit.isEmpty()) d.commit = d.dir;
        QString group;
        for (const QString &raw : QString::fromUtf8(readAll(active.absoluteFilePath() + QStringLiteral("/metadata"))).split(QLatin1Char('\n'))) {
            const QString l = raw.trimmed();
            if (l.startsWith(QLatin1Char('['))) group = l;
            else if (group == QLatin1String("[Context]") && l.startsWith(QLatin1String("sockets=")))
                d.sockets = l.mid(8).split(QLatin1Char(';'), Qt::SkipEmptyParts);
            else if (group == QLatin1String("[Application]") && l.startsWith(QLatin1String("base=")))
                d.base = l.mid(5);
        }
        break;
    }
    return d;
}

// What was found about each app, by its deployed commit, so a login doesn't
// look through every app's files again
QString cachePath() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/chromium-apps.json"); }

bool chromiumApp(const QString &appId, const Deploy &d, QJsonObject *cache)
{
    for (const Browser &b : kBrowsers)
        if (appId == QLatin1String(b.id)) return true;
    if (d.base.contains(QLatin1String("org.electronjs.Electron2.BaseApp")) || d.base.contains(QLatin1String("org.chromium.Chromium.BaseApp")))
        return true;
    if (cache) {
        const QJsonObject c = cache->value(appId).toObject();
        if (c.value(QStringLiteral("commit")).toString() == d.commit) return c.value(QStringLiteral("chromium")).toBool();
    }
    const bool found = folderLooksChromium(d.dir + QStringLiteral("/files"));
    if (cache) cache->insert(appId, QJsonObject{{"commit", d.commit}, {"chromium", found}});
    return found;
}

int run(const QStringList &args)
{
    QProcess p;
    p.start(QStringLiteral("flatpak"), args);
    if (!p.waitForFinished(15000)) {
        p.kill();
        return -1;
    }
    return p.exitCode();
}

void applyTo(const QString &appId, QJsonObject *cache)
{
    if (appId.isEmpty() || appId.contains(QLatin1Char('/'))) return;
    const Deploy d = deployOf(appId);
    if (!d.found || !chromiumApp(appId, d, cache)) return;

    // 1. The browser's own flags file
    for (const Browser &b : kBrowsers)
        if (appId == QLatin1String(b.id))
            addToFlagsFile(home() + QStringLiteral("/.var/app/") + appId + QStringLiteral("/config/") + QString::fromLatin1(b.flagsFile));

    // 2. Its desktop entries, as the person's own, with the switches
    for (const QString &exports : {QStringLiteral("/var/lib/flatpak/exports/share/applications"),
                                   home() + QStringLiteral("/.local/share/flatpak/exports/share/applications")}) {
        for (const QFileInfo &fi : QDir(exports).entryInfoList({appId + QStringLiteral("*.desktop")}, QDir::Files)) {
            const QByteArray source = readAll(fi.filePath());
            const QRegularExpression ours(QStringLiteral("^X-Flatpak=%1\\s*$").arg(QRegularExpression::escape(appId)),
                                          QRegularExpression::MultilineOption);
            if (!ours.match(QString::fromUtf8(source)).hasMatch()) continue;
            const QString hash = QString::fromLatin1(QCryptographicHash::hash(source, QCryptographicHash::Sha1).toHex().left(16));
            const QString target = userApps() + QLatin1Char('/') + fi.fileName();
            const QByteArray mine = readAll(target);
            bool changed = false;
            if (mine.isEmpty() || markerIn(mine) == QLatin1String("made")) {
                // Zirah's copy: made again when the app's entry changed
                if (!mine.isEmpty() && sourceIn(mine) == hash) continue;
                writeAll(target, editEntry(source, appId, QStringLiteral("made"), hash, &changed));
            } else {
                // The person's own: only the missing switches added
                const QByteArray edited = editEntry(mine, appId, QString(), QString(), &changed);
                if (changed) writeAll(target, editEntry(edited, appId, QStringLiteral("added"), QString(), nullptr));
            }
        }
    }

    // 3. Wayland for an app that asks only for X11 (there is no X11 here)
    if (!d.sockets.contains(QLatin1String("wayland"))) {
        const QByteArray over = readAll(home() + QStringLiteral("/.local/share/flatpak/overrides/") + appId);
        if (!over.contains("wayland")) run({QStringLiteral("override"), QStringLiteral("--user"), QStringLiteral("--socket=wayland"), appId});
    }
}

}   // namespace

QStringList switches()
{
    return {QStringLiteral("--ozone-platform-hint=auto"), QStringLiteral("--enable-wayland-ime"),
            QStringLiteral("--wayland-text-input-version=3")};
}

QString withSwitches(const QString &exec, const QString &anchor)
{
    QStringList t = tokens(exec);
    int at = -1;
    for (int i = 0; i < t.size(); ++i) {
        const QString tok = unquote(t.at(i));
        if (tok == anchor || QFileInfo(tok).fileName() == anchor) { at = i; break; }
    }
    if (at < 0) return exec;
    QStringList add;
    for (const QString &sw : switches())
        if (!hasSwitch(exec, sw)) add << sw;
    if (add.isEmpty()) return exec;
    for (int i = 0; i < add.size(); ++i) t.insert(at + 1 + i, add.at(i));
    return t.join(QLatin1Char(' '));
}

bool addToFlagsFile(const QString &path)
{
    const QString text = QString::fromUtf8(readAll(path));
    QString body;
    for (const QString &l : text.split(QLatin1Char('\n')))
        if (!l.trimmed().startsWith(QLatin1Char('#'))) body += l + QLatin1Char(' ');
    QStringList add;
    for (const QString &sw : switches())
        if (!hasSwitch(body, sw)) add << sw;
    if (add.isEmpty()) return false;
    QString out = text;
    if (!out.isEmpty() && !out.endsWith(QLatin1Char('\n'))) out += QLatin1Char('\n');
    if (!text.contains(QLatin1String("Zirah")))
        out += QStringLiteral("# Added by Zirah: Wayland, and typing through Fcitx (text-input-v3). Your own lines stay.\n");
    out += add.join(QLatin1Char('\n')) + QLatin1Char('\n');
    return writeAll(path, out.toUtf8());
}

bool folderLooksChromium(const QString &dir, int depth)
{
    static const QStringList names{QStringLiteral("chrome-sandbox"), QStringLiteral("app.asar"), QStringLiteral("libcef.so"),
                                   QStringLiteral("chrome_crashpad_handler")};
    QStringList level{dir};
    int seen = 0;
    for (int d = 0; d <= depth && !level.isEmpty(); ++d) {
        QStringList next;
        for (const QString &folder : level) {
            for (const QFileInfo &fi : QDir(folder).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System)) {
                if (++seen > 40000) return false;
                if (names.contains(fi.fileName())) return true;
                if (fi.isDir() && !fi.isSymLink()) next << fi.filePath();
            }
        }
        level = next;
    }
    return false;
}

bool commandLooksChromium(const QString &exec)
{
    QStringList t = tokens(exec);
    // A box's entry: "zirah-box run BOX program …"
    if (t.size() > 3 && unquote(t.at(0)) == QLatin1String("zirah-box") && t.at(1) == QLatin1String("run")) t = t.mid(3);
    if (t.isEmpty()) return false;
    static const QRegularExpression known(QStringLiteral(
        "^(google-chrome.*|chrome|chromium.*|brave.*|microsoft-edge.*|msedge|vivaldi.*|opera.*|code|code-insiders|codium|cursor|"
        "electron[0-9]*|discord.*|slack|signal-desktop.*|obsidian|teams-for-linux|element-desktop|1password|bitwarden|joplin.*|notion.*)$"));
    return known.match(QFileInfo(unquote(t.first())).fileName()).hasMatch();
}

void applyToFlatpak(const QString &appId)
{
    QJsonObject cache = QJsonDocument::fromJson(readAll(cachePath())).object();
    applyTo(appId, &cache);
    writeAll(cachePath(), QJsonDocument(cache).toJson(QJsonDocument::Compact));
}

void forgetGone()
{
    static const QRegularExpression store(QStringLiteral("^X-Flatpak=\\S+\\s*$"), QRegularExpression::MultilineOption);
    for (const QFileInfo &fi : QDir(userApps()).entryInfoList({QStringLiteral("*.desktop")}, QDir::Files)) {
        if (!zirah::storeEntry(fi.fileName()).isEmpty()) continue;
        const QByteArray text = readAll(fi.filePath());
        if (markerIn(text) == QLatin1String("made") && store.match(QString::fromUtf8(text)).hasMatch()) QFile::remove(fi.filePath());
    }
}

void sweep()
{
    forgetGone();

    // Every Flatpak: Electron picks Wayland by itself (before Electron 38)
    const QByteArray global = readAll(home() + QStringLiteral("/.local/share/flatpak/overrides/global"));
    if (!global.contains("ELECTRON_OZONE_PLATFORM_HINT") && QFileInfo::exists(QStringLiteral("/usr/bin/flatpak")))
        run({QStringLiteral("override"), QStringLiteral("--user"), QStringLiteral("--env=ELECTRON_OZONE_PLATFORM_HINT=auto")});

    QJsonObject cache = QJsonDocument::fromJson(readAll(cachePath())).object();
    for (const QString &root : {QStringLiteral("/var/lib/flatpak/app"), home() + QStringLiteral("/.local/share/flatpak/app")})
        for (const QString &id : QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) applyTo(id, &cache);
    writeAll(cachePath(), QJsonDocument(cache).toJson(QJsonDocument::Compact));

    // Apps exported from a box before Zirah added the switches there
    for (const QFileInfo &fi : QDir(userApps()).entryInfoList({QStringLiteral("zirah-box-*.desktop")}, QDir::Files)) {
        const QByteArray text = readAll(fi.filePath());
        if (!markerIn(text).isEmpty()) continue;
        QString exec;
        for (const QString &l : QString::fromUtf8(text).split(QLatin1Char('\n')))
            if (l.startsWith(QLatin1String("Exec="))) { exec = l.mid(5); break; }
        if (!commandLooksChromium(exec)) continue;
        const QStringList t = tokens(exec);
        if (t.size() < 4) continue;
        bool changed = false;
        const QByteArray edited = editEntry(text, unquote(t.at(3)), QStringLiteral("made"), QString(), &changed);
        if (changed) writeAll(fi.filePath(), edited);
    }
}

}   // namespace zirah::chromium
