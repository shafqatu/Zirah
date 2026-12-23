#include "terminalapp.h"
#include "fullframes.h"
#include "lookupword.h"
#include "opener.h"
#include "shopbox.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSet>
#include <QSysInfo>
#include <QMimeDatabase>
#include <QDBusPendingCallWatcher>
#include <QUrl>

#include <cerrno>
#include <csignal>

namespace
{
QQmlApplicationEngine *s_engine = nullptr;
}

TerminalApp::TerminalApp(QObject *parent)
    : QObject(parent),
      m_settings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/zirah/terminal.conf",
                 QSettings::IniFormat)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("ActionInvoked"), this,
                SLOT(onNotificationAction(uint, QString)));
}

TerminalApp *TerminalApp::instance()
{
    static TerminalApp *app = new TerminalApp(qApp);
    return app;
}

TerminalApp *TerminalApp::create(QQmlEngine *, QJSEngine *)
{
    TerminalApp *app = instance();
    QJSEngine::setObjectOwnership(app, QJSEngine::CppOwnership);
    return app;
}

void TerminalApp::setEngine(QQmlApplicationEngine *engine) { s_engine = engine; }

int TerminalApp::zoom() const { return qBound(50, m_settings.value("view/zoom", 100).toInt(), 300); }
void TerminalApp::setZoom(int percent)
{
    m_settings.setValue("view/zoom", qBound(50, percent, 300));
    emit settingsChanged();
}

void TerminalApp::setValue(const QString &key, const QVariant &value)
{
    if (m_settings.value(key) == value) return;
    m_settings.setValue(key, value);
    emit settingsChanged();
}

QString TerminalApp::scheme() const { return m_settings.value("look/scheme").toString(); }
void TerminalApp::setScheme(const QString &name) { setValue("look/scheme", name.left(64)); }
bool TerminalApp::pairOn() const { return m_settings.value("look/pair", false).toBool(); }
void TerminalApp::setPairOn(bool on) { setValue("look/pair", on); }
QString TerminalApp::dayScheme() const { return m_settings.value("look/day", QStringLiteral("Paper")).toString(); }
void TerminalApp::setDayScheme(const QString &name) { setValue("look/day", name.left(64)); }
QString TerminalApp::nightScheme() const { return m_settings.value("look/night", QStringLiteral("Vault Night")).toString(); }
void TerminalApp::setNightScheme(const QString &name) { setValue("look/night", name.left(64)); }
QString TerminalApp::fontFamily() const { return m_settings.value("type/family").toString(); }
void TerminalApp::setFontFamily(const QString &family) { setValue("type/family", family.left(128)); }
int TerminalApp::fontSize() const
{
    const int px = m_settings.value("type/size", 0).toInt();
    return px == 0 ? 0 : qBound(8, px, 40);
}
void TerminalApp::setFontSize(int px) { setValue("type/size", px == 0 ? 0 : qBound(8, px, 40)); }
QString TerminalApp::cursorShape() const
{
    const QString s = m_settings.value("cursor/shape").toString();
    return (s == "block" || s == "beam" || s == "underline") ? s : QString();
}
void TerminalApp::setCursorShape(const QString &shape) { setValue("cursor/shape", shape); }
bool TerminalApp::cursorBlink() const { return m_settings.value("cursor/blink", true).toBool(); }
void TerminalApp::setCursorBlink(bool on) { setValue("cursor/blink", on); }
int TerminalApp::scrollbackLines() const { return qBound(1000, m_settings.value("history/lines", 10000).toInt(), 100000); }
void TerminalApp::setScrollbackLines(int lines) { setValue("history/lines", qBound(1000, lines, 100000)); }
QString TerminalApp::bell() const
{
    const QString b = m_settings.value("bell/mode", QStringLiteral("flash")).toString();
    return (b == "sound" || b == "off") ? b : QStringLiteral("flash");
}
void TerminalApp::setBell(const QString &mode) { setValue("bell/mode", mode); }

QStringList TerminalApp::monoFonts() const
{
    QStringList out;
    for (const QString &family : QFontDatabase::families())
        if (QFontDatabase::isFixedPitch(family) && !QFontDatabase::isPrivateFamily(family)) out << family;
    out.removeDuplicates();
    out.sort(Qt::CaseInsensitive);
    return out;
}

// ---- Commands -------------------------------------------------------------------------
// Saved in terminal.conf as JSON. The Commands button only types a command in
// (the person presses Enter), so nothing saved here ever runs by itself.

