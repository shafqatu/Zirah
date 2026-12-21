#include "environment.h"
#include "sysfacts.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <unistd.h>

static const QRegularExpression kName("^[A-Za-z_][A-Za-z0-9_]*$");
static const QRegularExpression kAliasName("^[A-Za-z0-9_][A-Za-z0-9_.:+@%-]*$");
// $NAME or ${NAME}: the only "$" a value may hold
static const QRegularExpression kRef("\\$(?:\\{([A-Za-z_][A-Za-z0-9_]*)\\}|([A-Za-z_][A-Za-z0-9_]*))");

EnvironmentEditor::EnvironmentEditor(QObject *parent) : QObject(parent) {}

QString EnvironmentEditor::variablesFile() const
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/environment.d/50-zirah.conf";
}
QString EnvironmentEditor::zshFile() const
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/zirah/environment.zsh";
}
QString EnvironmentEditor::aliasesFile() const
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/zirah/aliases.zsh";
}

// Reading back what we wrote: the zsh file holds every variable, with a
// marker comment for the ones that are Terminal-only.
static QString unquoteDouble(QString v)
{
    if (v.size() >= 2 && v.startsWith('"') && v.endsWith('"')) v = v.mid(1, v.size() - 2);
    QString out;
    for (int i = 0; i < v.size(); ++i) {
        if (v[i] == '\\' && i + 1 < v.size()) { out += v[++i]; continue; }
        out += v[i];
    }
    return out.replace("$HOME/", "~/");
}

QVariantList EnvironmentEditor::variables() const
{
    QVariantList rows;
    QFile f(zshFile());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return rows;
    static const QRegularExpression line("^export ([A-Za-z_][A-Za-z0-9_]*)=(\".*\")(\\s*# terminal only)?\\s*$");
    for (const QString &l : QString::fromUtf8(f.readAll()).split('\n')) {
        const auto m = line.match(l);
        if (!m.hasMatch()) continue;
        rows << QVariantMap{{"name", m.captured(1)}, {"value", unquoteDouble(m.captured(2))},
                            {"scope", m.captured(3).isEmpty() ? "all" : "terminal"}};
    }
    return rows;
}

QVariantList EnvironmentEditor::aliases() const
{
    QVariantList rows;
    QFile f(aliasesFile());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return rows;
    static const QRegularExpression line("^alias -- ([^=]+)='(.*)'\\s*$");
    for (const QString &l : QString::fromUtf8(f.readAll()).split('\n')) {
        const auto m = line.match(l);
        if (!m.hasMatch()) continue;
        rows << QVariantMap{{"name", m.captured(1)}, {"command", m.captured(2).replace("'\\''", "'")}};
    }
    return rows;
}

static QString expandHome(const QString &p)
{
    if (p == "~") return QDir::homePath();
    if (p.startsWith("~/")) return QDir::homePath() + p.mid(1);
    QString out = p;
    out.replace("${HOME}", QDir::homePath()).replace("$HOME", QDir::homePath());
    return out;
}

