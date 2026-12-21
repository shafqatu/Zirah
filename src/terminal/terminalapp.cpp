#include "terminalapp.h"
#include "fullframes.h"
#include "lookupword.h"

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
#include <QStandardPaths>

namespace
{
QQmlApplicationEngine *s_engine = nullptr;
}

TerminalApp::TerminalApp(QObject *parent)
    : QObject(parent),
      m_settings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/zirah/terminal.conf",
                 QSettings::IniFormat)
{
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

void TerminalApp::newWindow(const QString &directory, const QStringList &command)
{
    if (!s_engine) return;
    s_engine->setInitialProperties({{"startDirectory", directory}, {"startCommand", command}});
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