QVariantList TerminalApp::commands() const
{
    QVariantList out;
    const QJsonArray a = QJsonDocument::fromJson(m_settings.value("commands/list").toByteArray()).array();
    for (const QJsonValue &v : a) {
        const QJsonObject o = v.toObject();
        const QString command = o.value("command").toString();
        if (command.trimmed().isEmpty()) continue;
        out << QVariantMap{{"name", o.value("name").toString()}, {"command", command}};
    }
    return out;
}

void TerminalApp::saveCommand(const QString &name, const QString &command)
{
    // One line: a newline would run it as it's typed in
    QString cmd = command;
    cmd.replace(QRegularExpression(QStringLiteral("[\r\n]+")), QStringLiteral(" "));
    // and no control characters (an escape could press keys of its own)
    cmd.removeIf([](QChar c) { return c.category() == QChar::Other_Control; });
    cmd = cmd.trimmed().left(2000);
    if (cmd.isEmpty()) return;
    const QString label = name.simplified().isEmpty() ? cmd.left(40) : name.simplified().left(80);
    QJsonArray a = QJsonDocument::fromJson(m_settings.value("commands/list").toByteArray()).array();
    bool replaced = false;
    for (int i = 0; i < a.size(); ++i)
        if (a.at(i).toObject().value("name").toString() == label) {
            a.replace(i, QJsonObject{{"name", label}, {"command", cmd}});
            replaced = true;
        }
    if (!replaced) a.append(QJsonObject{{"name", label}, {"command", cmd}});
    while (a.size() > 100) a.removeFirst();
    m_settings.setValue("commands/list", QJsonDocument(a).toJson(QJsonDocument::Compact));
    emit commandsChanged();
}

void TerminalApp::removeCommand(int index)
{
    QJsonArray a = QJsonDocument::fromJson(m_settings.value("commands/list").toByteArray()).array();
    if (index < 0 || index >= a.size()) return;
    a.removeAt(index);
    m_settings.setValue("commands/list", QJsonDocument(a).toJson(QJsonDocument::Compact));
    emit commandsChanged();
}

QString TerminalApp::lastCommand() const
{
    // zsh writes each command as it's run (INC_APPEND_HISTORY in Zirah's
    // zshrc), as ": <time>:<seconds>;command" with non-ASCII bytes "metafied"
    for (const QString &name : {QStringLiteral(".zsh_history"), QStringLiteral(".bash_history")}) {
        QFile f(QDir::homePath() + "/" + name);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const qint64 size = f.size();
        if (size > 64 * 1024) f.seek(size - 64 * 1024);
        const QByteArray raw = f.readAll();
        QByteArray plain;
        plain.reserve(raw.size());
        for (qsizetype i = 0; i < raw.size(); ++i) {
            if (uchar(raw.at(i)) == 0x83 && i + 1 < raw.size()) plain += char(raw.at(++i) ^ 32);
            else plain += raw.at(i);
        }
        const QList<QByteArray> lines = plain.split('\n');
        for (qsizetype i = lines.size() - 1; i >= 0; --i) {
            QString line = QString::fromUtf8(lines.at(i)).trimmed();
            if (line.startsWith(QLatin1String(": "))) {
                const qsizetype semi = line.indexOf(';');
                line = semi >= 0 ? line.mid(semi + 1).trimmed() : QString();
            }
            if (line.isEmpty() || line.startsWith('#') || line.endsWith('\\')) continue;
            line.removeIf([](QChar c) { return c.category() == QChar::Other_Control; });
            return line.left(2000);
        }
    }
    return {};
}

namespace
{
// Host lines of one ssh config file, following Include (one level deep, as
// ~/.ssh/config.d/* usually is)
void readSshConfig(const QString &path, int depth, QStringList &names, QHash<QString, QString> &users)
{
    QFile f(path);
    if (depth > 2 || !f.open(QIODevice::ReadOnly) || f.size() > 1024 * 1024) return;
    const QString sshDir = QDir::homePath() + "/.ssh";
    QStringList current;
    for (const QByteArray &raw : f.readAll().split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        const QStringList parts = line.split(QRegularExpression(QStringLiteral("[\\s=]+")), Qt::SkipEmptyParts);
        if (parts.size() < 2) continue;
        const QString key = parts.first().toLower();
        if (key == "host") {
            current.clear();
            for (const QString &n : parts.mid(1))
                if (!n.contains('*') && !n.contains('?') && !n.startsWith('!')) { current << n; if (!names.contains(n)) names << n; }
        } else if (key == "match") {
            current.clear();
        } else if (key == "user") {
            for (const QString &n : std::as_const(current)) if (!users.contains(n)) users.insert(n, parts.at(1));
        } else if (key == "include") {
            for (QString pattern : parts.mid(1)) {
                if (pattern.startsWith("~/")) pattern = QDir::homePath() + pattern.mid(1);
                else if (!pattern.startsWith('/')) pattern = sshDir + "/" + pattern;
                const QFileInfo pi(pattern);
                QDir dir(pi.path());
                const QStringList hits = dir.entryList({pi.fileName()}, QDir::Files | QDir::Readable, QDir::Name);
                for (const QString &h : hits) readSshConfig(dir.filePath(h), depth + 1, names, users);
            }
        }
    }
}
}