QVariantMap EnvironmentEditor::checkVariable(const QString &name, const QString &value, const QStringList &otherNames) const
{
    auto note = [](const QString &text, const QString &kind) { return QVariantMap{{"text", text}, {"kind", kind}}; };
    if (name.isEmpty() && value.isEmpty()) return note("", "none");
    if (!kName.match(name).hasMatch())
        return note(tr("Names use letters, digits and _, and don't start with a digit."), "bad");
    if (otherNames.count(name) > 0) return note(tr("%1 is set twice; remove one.").arg(name), "bad");
    static const QSet<QString> session{"HOME", "USER", "LOGNAME", "SHELL", "PWD", "OLDPWD", "SHLVL", "XDG_RUNTIME_DIR",
                                       "WAYLAND_DISPLAY", "DISPLAY", "DBUS_SESSION_BUS_ADDRESS", "XDG_SESSION_ID",
                                       "XDG_SESSION_TYPE", "XDG_CURRENT_DESKTOP", "XDG_SEAT", "XDG_VTNR", "WAYFIRE_SOCKET"};
    if (session.contains(name)) return note(tr("Zirah sets %1 itself; changing it would break your session.").arg(name), "bad");
    for (const QChar ch : value)
        if (ch.category() == QChar::Other_Control) return note(tr("Values are one line, without control characters."), "bad");
    // Every $ must start a variable name
    QString stripped = value;
    stripped.remove(kRef);
    if (stripped.contains('$')) return note(tr("A $ must be followed by a variable name, like $HOME."), "bad");
    if (name.startsWith("LD_"))
        return note(tr("Loads code into every program you start. Only set it if a program's instructions say so."), "warn");
    if (name == "LANG" || name.startsWith("LC_"))
        return note(tr("Language & Region will set this for you once it's built."), "none");
    if (value.isEmpty()) return note(tr("Empty: programs see the variable, set to nothing."), "warn");

    const bool listLike = name == "PATH" || name.endsWith("PATH") || name.endsWith("_DIRS");
    if (listLike) {
        const QStringList parts = value.split(':');
        const bool keeps = parts.contains("$" + name) || parts.contains("${" + name + "}");
        if (name == "PATH" && !keeps)
            return note(tr("Replaces the whole search path, so most commands would stop working. Keep $PATH in it."), "bad");
        QStringList missing;
        int added = 0;
        for (const QString &p : parts) {
            if (p == "$" + name || p == "${" + name + "}" || p.isEmpty()) continue;
            ++added;
            if (!p.contains('$') || p.startsWith("$HOME") || p.startsWith("${HOME}"))
                if (!QFileInfo(expandHome(p)).isDir()) missing << p;
        }
        if (!missing.isEmpty())
            return note(missing.size() == 1 ? tr("%1 doesn't exist yet.").arg(missing.first())
                                            : tr("%1 folders don't exist yet: %2").arg(missing.size()).arg(missing.join(", ")), "warn");
        if (keeps) {
            const bool atStart = !(parts.first() == "$" + name || parts.first() == "${" + name + "}");
            return note(atStart ? zirah::plural(added, tr("Adds 1 folder to the start of the search path; it wins over the system's."),
                                                 tr("Adds %1 folders to the start of the search path; they win over the system's."))
                                : zirah::plural(added, tr("Adds 1 folder to the end of the search path."),
                                                 tr("Adds %1 folders to the end of the search path.")), atStart ? "warn" : "ok");
        }
        return note("", "none");
    }
    if ((value.startsWith('/') || value.startsWith("~/") || value.startsWith("$HOME/")) && !value.contains(' ')) {
        if (!QFileInfo::exists(expandHome(value))) return note(tr("This folder or file doesn't exist."), "warn");
    }
    return note("", "none");
}

QVariantMap EnvironmentEditor::checkAlias(const QString &name, const QString &command, const QStringList &otherNames) const
{
    auto note = [](const QString &text, const QString &kind) { return QVariantMap{{"text", text}, {"kind", kind}}; };
    if (name.isEmpty() && command.isEmpty()) return note("", "none");
    if (!kAliasName.match(name).hasMatch())
        return note(tr("Use letters, digits and . _ - + : @ %, no spaces."), "bad");
    if (otherNames.count(name) > 0) return note(tr("%1 is defined twice; remove one.").arg(name), "bad");
    if (command.trimmed().isEmpty()) return note(tr("Type the command it runs."), "bad");
    for (const QChar ch : command)
        if (ch.category() == QChar::Other_Control) return note(tr("Commands are one line."), "bad");
    static const QSet<QString> builtins{"cd", "echo", "exit", "export", "source", "alias", "unalias", "set", "unset",
                                        "exec", "eval", "history", "jobs", "kill", "pwd", "read", "test", "type", "which"};
    if (builtins.contains(name)) return note(tr("Replaces the shell's own %1 command in Terminal.").arg(name), "warn");
    if (!QStandardPaths::findExecutable(name).isEmpty())
        return note(tr("Replaces the %1 command in Terminal.").arg(name), "warn");
    return note("", "none");
}

static QString quoteDouble(QString v, bool homeVar)
{
    // ~/ at the start of a value or of a :part means the home folder
    QStringList parts = v.split(':');
    for (QString &p : parts) {
        if (p == "~") p = homeVar ? "${HOME}" : "$HOME";
        else if (p.startsWith("~/")) p = (homeVar ? "${HOME}" : "$HOME") + p.mid(1);
    }
    v = parts.join(':');
    QString out;
    for (const QChar ch : v) {
        if (ch == '\\' || ch == '"' || ch == '`') out += '\\';
        out += ch;
    }
    return "\"" + out + "\"";
}

static bool writeFile(const QString &path, const QString &text)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    f.write(text.toUtf8());
    return f.commit();
}

QString EnvironmentEditor::saveVariables(const QVariantList &rows)
{
    QStringList names;
    for (const QVariant &v : rows) names << v.toMap().value("name").toString().trimmed();
    QString conf = "# Written by Control Panel › Environment & Aliases. Changes made here are kept\n"
                   "# until the next save there.\n";
    QString zsh = conf;
    for (int i = 0; i < rows.size(); ++i) {
        const QVariantMap r = rows.at(i).toMap();
        const QString name = r.value("name").toString().trimmed();
        const QString value = r.value("value").toString();
        if (name.isEmpty() && value.isEmpty()) continue;
        QStringList others = names;
        others.removeAt(i);
        const QVariantMap check = checkVariable(name, value, others);
        if (check.value("kind") == "bad") return tr("%1: %2").arg(name.isEmpty() ? tr("A variable") : name, check.value("text").toString());
        const bool terminalOnly = r.value("scope").toString() == "terminal";
        if (!terminalOnly) conf += name + "=" + quoteDouble(value, true) + "\n";
        zsh += "export " + name + "=" + quoteDouble(value, false) + (terminalOnly ? "  # terminal only" : "") + "\n";
    }
    if (!writeFile(variablesFile(), conf) || !writeFile(zshFile(), zsh)) return tr("Couldn't save to your config folder.");
    // Let the service manager read environment.d again, so apps started from
    // now on (they run as user services) see the new values.
    QProcess::startDetached("systemctl", {"--user", "daemon-reload"});
    return {};
}

QString EnvironmentEditor::saveAliases(const QVariantList &rows)
{
    QStringList names;
    for (const QVariant &v : rows) names << v.toMap().value("name").toString().trimmed();
    QString text = "# Written by Control Panel › Environment & Aliases.\n";
    for (int i = 0; i < rows.size(); ++i) {
        const QVariantMap r = rows.at(i).toMap();
        const QString name = r.value("name").toString().trimmed();
        QString command = r.value("command").toString().trimmed();
        if (name.isEmpty() && command.isEmpty()) continue;
        QStringList others = names;
        others.removeAt(i);
        const QVariantMap check = checkAlias(name, command, others);
        if (check.value("kind") == "bad") return tr("%1: %2").arg(name.isEmpty() ? tr("An alias") : name, check.value("text").toString());
        text += "alias -- " + name + "='" + command.replace("'", "'\\''") + "'\n";
    }
    return writeFile(aliasesFile(), text) ? QString() : tr("Couldn't save to your config folder.");
}

// ---- the search path ------------------------------------------------------------

static QString homeForm(const QString &p)
{
    const QString home = QDir::homePath();
    return p.startsWith(home + "/") ? "~" + p.mid(home.size()) : p;
}

QVariantList EnvironmentEditor::systemFolders() const
{
    // The service manager's default search path, which every Zirah session starts from
    QString def;
    QProcess p;
    p.start("systemd-path", {"search-binaries-default"});
    if (p.waitForFinished(2000)) def = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
    if (def.isEmpty()) def = "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin";
    QVariantList out;
    QSet<QString> seen;
    for (const QString &dir : def.split(':', Qt::SkipEmptyParts)) {
        const QString real = QFileInfo(dir).canonicalFilePath();
        int count = 0;
        for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files | QDir::Executable | QDir::NoDotAndDotDot)) { Q_UNUSED(fi); ++count; }
        QString note = count == 1 ? tr("1 program") : tr("%1 programs").arg(count);
        if (!real.isEmpty() && seen.contains(real)) note = tr("The same folder as one above");
        if (!real.isEmpty()) seen.insert(real);
        out << QVariantMap{{"path", dir}, {"count", count}, {"note", note}};
    }
    return out;
}

QVariantMap EnvironmentEditor::pathFolders() const
{
    QStringList before, after;
    for (const QVariant &v : variables()) {
        const QVariantMap r = v.toMap();
        if (r.value("name") != "PATH") continue;
        bool pastSystem = false;
        for (const QString &part : r.value("value").toString().split(':', Qt::SkipEmptyParts)) {
            if (part == "$PATH" || part == "${PATH}") { pastSystem = true; continue; }
            (pastSystem ? after : before) << part;
        }
    }
    return {{"before", before}, {"after", after}};
}