QVariantList TerminalApp::sshHosts() const
{
    QStringList names;
    QHash<QString, QString> users;
    readSshConfig(QDir::homePath() + "/.ssh/config", 0, names, users);
    QVariantList out;
    for (const QString &n : std::as_const(names)) {
        // Names go into a command line: plain host names only
        if (!QRegularExpression(QStringLiteral("^[A-Za-z0-9._@:-]+$")).match(n).hasMatch()) continue;
        out << QVariantMap{{"name", n}, {"detail", users.contains(n) ? users.value(n) + "@" + n : n}};
        if (out.size() >= 50) break;
    }
    return out;
}

void TerminalApp::openInFiles(const QString &folder) const
{
    const QString dir = QFileInfo(folder).isDir() ? folder : QDir::homePath();
    const QString files = QStandardPaths::findExecutable(QStringLiteral("zirah-files"));
    if (!files.isEmpty()) QProcess::startDetached(files, {dir});
}

void TerminalApp::ringBell()
{
    if (m_lastBell.isValid() && m_lastBell.elapsed() < 400) return;
    m_lastBell.start();
    const QString player = QStandardPaths::findExecutable(QStringLiteral("pw-play"));
    QString file = QStringLiteral("/usr/share/sounds/freedesktop/stereo/bell.oga");
    if (!QFileInfo::exists(file)) file = QStringLiteral("/usr/share/sounds/freedesktop/stereo/dialog-information.oga");
    if (!player.isEmpty() && QFileInfo::exists(file)) QProcess::startDetached(player, {file});
}

void TerminalApp::newWindow(const QString &directory, const QStringList &command, const QVariantMap &restore)
{
    if (!s_engine) return;
    QVariantMap start{{"startDirectory", directory}, {"startCommand", command}};
    if (!restore.isEmpty()) start.insert("restore", restore);
    s_engine->setInitialProperties(start);
    s_engine->loadFromModule("Zirah.Terminal", "Main");
    if (s_engine->rootObjects().isEmpty()) return;
    auto *w = qobject_cast<QQuickWindow *>(s_engine->rootObjects().constLast());
    if (!w) return;
    zirah::paintWholeFrames(w);
    // A closed window is gone for good (its tabs' programs have stopped)
    connect(w, &QWindow::visibleChanged, w, [w](bool visible) { if (!visible) w->deleteLater(); });
}

QString TerminalApp::displayPath(const QString &path) const
{
    const QString home = QDir::homePath();
    if (path == home) return QStringLiteral("~");
    if (path.startsWith(home + "/")) return "~" + path.mid(home.size());
    return path;
}

QString TerminalApp::homePath() const { return QDir::homePath(); }
QString TerminalApp::lookUpWord(const QString &selection) const { return zirah::lookUpWord(selection); }
void TerminalApp::lookUp(const QString &selection) const { zirah::lookUp(selection); }

// ---- 0.9.6: looks ----------------------------------------------------------------------

namespace
{
QString oneOf(const QString &v, std::initializer_list<const char *> allowed, const QString &fallback = QString())
{
    for (const char *a : allowed) if (v == QLatin1String(a)) return v;
    return fallback;
}

bool isColour(const QString &c) { return QRegularExpression(QStringLiteral("^#[0-9A-Fa-f]{6}$")).match(c).hasMatch(); }

// A scheme as kept: the colours checked, the name one plain line
QJsonObject cleanScheme(const QVariantMap &in)
{
    QString name = in.value("name").toString().simplified().left(40);
    name.removeIf([](QChar c) { return c.category() == QChar::Other_Control; });
    const QVariantList pal = in.value("palette").toList();
    if (name.isEmpty() || pal.size() < 16) return {};
    QJsonArray palette;
    for (int i = 0; i < 16; ++i) {
        const QString c = pal.at(i).toString();
        if (!isColour(c)) return {};
        palette.append(c.toUpper());
    }
    QJsonObject o{{"name", name}, {"palette", palette},
                  {"kind", in.value("kind").toString() == QLatin1String("light") ? "light" : "dark"},
                  {"from", oneOf(in.value("from").toString(), {"own", "wallpaper", "file"}, QStringLiteral("own"))}};
    for (const char *key : {"bg", "fg", "cursor", "selection"}) {
        const QString c = in.value(key).toString();
        if (!isColour(c)) return {};
        o.insert(key, c.toUpper());
    }
    const QString st = in.value("selectionText").toString();
    o.insert("selectionText", isColour(st) ? st.toUpper() : QString());
    return o;
}

QJsonArray jsonList(const QSettings &s, const char *key)
{
    return QJsonDocument::fromJson(s.value(key).toByteArray()).array();
}
}

QString TerminalApp::background() const
{
    return oneOf(m_settings.value("look/background").toString(), {"plain", "see-through", "wallpaper", "picture", "gradient"});
}
void TerminalApp::setBackground(const QString &mode)
{
    setValue("look/background", oneOf(mode, {"plain", "see-through", "wallpaper", "picture", "gradient"}));
}
QString TerminalApp::picture() const { return m_settings.value("look/picture").toString(); }
void TerminalApp::setPicture(const QString &path) { setValue("look/picture", path.left(4096)); }
int TerminalApp::pictureFade() const { return qBound(0, m_settings.value("look/fade", 58).toInt(), 90); }
void TerminalApp::setPictureFade(int percent) { setValue("look/fade", qBound(0, percent, 90)); }
int TerminalApp::pictureSoften() const { return qBound(0, m_settings.value("look/soften", 3).toInt(), 20); }
void TerminalApp::setPictureSoften(int px) { setValue("look/soften", qBound(0, px, 20)); }
QString TerminalApp::pictureFit() const { return oneOf(m_settings.value("look/fit").toString(), {"fill", "fit", "centre", "tile"}, QStringLiteral("fill")); }
void TerminalApp::setPictureFit(const QString &fit) { setValue("look/fit", oneOf(fit, {"fill", "fit", "centre", "tile"}, QStringLiteral("fill"))); }

QVariantList TerminalApp::ownSchemes() const
{
    QVariantList out;
    for (const QJsonValue &v : jsonList(m_settings, "look/own")) {
        const QJsonObject o = cleanScheme(v.toObject().toVariantMap());
        if (!o.isEmpty()) out << o.toVariantMap();
    }
    return out;
}

void TerminalApp::saveScheme(const QVariantMap &made, const QString &oldName)
{
    const QJsonObject o = cleanScheme(made);
    if (o.isEmpty()) return;
    const QString name = o.value("name").toString();
    QJsonArray a = jsonList(m_settings, "look/own"), out;
    bool placed = false;
    for (const QJsonValue &v : std::as_const(a)) {
        const QString n = v.toObject().value("name").toString();
        if (n == name || (!oldName.isEmpty() && n == oldName)) {
            if (!placed) out.append(o);
            placed = true;
        } else {
            out.append(v);
        }
    }
    if (!placed) out.append(o);
    while (out.size() > 60) out.removeFirst();
    m_settings.setValue("look/own", QJsonDocument(out).toJson(QJsonDocument::Compact));
    // A renamed scheme in use stays in use
    if (!oldName.isEmpty() && oldName != name) {
        if (scheme() == oldName) setScheme(name);
        if (dayScheme() == oldName) setDayScheme(name);
        if (nightScheme() == oldName) setNightScheme(name);
    }
    emit ownSchemesChanged();
    emit settingsChanged();
}

void TerminalApp::removeScheme(const QString &name)
{
    QJsonArray a = jsonList(m_settings, "look/own"), out;
    for (const QJsonValue &v : std::as_const(a)) if (v.toObject().value("name").toString() != name) out.append(v);
    m_settings.setValue("look/own", QJsonDocument(out).toJson(QJsonDocument::Compact));
    if (scheme() == name) setScheme(QString());
    emit ownSchemesChanged();
    emit settingsChanged();
}