QVariantMap EnvironmentEditor::checkFolder(const QString &path, bool first, const QStringList &others) const
{
    auto note = [](const QString &text, const QString &kind, int count = 0) {
        return QVariantMap{{"text", text}, {"kind", kind}, {"count", count}};
    };
    const QString p = path.trimmed();
    if (p.isEmpty()) return note(tr("Type a folder, like ~/.local/bin."), "bad");
    if (!p.startsWith('/') && !p.startsWith("~/")) return note(tr("Use a full folder path, starting with / or ~/."), "bad");
    if (p.contains(':') || p.contains('$')) return note(tr("A folder can't contain : or $."), "bad");
    if (others.count(p) > 0) return note(tr("This folder is in the list twice."), "bad");
    const QFileInfo fi(expandHome(p));
    if (!fi.exists()) return note(tr("This folder doesn’t exist yet."), "warn");
    if (!fi.isDir()) return note(tr("This is a file, not a folder."), "bad");
    // A folder others can write to lets them plant a program that pretends to be a command
    if (fi.permissions() & QFileDevice::WriteOther)
        return note(tr("Anyone on this computer can put programs here, so it can't be on your search path."), "bad");
    if ((fi.permissions() & QFileDevice::WriteGroup) && fi.ownerId() != getuid())
        return note(tr("Other people can put programs here, so it can't be on your search path."), "bad");
    QStringList programs;
    for (const QFileInfo &x : QDir(fi.absoluteFilePath()).entryInfoList(QDir::Files | QDir::Executable | QDir::NoDotAndDotDot, QDir::Name))
        programs << x.fileName();
    const int count = programs.size();
    if (first) {
        // Which of Zirah's commands it would replace
        QStringList replaced;
        for (const QString &name : programs) {
            for (const QVariant &s : systemFolders())
                if (QFileInfo(s.toMap().value("path").toString() + "/" + name).isExecutable()) { replaced << name; break; }
            if (replaced.size() >= 3) break;
        }
        if (!replaced.isEmpty())
            return note(tr("Replaces Zirah’s %1").arg(replaced.join(", ")), "warn", count);
        return note(tr("Searched before Zirah’s folders, so its programs win"), "warn", count);
    }
    if (count == 0) return note(tr("No programs in it yet"), "none", 0);
    QStringList shown = programs.mid(0, 3);
    const QString list = shown.join(", ") + (count > 3 ? "…" : "");
    return note(count == 1 ? tr("1 program: %1").arg(list) : tr("%1 programs: %2").arg(count).arg(list), "ok", count);
}

QVariantList EnvironmentEditor::which(const QString &command, const QStringList &before, const QStringList &after) const
{
    QVariantList out;
    const QString name = command.trimmed();
    if (name.isEmpty() || name.contains('/')) return out;
    QStringList order;
    for (const QString &b : before) order << expandHome(b);
    for (const QVariant &s : systemFolders()) order << s.toMap().value("path").toString();
    for (const QString &a : after) order << expandHome(a);
    QSet<QString> seen;
    for (const QString &dir : order) {
        const QFileInfo fi(dir + "/" + name);
        if (!fi.isFile() || !fi.isExecutable()) continue;
        const QString real = fi.canonicalFilePath();
        if (seen.contains(real)) continue;
        seen.insert(real);
        const bool runs = out.isEmpty();
        out << QVariantMap{{"path", homeForm(dir) + "/" + name}, {"runs", runs},
                           {"note", runs ? tr("Runs") : tr("Hidden by the one above")}};
    }
    if (out.isEmpty()) out << QVariantMap{{"path", name}, {"runs", false}, {"note", tr("Not found in any of these folders")}};
    return out;
}

QString EnvironmentEditor::savePath(const QStringList &before, const QStringList &after)
{
    QStringList all = before + after;
    for (int i = 0; i < all.size(); ++i) {
        QStringList others = all;
        others.removeAt(i);
        const QVariantMap c = checkFolder(all.at(i), i < before.size(), others);
        if (c.value("kind") == "bad") return all.at(i) + ": " + c.value("text").toString();
    }
    QVariantList rows;
    for (const QVariant &v : variables())
        if (v.toMap().value("name") != "PATH") rows << v;
    if (!before.isEmpty() || !after.isEmpty())
        rows << QVariantMap{{"name", "PATH"}, {"value", (before + QStringList{"$PATH"} + after).join(':')}, {"scope", "all"}};
    return saveVariables(rows);
}