int TerminalApp::fontWeight() const { return qBound(100, m_settings.value("type/weight", 400).toInt(), 900); }
void TerminalApp::setFontWeight(int w) { setValue("type/weight", qBound(100, w, 900)); }
qreal TerminalApp::lineSpacing() const
{
    const qreal s = m_settings.value("type/lineSpacing", 0).toReal();
    return s <= 0 ? 0 : qBound(1.0, s, 1.6);
}
void TerminalApp::setLineSpacing(qreal s) { setValue("type/lineSpacing", s <= 0 ? 0 : qBound(1.0, s, 1.6)); }
qreal TerminalApp::letterSpacing() const { return qBound(-1.0, m_settings.value("type/letterSpacing", 0).toReal(), 3.0); }
void TerminalApp::setLetterSpacing(qreal px) { setValue("type/letterSpacing", qBound(-1.0, px, 3.0)); }
bool TerminalApp::ligatures() const { return m_settings.value("type/ligatures", false).toBool(); }
void TerminalApp::setLigatures(bool on) { setValue("type/ligatures", on); }
bool TerminalApp::boldBright() const { return m_settings.value("type/boldBright", true).toBool(); }
void TerminalApp::setBoldBright(bool on) { setValue("type/boldBright", on); }
bool TerminalApp::cursorGlide() const { return m_settings.value("cursor/glide", true).toBool(); }
void TerminalApp::setCursorGlide(bool on) { setValue("cursor/glide", on); }
QString TerminalApp::cursorColour() const
{
    const QString c = m_settings.value("cursor/colour").toString();
    return isColour(c) ? c : QString();
}
void TerminalApp::setCursorColour(const QString &c) { setValue("cursor/colour", isColour(c) ? c : QString()); }

// ---- 0.9.6: behaviour ------------------------------------------------------------------

bool TerminalApp::dimSides() const { return m_settings.value("behaviour/dimSides", true).toBool(); }
void TerminalApp::setDimSides(bool on) { setValue("behaviour/dimSides", on); }
bool TerminalApp::clickMoves() const { return m_settings.value("behaviour/clickMoves", true).toBool(); }
void TerminalApp::setClickMoves(bool on) { setValue("behaviour/clickMoves", on); }
bool TerminalApp::pasteAsk() const { return m_settings.value("behaviour/pasteAsk", true).toBool(); }
void TerminalApp::setPasteAsk(bool on) { setValue("behaviour/pasteAsk", on); }
bool TerminalApp::notifyLong() const { return m_settings.value("behaviour/notifyLong", true).toBool(); }
void TerminalApp::setNotifyLong(bool on) { setValue("behaviour/notifyLong", on); }
bool TerminalApp::showProgress() const { return m_settings.value("behaviour/progress", true).toBool(); }
void TerminalApp::setShowProgress(bool on)
{
    setValue("behaviour/progress", on);
    if (!on) for (const QString &w : m_progress.keys()) setProgress(w, -1);
}
bool TerminalApp::rootTint() const { return m_settings.value("behaviour/rootTint", true).toBool(); }
void TerminalApp::setRootTint(bool on) { setValue("behaviour/rootTint", on); }
bool TerminalApp::copyOnSelect() const { return m_settings.value("behaviour/copyOnSelect", false).toBool(); }
void TerminalApp::setCopyOnSelect(bool on) { setValue("behaviour/copyOnSelect", on); }
bool TerminalApp::restoreTabs() const { return m_settings.value("behaviour/restoreTabs", true).toBool(); }
void TerminalApp::setRestoreTabs(bool on)
{
    setValue("behaviour/restoreTabs", on);
    if (!on) QFile::remove(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/zirah/terminal-tabs.json");
}

// ---- 0.9.6: profiles and keys ----------------------------------------------------------

QVariantList TerminalApp::profiles() const
{
    QVariantList out;
    for (const QJsonValue &v : jsonList(m_settings, "profiles/list")) {
        const QJsonObject o = v.toObject();
        if (o.value("name").toString().isEmpty()) continue;
        out << o.toVariantMap();
    }
    return out;
}

void TerminalApp::saveProfile(const QVariantMap &profile, const QString &oldName)
{
    QString name = profile.value("name").toString().simplified().left(40);
    name.removeIf([](QChar c) { return c.category() == QChar::Other_Control; });
    if (name.isEmpty()) return;
    // A command is typed by nobody: it starts as the tab opens, so it's one
    // line without control characters (as saved commands are)
    QString command = profile.value("command").toString();
    command.replace(QRegularExpression(QStringLiteral("[\r\n]+")), QStringLiteral(" "));
    command.removeIf([](QChar c) { return c.category() == QChar::Other_Control; });
    const QJsonObject o{{"name", name}, {"command", command.trimmed().left(2000)},
                        {"folder", profile.value("folder").toString().left(4096)},
                        {"scheme", profile.value("scheme").toString().left(64)},
                        {"background", oneOf(profile.value("background").toString(), {"plain", "see-through", "wallpaper", "picture", "gradient"})},
                        {"picture", profile.value("picture").toString().left(4096)}};
    QJsonArray a = jsonList(m_settings, "profiles/list"), out;
    bool placed = false;
    for (const QJsonValue &v : std::as_const(a)) {
        const QString n = v.toObject().value("name").toString();
        if (n == name || (!oldName.isEmpty() && n == oldName)) {
            if (!placed) out.append(o);
            placed = true;
        } else {
            out.append(v);
        }
    }
    if (!placed) out.append(o);
    while (out.size() > 50) out.removeFirst();
    m_settings.setValue("profiles/list", QJsonDocument(out).toJson(QJsonDocument::Compact));
    emit profilesChanged();
}

void TerminalApp::removeProfile(const QString &name)
{
    QJsonArray a = jsonList(m_settings, "profiles/list"), out;
    for (const QJsonValue &v : std::as_const(a)) if (v.toObject().value("name").toString() != name) out.append(v);
    m_settings.setValue("profiles/list", QJsonDocument(out).toJson(QJsonDocument::Compact));
    emit profilesChanged();
}

QVariantMap TerminalApp::keyOverrides() const
{
    return QJsonDocument::fromJson(m_settings.value("keys/changed").toByteArray()).object().toVariantMap();
}

bool TerminalApp::shopBox() const
{
    static const bool yes = ShopBox::wanted();
    return yes;
}

QStringList TerminalApp::shopCommand() const { return shopBox() ? ShopBox::command() : QStringList(); }

void TerminalApp::setKeys(const QString &action, const QStringList &keys)
{
    if (action.isEmpty() || action.size() > 64) return;
    QJsonObject o = QJsonDocument::fromJson(m_settings.value("keys/changed").toByteArray()).object();
    QJsonArray list;
    for (const QString &k : keys) if (!k.trimmed().isEmpty() && list.size() < 4) list.append(k.trimmed().left(40));
    o.insert(action, list);
    m_settings.setValue("keys/changed", QJsonDocument(o).toJson(QJsonDocument::Compact));
    emit keysChanged();
}

void TerminalApp::resetKeys(const QString &action)
{
    QJsonObject o = QJsonDocument::fromJson(m_settings.value("keys/changed").toByteArray()).object();
    o.remove(action);
    m_settings.setValue("keys/changed", QJsonDocument(o).toJson(QJsonDocument::Compact));
    emit keysChanged();
}

void TerminalApp::resetAllKeys()
{
    m_settings.remove("keys/changed");
    emit keysChanged();
}

// ---- 0.9.6: history, files, notifications, the Dock --------------------------------------

QVariantList TerminalApp::recentCommands(int max) const
{
    // zsh: ": <time>:<seconds>;command", non-ASCII bytes "metafied" (as lastCommand)
    QVariantList out;
    QSet<QString> seen;
    for (const QString &name : {QStringLiteral(".zsh_history"), QStringLiteral(".bash_history")}) {
        QFile f(QDir::homePath() + "/" + name);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const qint64 size = f.size();
        if (size > 256 * 1024) f.seek(size - 256 * 1024);
        const QByteArray raw = f.readAll();
        QByteArray plain;
        plain.reserve(raw.size());
        for (qsizetype i = 0; i < raw.size(); ++i) {
            if (uchar(raw.at(i)) == 0x83 && i + 1 < raw.size()) plain += char(raw.at(++i) ^ 32);
            else plain += raw.at(i);
        }
        const QList<QByteArray> lines = plain.split('\n');
        for (qsizetype i = lines.size() - 1; i >= 0 && out.size() < qBound(1, max, 200); --i) {
            QString line = QString::fromUtf8(lines.at(i)).trimmed();
            qint64 when = 0;
            if (line.startsWith(QLatin1String(": "))) {
                const qsizetype semi = line.indexOf(';');
                when = line.mid(2, line.indexOf(':', 2) - 2).toLongLong();
                line = semi >= 0 ? line.mid(semi + 1).trimmed() : QString();
            }
            if (line.isEmpty() || line.startsWith('#') || line.endsWith('\\')) continue;
            line.removeIf([](QChar c) { return c.category() == QChar::Other_Control; });
            line = line.left(2000);
            if (seen.contains(line)) continue;
            seen.insert(line);
            out << QVariantMap{{"command", line}, {"when", when}};
        }
        if (!out.isEmpty()) break;
    }
    return out;
}

void TerminalApp::chooseFile(const QString &purpose, const QString &title, bool save, const QString &name)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString token = QStringLiteral("zirahterminal%1").arg(QRandomGenerator::global()->bounded(1000000));
    // The request's path is known ahead (sender name and token): listen before asking
    const QString sender = bus.baseService().mid(1).replace(QLatin1Char('.'), QLatin1Char('_'));
    const QString path = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), path, QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                this, SLOT(onPortalResponse(uint, QVariantMap)));
    m_choosing = purpose;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                    QStringLiteral("org.freedesktop.portal.FileChooser"), save ? QStringLiteral("SaveFile") : QStringLiteral("OpenFile"));
    QVariantMap options{{QStringLiteral("handle_token"), token}, {QStringLiteral("modal"), true}};
    if (save && !name.isEmpty()) options.insert(QStringLiteral("current_name"), name);
    m << QString() << title << options;
    bus.asyncCall(m);
}

void TerminalApp::onPortalResponse(uint response, const QVariantMap &results)
{
    const QString purpose = m_choosing;
    m_choosing.clear();
    if (response != 0) return;
    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (!uris.isEmpty()) emit fileChosen(purpose, QUrl(uris.first()).toLocalFile());
}

void TerminalApp::notify(const QString &tag, const QString &title, const QString &body, const QString &button)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                    QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    QStringList actions{QStringLiteral("default"), QString()};
    if (!button.isEmpty()) actions << QStringLiteral("show") << button;
    m << QStringLiteral("Terminal") << uint(0) << QStringLiteral("org.zirah.Terminal") << title.left(200) << body.left(1000) << actions
      << QVariantMap{{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.Terminal")}} << int(-1);
    QDBusPendingCall call = QDBusConnection::sessionBus().asyncCall(m);
    auto *watch = new QDBusPendingCallWatcher(call, this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, tag] {
        watch->deleteLater();
        const QDBusMessage reply = watch->reply();
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            m_notes.insert(reply.arguments().first().toUInt(), tag);
            while (m_notes.size() > 50) m_notes.erase(m_notes.begin());
        }
    });
}

void TerminalApp::onNotificationAction(uint id, const QString &)
{
    if (!m_notes.contains(id)) return;
    emit notificationClicked(m_notes.take(id));
}

void TerminalApp::setProgress(const QString &window, qreal value)
{
    if (value < 0 || !showProgress()) m_progress.remove(window);
    else m_progress.insert(window, qBound(0.0, value, 1.0));
    // The Dock shows one bar for the app: the furthest behind
    qreal shown = 2;
    for (qreal v : std::as_const(m_progress)) shown = qMin(shown, v);
    QDBusMessage s = QDBusMessage::createSignal(QStringLiteral("/org/zirah/Terminal/launcher"), QStringLiteral("com.canonical.Unity.LauncherEntry"), QStringLiteral("Update"));
    s << QStringLiteral("application://org.zirah.Terminal.desktop")
      << QVariantMap{{QStringLiteral("progress"), shown <= 1 ? shown : 0.0}, {QStringLiteral("progress-visible"), shown <= 1}};
    QDBusConnection::sessionBus().send(s);
}

void TerminalApp::openLink(const QString &url) const
{
    const QUrl u(url.trimmed(), QUrl::StrictMode);
    const QString scheme = u.scheme().toLower();
    // Web and mail links only: a program's link can't start anything else
    if (!u.isValid() || !(scheme == QLatin1String("http") || scheme == QLatin1String("https") || scheme == QLatin1String("mailto"))) return;
    const QString app = zirah::defaultAppForType(scheme == QLatin1String("mailto") ? QStringLiteral("x-scheme-handler/mailto") : QStringLiteral("x-scheme-handler/https"));
    if (!app.isEmpty()) zirah::launchApp(app, {u.toString(QUrl::FullyEncoded)});
}

QString TerminalApp::resolvePath(const QString &path, const QString &folder) const
{
    QString p = path.trimmed();
    if (p.startsWith(QLatin1String("file://"))) p = QUrl(p).toLocalFile();
    if (p.startsWith(QLatin1String("~/"))) p = QDir::homePath() + p.mid(1);
    if (p.isEmpty() || p.size() > 4096) return {};
    const QFileInfo fi(QDir::isAbsolutePath(p) ? p : QDir(folder.isEmpty() ? QDir::homePath() : folder).filePath(p));
    return fi.exists() ? fi.absoluteFilePath() : QString();
}

bool TerminalApp::openFile(const QString &path, int line) const
{
    const QFileInfo fi(path);
    if (!fi.exists()) return false;
    if (fi.isDir()) { openInFiles(fi.absoluteFilePath()); return true; }
    // A program is never started from a link: it opens in Files instead
    if (!zirah::refusalFor(fi.absoluteFilePath()).isEmpty()) { openInFiles(fi.absolutePath()); return true; }
    const QMimeType type = QMimeDatabase().mimeTypeForFile(fi);
    if (type.inherits(QStringLiteral("text/plain"))) {
        // Text, and file:line from a compiler: Zirah Notes, at that line
        const QString notes = QStandardPaths::findExecutable(QStringLiteral("zirah-notes"));
        if (!notes.isEmpty()) {
            QStringList args;
            if (line > 0) args << QStringLiteral("--line") << QString::number(line);
            args << fi.absoluteFilePath();
            return zirah::launchDetached(QStringList{notes} + args, QStringLiteral("zirah-notes"));
        }
    }
    return zirah::openDocument(fi.absoluteFilePath()).isEmpty();
}

void TerminalApp::copyText(const QString &text) const { QGuiApplication::clipboard()->setText(text); }
QString TerminalApp::clipboardText() const { return QGuiApplication::clipboard()->text(); }
QString TerminalApp::hostName() const { return QSysInfo::machineHostName(); }

// ---- 0.9.6: the tabs from last time (F9) -------------------------------------------------
// Each window says what it holds (its tabs, and each tab's sides with their
// folders); the file keeps this Terminal's windows. A Terminal started without
// a command opens them again, once. Programs don't start again by themselves.

namespace
{
QString sessionFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/zirah/terminal-tabs.json"; }
}

// Each Terminal started from Lockers or Files is a program of its own, and
// they share the file: each keeps the others' windows when it writes. A
// window of a program that has ended is "last time", until a Terminal
// started plainly takes it (takeSession) and opens it again.
static bool stillRunning(qint64 pid)
{
    return pid > 0 && (::kill(pid_t(pid), 0) == 0 || errno == EPERM);
}

static QJsonArray savedWindows()
{
    QFile f(sessionFile());
    if (!f.open(QIODevice::ReadOnly) || f.size() > 1024 * 1024) return {};
    return QJsonDocument::fromJson(f.readAll()).object().value("windows").toArray();
}

void TerminalApp::saveSession(const QString &window, const QVariantMap &state)
{
    if (!restoreTabs() || window.isEmpty()) return;
    QVariantMap s = state;
    s.insert("pid", QCoreApplication::applicationPid());
    s.insert("key", window);
    m_session.insert(window, s);
    writeSession();
}

void TerminalApp::forgetSession(const QString &window)
{
    // The last window keeps its tabs for next time; others are simply closed
    if (m_session.size() <= 1) return;
    m_session.remove(window);
    writeSession();
}

void TerminalApp::writeSession()
{
    const qint64 me = QCoreApplication::applicationPid();
    QJsonArray windows;
    for (const QJsonValue &v : savedWindows()) {
        const qint64 pid = v.toObject().value("pid").toInteger();
        if (pid == me || windows.size() >= 16) continue;
        if (stillRunning(pid) || !m_sessionTaken) windows.append(v);
    }
    for (auto it = m_session.cbegin(); it != m_session.cend(); ++it) windows.append(QJsonObject::fromVariantMap(it.value().toMap()));
    QDir().mkpath(QFileInfo(sessionFile()).path());
    QSaveFile f(sessionFile());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"windows", windows}, {"saved", QDateTime::currentSecsSinceEpoch()}}).toJson(QJsonDocument::Compact));
    f.commit();
}

QVariantList TerminalApp::takeSession()
{
    // (a repair shop's tabs are the shop's box, each time)
    if (m_sessionTaken || !restoreTabs() || shopBox()) return {};
    m_sessionTaken = true;
    QVariantList out;
    for (const QJsonValue &v : savedWindows()) {
        const QJsonObject o = v.toObject();
        if (stillRunning(o.value("pid").toInteger())) continue;    // another Terminal's, open now
        if (o.value("tabs").toArray().isEmpty()) continue;
        if (out.size() >= 8) break;
        out << o.toVariantMap();
    }
    return out;
}
