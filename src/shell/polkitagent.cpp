// GLib's headers use "signals" as a name, which Qt defines as a keyword:
// they come first.
#define POLKIT_AGENT_I_KNOW_API_IS_SUBJECT_TO_CHANGE
#include <polkit/polkit.h>
#include <polkitagent/polkitagent.h>

#include "polkitagent.h"
#include "askwords.h"
#include "diary.h"

#include "opener.h"
#include "shell.h"

#include <QDBusConnection>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QRegularExpression>

#include <pwd.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

// ---- the listener polkit calls (a GObject subclass) ------------------------------
namespace
{
typedef struct _ZirahListener
{
    PolkitAgentListener parent;
    AdminAgent *owner;
} ZirahListener;
typedef struct _ZirahListenerClass
{
    PolkitAgentListenerClass parent_class;
} ZirahListenerClass;

G_DEFINE_TYPE(ZirahListener, zirah_listener, POLKIT_AGENT_TYPE_LISTENER)

void zirah_listener_initiate(PolkitAgentListener *listener, const gchar *actionId, const gchar *message, const gchar *,
                              PolkitDetails *details, const gchar *cookie, GList *identities, GCancellable *cancellable,
                              GAsyncReadyCallback callback, gpointer userData)
{
    auto *self = reinterpret_cast<ZirahListener *>(listener);
    GTask *task = g_task_new(listener, cancellable, callback, userData);
    if (!self->owner) {
        g_task_return_new_error(task, POLKIT_ERROR, POLKIT_ERROR_FAILED, "The Zirah agent is shutting down");
        g_object_unref(task);
        return;
    }
    QVariantMap d;
    if (details) {
        gchar **keys = polkit_details_get_keys(details);
        for (gchar **k = keys; k && *k; ++k) d.insert(QString::fromUtf8(*k), QString::fromUtf8(polkit_details_lookup(details, *k)));
        g_strfreev(keys);
    }
    self->owner->begin(task, QString::fromUtf8(actionId), QString::fromUtf8(message), d, QString::fromUtf8(cookie), identities, cancellable);
}

gboolean zirah_listener_finish(PolkitAgentListener *, GAsyncResult *result, GError **error)
{
    return g_task_propagate_boolean(G_TASK(result), error);
}

void zirah_listener_init(ZirahListener *self) { self->owner = nullptr; }
void zirah_listener_class_init(ZirahListenerClass *klass)
{
    PolkitAgentListenerClass *listener = POLKIT_AGENT_LISTENER_CLASS(klass);
    listener->initiate_authentication = zirah_listener_initiate;
    listener->initiate_authentication_finish = zirah_listener_finish;
}

AdminAgent *s_instance = nullptr;

// Fingerprint login is on this computer (the finger broker's socket): only
// then does the card open PAM's question before anything is typed
bool fingersHere() { return QFileInfo::exists(QStringLiteral("/run/zirah-finger/pam.sock")); }

QString displayName(uid_t uid)
{
    const passwd *pw = getpwuid(uid);
    if (!pw) return QString::number(uid);
    QString gecos = QString::fromUtf8(pw->pw_gecos).section(',', 0, 0).trimmed();
    return gecos.isEmpty() ? QString::fromUtf8(pw->pw_name) : gecos;
}

// ---- who is asking, and for what (sudo, which is run0 on Zirah) ------------------------
//
// systemd asks polkit for run0 with only "start transient unit 'run-p…'" (the
// unit's name, chosen by the caller); the command isn't in polkit's details.
// polkitd adds "polkit.subject-pid": the process that made the request, which
// it learns from the system bus's own record of that connection, not from the
// caller. When that process is run0 (the same file as /usr/bin/run0, started as
// run0), its arguments are exactly what it sent systemd: run0 passes the command
// on as given, and systemd looks a bare name up in the system's own folders. So
// the card shows those arguments, and the app it was started from.
//
// What a program running as the person could still do: start run0 itself and
// reach into it (as its parent it may trace it, or load its own library into
// it), so that the arguments say one thing and the request another. Zirah can't
// rule that out after the fact; it looks for the signs (being traced, LD_*
// libraries, code mapped from outside /usr) and then says it can't vouch for
// the command. It can't make a request look like another program's (the asker
// is polkit's), borrow an app's name from outside /usr, or have a command shown
// for a request that isn't run0's.
QByteArray readProc(pid_t pid, const char *what)
{
    // (/proc files: readAll, their size is 0)
    QFile f(QStringLiteral("/proc/%1/%2").arg(pid).arg(QLatin1String(what)));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}

struct ProcStatus
{
    pid_t ppid = 0;
    uid_t uid = uid_t(-1);
    pid_t tracer = 0;
};

ProcStatus procStatus(pid_t pid)
{
    ProcStatus s;
    for (const QByteArray &line : readProc(pid, "status").split('\n')) {
        if (line.startsWith("PPid:")) s.ppid = line.mid(5).trimmed().toInt();
        else if (line.startsWith("Uid:")) s.uid = uid_t(line.mid(4).simplified().split(' ').value(0).toUInt());
        else if (line.startsWith("TracerPid:")) s.tracer = line.mid(10).trimmed().toInt();
    }
    return s;
}

bool sameFile(const QString &a, const QString &b)
{
    struct stat sa{}, sb{};
    return ::stat(QFile::encodeName(a).constData(), &sa) == 0 && ::stat(QFile::encodeName(b).constData(), &sb) == 0
           && sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

// Signs that something reached into the process: traced, libraries chosen by
// the environment, or code mapped from outside /usr
bool meddledWith(pid_t pid)
{
    if (procStatus(pid).tracer != 0) return true;
    const QByteArray env = readProc(pid, "environ");
    for (const QByteArray &e : env.split('\0')) {
        for (const char *name : {"LD_PRELOAD=", "LD_LIBRARY_PATH=", "LD_AUDIT="})
            if (e.startsWith(name) && e.size() > int(strlen(name))) return true;
    }
    const QByteArray maps = readProc(pid, "maps");
    if (maps.isEmpty()) return true;   // can't look: can't vouch
    for (const QByteArray &line : maps.split('\n')) {
        const int slash = line.indexOf('/');
        if (slash < 0) continue;       // anonymous memory, [heap], [stack], [vdso]
        const QByteArray file = line.mid(slash);
        if (file.startsWith("/usr/") || file == "/etc/ld.so.cache" || file.startsWith("/dev/zero")) continue;
        return true;
    }
    return false;
}

// The same for a program with windows, whose name the card would say: it has files of
// many places mapped (fonts' caches, the graphics card), so only code counts, and what
// makes it load code it wasn't built with. (/proc can't be read: nor can its exe, so it
// has no name to borrow.)
bool notItself(pid_t pid)
{
    if (procStatus(pid).tracer != 0) return true;
    for (const QByteArray &e : readProc(pid, "environ").split('\0'))
        for (const char *name : {"LD_PRELOAD=", "LD_LIBRARY_PATH=", "LD_AUDIT=", "QT_PLUGIN_PATH=", "QT_QPA_PLATFORM_PLUGIN_PATH=", "QML_IMPORT_PATH=", "QML2_IMPORT_PATH="})
            if (e.startsWith(name) && e.size() > int(strlen(name))) return true;
    const QByteArray maps = readProc(pid, "maps");
    if (maps.isEmpty()) return true;
    for (const QByteArray &line : maps.split('\n')) {
        const qsizetype slash = line.indexOf('/');
        if (slash < 0 || line.mid(line.indexOf(' ') + 3, 1) != "x") continue;
        const QByteArray file = line.mid(slash);
        // (/memfd: code a program makes for itself: QML's, libffi's)
        if (!file.startsWith("/usr/") && !file.startsWith("/opt/") && !file.startsWith("/memfd:") && !file.startsWith("/dev/")) return true;
    }
    return false;
}

// One argument as a shell would need it, with anything invisible or
// direction-changing written out, so the text can't pretend to be something else
QString shellWord(const QString &s)
{
    if (s.isEmpty()) return QStringLiteral("''");
    bool odd = false;
    QString shown = askwords::visibleText(s, &odd);
    static const QRegularExpression plain(QStringLiteral("^[A-Za-z0-9_@%+=:,./~-]+$"));
    if (!odd && plain.match(shown).hasMatch()) return shown;
    if (odd) return QStringLiteral("$'") + shown.replace(u'\'', QStringLiteral("\\'")) + u'\'';
    return u'\'' + shown.replace(u'\'', QStringLiteral("'\\''")) + u'\'';
}

// The program as people know it: a bare name for the system's own folders, the
// path (with ~ for the home folder) for anything else
QString programWord(const QString &p)
{
    for (const char *dir : {"/usr/bin/", "/usr/sbin/", "/bin/", "/sbin/"})
        if (p.startsWith(QLatin1String(dir)) && !p.mid(int(strlen(dir))).contains(u'/')) return shellWord(p.mid(int(strlen(dir))));
    const QString home = QDir::homePath();
    if (p.startsWith(home + u'/')) return shellWord(u'~' + p.mid(home.size()));
    return shellWord(p);
}

// The file run0 runs: it finds the program itself before it asks (systemd's
// find_executable, with run0's own PATH, absolute entries only; relative paths
// from its working folder), so a bare name is shown as the file it found
QString resolveLikeRun0(pid_t pid, const QString &program)
{
    if (program.contains(u'/')) {
        if (program.startsWith(u'/')) return QDir::cleanPath(program);
        const QString cwd = QFile::symLinkTarget(QStringLiteral("/proc/%1/cwd").arg(pid));
        return cwd.isEmpty() ? program : QDir::cleanPath(cwd + u'/' + program);
    }
    QByteArray path = "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin";   // systemd's default
    for (const QByteArray &e : readProc(pid, "environ").split('\0'))
        if (e.startsWith("PATH=")) path = e.mid(5);
    for (const QByteArray &dir : path.split(':')) {
        if (!dir.startsWith('/')) continue;
        const QFileInfo f(QString::fromLocal8Bit(dir) + u'/' + program);
        if (f.isFile() && f.isExecutable()) return QDir::cleanPath(f.filePath());
    }
    return program;
}

// run0's own arguments: its options, then the command (getopt "+hVu:g:D:" and
// these long options with a value, systemd 257's run0)
struct Run0Ask
{
    bool ok = false;
    QStringList command;   // empty: the target's shell
    QString user;          // -u/--user; empty: root
};

Run0Ask readRun0(const QStringList &argv)
{
    static const QStringList withValue{"--machine", "--unit", "--property", "--description", "--slice", "--user", "--group",
                                       "--nice", "--chdir", "--setenv", "--background", "--shell-prompt-prefix", "--lightweight"};
    Run0Ask r;
    int i = 1;
    for (; i < argv.size(); ++i) {
        const QString a = argv.at(i);
        if (a == QLatin1String("--")) { ++i; break; }
        if (a.startsWith(QLatin1String("--"))) {
            const int eq = a.indexOf(u'=');
            const QString name = eq < 0 ? a : a.left(eq);
            QString value = eq < 0 ? QString() : a.mid(eq + 1);
            if (eq < 0 && withValue.contains(name)) {
                if (i + 1 >= argv.size()) return r;
                value = argv.at(++i);
            }
            if (name == QLatin1String("--machine")) return r;   // another machine's request: nothing to show
            if (name == QLatin1String("--user")) r.user = value;
            continue;
        }
        if (a.size() > 1 && a.startsWith(u'-')) {
            for (int k = 1; k < a.size(); ++k) {
                const QChar c = a.at(k);
                if (c != u'u' && c != u'g' && c != u'D') continue;   // -h, -V
                QString value = a.mid(k + 1);
                if (value.isEmpty()) {
                    if (i + 1 >= argv.size()) return r;
                    value = argv.at(++i);
                }
                if (c == u'u') r.user = value;
                break;
            }
            continue;
        }
        break;   // the first word that isn't an option: the command
    }
    r.command = argv.mid(i);
    r.ok = true;
    return r;
}

// An app's name as the dock and the start menu write it, in the person's language
QString nameOf(const QString &id)
{
    const ShellController *shell = ShellController::instance();
    const QVariantMap app = shell ? shell->app(id) : QVariantMap();
    // (app() also finds one by a similar name, which this card must not)
    const QString name = app.value(QStringLiteral("id")).toString() == id ? app.value(QStringLiteral("name")).toString() : QString();
    return name.isEmpty() ? zirah::appName(id) : name;
}

// The installed app a process was started from: up its parents (the person's
// own processes) to the first whose program, in /usr or /opt, is an app's
QString appAbove(pid_t pid)
{
    for (int hop = 0; pid > 1 && hop < 16; ++hop) {
        const ProcStatus s = procStatus(pid);
        if (s.uid != getuid()) break;
        const QString exe = QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(pid));
        // (shells and interpreters run anything: they are never the app)
        static const QRegularExpression runner(QStringLiteral("/(sh|dash|bash|zsh|fish|env|python[0-9.]*|perl[0-9.]*|ruby[0-9.]*|node|nodejs|"
                                                              "lua[0-9.]*|tclsh[0-9.]*|systemd-run|run0|sudo|flatpak-spawn|bwrap)$"));
        if ((exe.startsWith(QLatin1String("/usr/")) || exe.startsWith(QLatin1String("/opt/"))) && !runner.match(exe).hasMatch()) {
            const QString id = zirah::appForProgram(exe);
            if (!id.isEmpty()) return notItself(pid) ? QString() : nameOf(id);
            if (exe.endsWith(QLatin1String("/systemd"))) break;   // the person's service manager: no app above
        }
        pid = s.ppid;
    }
    return {};
}

QVariantMap describeAsker(const QVariantMap &details)
{
    bool okPid = false;
    const pid_t pid = pid_t(details.value(QStringLiteral("polkit.subject-pid")).toString().toInt(&okPid));
    if (!okPid || pid <= 1) return {};
    // Held by a pidfd while it's read, then checked still alive: the numbers
    // read belong to this process, not one that took its number later
    const int pidfd = int(::syscall(SYS_pidfd_open, pid, 0));
    if (pidfd < 0) return {};
    QVariantMap who;
    const ProcStatus status = procStatus(pid);
    const QString exe = QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(pid));
    QStringList argv;
    for (const QByteArray &a : readProc(pid, "cmdline").split('\0')) argv << QString::fromLocal8Bit(a);
    if (!argv.isEmpty() && argv.last().isEmpty()) argv.removeLast();
    if (status.uid == getuid()) {
        const bool run0 = sameFile(QStringLiteral("/proc/%1/exe").arg(pid), QStringLiteral("/usr/bin/run0"))
                          && QFileInfo(argv.value(0)).fileName() == QLatin1String("run0");
        const Run0Ask ask = run0 ? readRun0(argv) : Run0Ask{};
        QString app = appAbove(run0 ? status.ppid : pid);
        if (ask.ok) {
            QStringList words;
            for (int i = 0; i < ask.command.size(); ++i)
                words << (i == 0 ? programWord(resolveLikeRun0(pid, ask.command.at(i))) : shellWord(ask.command.at(i)));
            QString command = words.join(u' ');
            if (command.size() > 4000) command = command.left(4000) + QStringLiteral(" …");
            const passwd *target = ask.user.isEmpty() ? nullptr : getpwnam(QFile::encodeName(ask.user).constData());
            const bool asRoot = ask.user.isEmpty() || ask.user == QLatin1String("root") || ask.user == QLatin1String("0")
                                || (target && target->pw_uid == 0);
            who = {{"app", app}, {"command", command}, {"shell", ask.command.isEmpty()},
                   {"asUser", asRoot ? QString() : (target ? displayName(target->pw_uid) : ask.user)},
                   {"doubt", meddledWith(pid)}};
        } else if (!exe.isEmpty()) {
            // Some other program: its app, or its file's name. The desktop and its
            // helpers have no app entry: they are Zirah (nobody else writes to /usr), unless
            // something was loaded into them.
            if (app.isEmpty() && !notItself(pid) && (exe.startsWith(QLatin1String("/usr/bin/zirah-")) || exe.startsWith(QLatin1String("/usr/libexec/zirah"))))
                app = QStringLiteral("Zirah");
            who = {{"app", app}, {"program", QFileInfo(exe).fileName()}};
        }
    }
    const bool alive = ::syscall(SYS_pidfd_send_signal, pidfd, 0, nullptr, 0) == 0;
    ::close(pidfd);
    return alive ? who : QVariantMap{};
}

// A long command that pkexec shortened in its sentence, whole: from the words pkexec itself
// was started with. ("polkit.caller-pid": pkexec. It runs as root, so nobody could rewrite
// them; and they have to begin and end as it said.) "": not to be had.
QString wholePkexecCommand(const QVariantMap &details, const QString &message)
{
    const pid_t pid = pid_t(details.value(QStringLiteral("polkit.caller-pid")).toString().toInt());
    if (pid <= 1) return {};
    QList<QByteArray> started = readProc(pid, "cmdline").split('\0');
    if (!started.isEmpty() && started.last().isEmpty()) started.removeLast();
    QString whole = askwords::wholeCommand(message, started);
    if (whole.size() > 4000) whole = whole.left(4000) + QStringLiteral(" …");
    return whole;
}
}   // namespace

// ---- one request ---------------------------------------------------------------------
struct AdminAgent::Pending
{
    GTask *task = nullptr;
    QString action, message, cookie;
    QVariantMap details;
    QVariantMap asker;                 // describeAsker(): who asks, and sudo's command
    askwords::Command pkexec;          // what pkexec asks to run, when it says it
    PolkitIdentity *identity = nullptr;
    QString user;
    GCancellable *cancellable = nullptr;
    gulong cancelId = 0;
    bool prepared = false;
};

AdminAgent::AdminAgent(QObject *parent) : QObject(parent)
{
    s_instance = this;
    // Fingerprint login: the finger broker says how a finger goes on this
    // card's question (by the token PAM's step gave it)
    QDBusConnection::systemBus().connect(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security/Fingers"),
                                         QStringLiteral("org.zirah.Security.Fingers1"), QStringLiteral("State"), this,
                                         SLOT(fingerState(QString,QString,QString)));
    // Pictures without a session (main.cpp's ZIRAH_SHELL_PICTURE): nothing to
    // answer; ZIRAH_SHELL_PICTURE_OPEN=admin[-finger[-missed]] shows the card
    // with a made-up question (canvas board "Fingerprints", step Admin & sudo)
    if (qEnvironmentVariableIsSet("ZIRAH_SHELL_PICTURE")) {
        const QString open = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_OPEN");
        if (open.startsWith(QLatin1String("admin"))) {
            // (admin-long: a long command; admin-doubt: run0 was reached into; admin-unsaid: a service of its own)
            const QString command = open.contains(QLatin1String("long"))
                ? QStringLiteral("~/projects/site/deploy.sh --host web-1.example.com --user alex --keep-releases 5 --env production "
                                 "--notify ops@example.com --tag 2026.12.04 --rollback-on-failure --verbose")
                : QStringLiteral("apt list --upgradable");
            m_demo = {{"message", "Authentication is required to start transient unit 'run-p2368-i2668.service'."},
                      {"action", "org.freedesktop.systemd1.manage-units"}, {"user", "Alex Morgan"}, {"program", "run0"},
                      {"app", "Terminal"}, {"command", command}, {"shell", false}, {"asUser", QString()},
                      {"doubt", open.contains(QLatin1String("doubt"))}};
            if (open.contains(QLatin1String("unsaid"))) m_demo["program"] = QStringLiteral("updater"), m_demo["command"] = QString(), m_demo["unsaid"] = true;
            if (open.contains(QLatin1String("finger"))) {
                m_finger = open.endsWith(QLatin1String("missed")) ? QStringLiteral("missed") : QStringLiteral("waiting");
                m_fingerTries = m_finger == QLatin1String("missed") ? 1 : 0;
            }
        }
        return;
    }
    GError *error = nullptr;
    PolkitSubject *subject = nullptr;
    const QByteArray sessionId = qgetenv("XDG_SESSION_ID");
    if (!sessionId.isEmpty()) subject = polkit_unix_session_new(sessionId.constData());
    else subject = polkit_unix_session_new_for_process_sync(getpid(), nullptr, &error);
    if (!subject) {
        qWarning("zirah-shell: no login session, so no password prompts: %s", error ? error->message : "?");
        g_clear_error(&error);
        return;
    }
    auto *listener = static_cast<ZirahListener *>(g_object_new(zirah_listener_get_type(), nullptr));
    listener->owner = this;
    m_listener = listener;
    m_handle = polkit_agent_listener_register(POLKIT_AGENT_LISTENER(listener), POLKIT_AGENT_REGISTER_FLAGS_NONE, subject,
                                              "/org/zirah/PolicyKit1/AuthenticationAgent", nullptr, &error);
    if (!m_handle) {
        qWarning("zirah-shell: couldn't become the session's polkit agent: %s", error ? error->message : "?");
        g_clear_error(&error);
    }
    g_object_unref(subject);
}

AdminAgent::~AdminAgent()
{
    if (m_handle) polkit_agent_listener_unregister(m_handle);
    while (!m_queue.isEmpty()) finish(false, true);
    if (m_listener) {
        static_cast<ZirahListener *>(m_listener)->owner = nullptr;
        g_object_unref(m_listener);
    }
    if (s_instance == this) s_instance = nullptr;
}

AdminAgent *AdminAgent::instance() { return s_instance; }

void AdminAgent::begin(GTask *task, const QString &actionId, const QString &message, const QVariantMap &details,
                       const QString &cookie, GList *identities, GCancellable *cancellable)
{
    auto *p = new Pending;
    p->task = task;
    p->action = actionId;
    p->message = message;
    p->details = details;
    p->asker = describeAsker(details);
    p->pkexec = askwords::commandOf(actionId, message);
    if (p->pkexec.shortened)
        if (const QString whole = wholePkexecCommand(details, message); !whole.isEmpty()) p->pkexec = {true, whole, p->pkexec.user, false};
    p->cookie = cookie;
    // Ask for the person's own password when they are an administrator,
    // otherwise for the first administrator's.
    for (GList *l = identities; l; l = l->next) {
        auto *id = static_cast<PolkitIdentity *>(l->data);
        if (!POLKIT_IS_UNIX_USER(id)) continue;
        const uid_t uid = uid_t(polkit_unix_user_get_uid(POLKIT_UNIX_USER(id)));
        if (!p->identity || uid == getuid()) {
            if (p->identity) g_object_unref(p->identity);
            p->identity = static_cast<PolkitIdentity *>(g_object_ref(id));
            p->user = displayName(uid);
            if (uid == getuid()) break;
        }
    }
    if (!p->identity) {
        g_task_return_new_error(task, POLKIT_ERROR, POLKIT_ERROR_FAILED, "No user to ask for a password");
        g_object_unref(task);
        delete p;
        return;
    }
    if (cancellable) {
        p->cancellable = static_cast<GCancellable *>(g_object_ref(cancellable));
        p->cancelId = g_cancellable_connect(cancellable, G_CALLBACK(onCancelled), this, nullptr);
    }
    m_queue.append(p);
    if (m_queue.size() == 1) {
        if (!m_preparedPassword.isEmpty() && m_preparedAction == p->action) {
            p->prepared = true;
            startSession(QString::fromUtf8(m_preparedPassword));
        } else {
            emit requestChanged();
            // Ask PAM now, so a finger works before anything is typed
            if (fingersHere()) startSession(QString());
        }
    }
}

// Some things ask for the person's own password, whoever they are, not for an
// administrator (auth_self): clearing their older versions, their fingerprints.
// Zirah's own actions say so in their policy files.
static bool asksSelf(const QString &action)
{
    static QHash<QString, bool> known;
    if (!action.startsWith(QLatin1String("org.zirah."))) return false;
    if (const auto it = known.constFind(action); it != known.constEnd()) return *it;
    bool self = false;
    const QDir dir(QStringLiteral("/usr/share/polkit-1/actions"));
    for (const QString &name : dir.entryList({QStringLiteral("org.zirah.*.policy")}, QDir::Files)) {
        QFile f(dir.filePath(name));
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QString text = QString::fromUtf8(f.read(1 << 18));
        const qsizetype at = text.indexOf(QLatin1String("<action id=\"") + action + u'"');
        if (at < 0) continue;
        const qsizetype end = text.indexOf(QLatin1String("</action>"), at), active = text.indexOf(QLatin1String("<allow_active>"), at);
        self = active > 0 && active < end && QStringView(text).mid(active + 14).trimmed().startsWith(QLatin1String("auth_self"));
        break;
    }
    return known[action] = self;
}

QVariantMap AdminAgent::request() const
{
    if (!m_demo.isEmpty()) return m_demo;
    if (m_queue.isEmpty() || m_queue.first()->prepared) return {};
    const Pending *p = m_queue.first();
    QString program = p->details.value("program").toString();
    if (program.isEmpty()) program = p->details.value("command_line").toString().section(' ', 0, 0);
    if (program.isEmpty()) program = p->asker.value("program").toString();
    QVariantMap r{{"message", askwords::what(p->action, p->message)}, {"action", p->action}, {"user", p->user}, {"program", program}, {"own", asksSelf(p->action)}};
    if (p->asker.contains("command")) {
        // sudo (run0): what is being approved (describeAsker())
        r.insert("program", QStringLiteral("run0"));
        for (const char *key : {"app", "command", "shell", "asUser", "doubt"}) r.insert(QLatin1String(key), p->asker.value(QLatin1String(key)));
    } else if (const askwords::Command &c = p->pkexec; c.ok) {
        // pkexec with no words of the program's own: the same card as sudo's, with the
        // command (pkexec's own word, which runs as root: nothing could reach into it)
        r.insert("program", QStringLiteral("pkexec"));
        r.insert("app", p->asker.value("app"));
        r.insert("command", c.command);
        r.insert("shell", false);
        r.insert("doubt", false);
        r.insert("asUser", c.user);
        r.insert("unsaid", c.shortened);
    } else if (askwords::runsAnything(p->action, p->message)) {
        // A service of the asker's own making: anything at all, as the administrator, and
        // nobody says what (systemd-run, or a program that asks systemd itself)
        r.insert("app", p->asker.value("app"));
        r.insert("command", QString());
        r.insert("shell", false);
        r.insert("doubt", false);
        r.insert("asUser", QString());
        r.insert("unsaid", true);
    } else if (!p->asker.value("app").toString().isEmpty()) {
        r.insert("app", p->asker.value("app"));
    }
    return r;
}

void AdminAgent::startSession(const QString &password)
{
    if (m_queue.isEmpty() || m_session) return;
    Pending *p = m_queue.first();
    m_password = password.toUtf8();
    m_haveAnswer = !password.isEmpty();
    m_promptWaiting = false;
    m_fingerToken.clear();
    setFinger({});
    m_sessionError.clear();
    m_session = polkit_agent_session_new(p->identity, p->cookie.toUtf8().constData());
    g_signal_connect(m_session, "request", G_CALLBACK(onSessionRequest), this);
    g_signal_connect(m_session, "completed", G_CALLBACK(onSessionCompleted), this);
    g_signal_connect(m_session, "show-error", G_CALLBACK(onSessionError), this);
    g_signal_connect(m_session, "show-info", G_CALLBACK(onSessionInfo), this);
    emit checkingChanged();
    polkit_agent_session_initiate(m_session);
}

void AdminAgent::onSessionRequest(PolkitAgentSession *session, const char *, int, void *self)
{
    auto *a = static_cast<AdminAgent *>(self);
    if (a->m_haveAnswer || a->m_finger == QLatin1String("matched")) {
        // The typed password, or nothing after a finger matched (PAM's step
        // then asks the finger broker itself)
        a->m_lastWasFinger = !a->m_haveAnswer;
        polkit_agent_session_response(session, a->m_haveAnswer ? a->m_password.constData() : "");
        a->m_password.fill('\0');
        a->m_password.clear();
        a->m_haveAnswer = false;
        return;
    }
    // "Password, or touch the reader": the card waits for whichever comes first
    a->m_promptWaiting = true;
    emit a->checkingChanged();
}

// PAM's information: Zirah's finger step names its question by a token
void AdminAgent::onSessionInfo(PolkitAgentSession *, const char *text, void *self)
{
    auto *a = static_cast<AdminAgent *>(self);
    const QString t = QString::fromUtf8(text);
    if (const QLatin1String pre("zirah-finger:"); t.startsWith(pre)) {
        a->m_fingerToken = t.mid(pre.size()).trimmed();
        a->setFinger(QStringLiteral("waiting"));
    }
}

void AdminAgent::setFinger(const QString &state, int tries)
{
    if (m_finger == state && m_fingerTries == tries) return;
    m_finger = state;
    m_fingerTries = tries;
    emit fingerChanged();
}

void AdminAgent::fingerState(const QString &token, const QString &state, const QString &json)
{
    if (token.isEmpty() || token != m_fingerToken) return;
    const int tries = QJsonDocument::fromJson(json.toUtf8()).object().value(QLatin1String("tries")).toInt();
    setFinger(state == QLatin1String("stopped") ? QString() : state, tries);
    if (state == QLatin1String("matched") && m_session && m_promptWaiting) {
        m_promptWaiting = false;
        m_lastWasFinger = true;
        setError({});
        emit checkingChanged();
        polkit_agent_session_response(m_session, "");
    }
}

void AdminAgent::onSessionError(PolkitAgentSession *, const char *text, void *self)
{
    static_cast<AdminAgent *>(self)->m_sessionError = QString::fromUtf8(text);
}

void AdminAgent::onSessionCompleted(PolkitAgentSession *session, int gained, void *self)
{
    auto *a = static_cast<AdminAgent *>(self);
    // The session is let go of after its own signal has returned
    g_signal_handlers_disconnect_by_data(session, self);
    QMetaObject::invokeMethod(a, [session] { g_object_unref(session); }, Qt::QueuedConnection);
    a->m_session = nullptr;
    emit a->checkingChanged();
    if (a->m_queue.isEmpty()) return;
    Pending *p = a->m_queue.first();
    a->m_promptWaiting = false;
    if (gained) {
        const bool prepared = p->prepared;
        a->finish(true, false);
        if (prepared) emit a->preparedAccepted();
        return;
    }
    a->setError(a->m_lastWasFinger ? tr("Not a match. Try again, or type the password.") : tr("That password isn’t right. Try again."));
    a->m_lastWasFinger = false;
    if (p->prepared) {
        a->m_preparedPassword.fill('\0');
        a->m_preparedPassword.clear();
        emit a->preparedFailed(a->m_error);
        return;
    }
    // Ask again at once, so the finger keeps working while the message shows
    if (fingersHere())
        QMetaObject::invokeMethod(a, [a] { if (!a->m_queue.isEmpty() && !a->m_session) a->startSession(QString()); }, Qt::QueuedConnection);
}

void AdminAgent::onCancelled(GCancellable *cancellable, void *self)
{
    // polkit gave up on the request (the program asking went away). This can
    // run inside g_cancellable_connect(), so the work waits for the event loop.
    auto *a = static_cast<AdminAgent *>(self);
    QMetaObject::invokeMethod(a, [a, cancellable] {
        for (int i = 0; i < a->m_queue.size(); ++i) {
            if (a->m_queue.at(i)->cancellable != cancellable) continue;
            if (i == 0) {
                // cancel() lets the session go before cancelling it: cancelled while
                // still connected, its "completed" ran at once, counted as a wrong
                // password and started a new session for a request that was ending
                a->cancel();
            } else {
                Pending *p = a->m_queue.takeAt(i);
                g_task_return_new_error(p->task, POLKIT_ERROR, POLKIT_ERROR_CANCELLED, "Cancelled");
                g_object_unref(p->task);
                g_cancellable_disconnect(p->cancellable, p->cancelId);
                g_object_unref(p->cancellable);
                g_object_unref(p->identity);
                delete p;
            }
            return;
        }
    }, Qt::QueuedConnection);
}

void AdminAgent::respond(const QString &password)
{
    if (m_queue.isEmpty()) return;
    setError({});
    // The question is open and waiting: the password answers it
    if (m_session && m_promptWaiting) {
        m_promptWaiting = false;
        m_lastWasFinger = false;
        emit checkingChanged();
        QByteArray pw = password.toUtf8();
        polkit_agent_session_response(m_session, pw.constData());
        pw.fill('\0');
        return;
    }
    if (m_session) {
        // Not asked yet: it goes in when PAM asks
        m_password = password.toUtf8();
        m_haveAnswer = true;
        return;
    }
    startSession(password);
}

void AdminAgent::cancel()
{
    if (m_queue.isEmpty()) return;
    m_promptWaiting = false;
    m_haveAnswer = false;
    m_fingerToken.clear();
    setFinger({});
    if (m_session) {
        g_signal_handlers_disconnect_by_data(m_session, this);
        polkit_agent_session_cancel(m_session);
        g_object_unref(m_session);
        m_session = nullptr;
        emit checkingChanged();
    }
    finish(false, true);
}

void AdminAgent::finish(bool ok, bool cancelled)
{
    if (m_queue.isEmpty()) return;
    Pending *p = m_queue.takeFirst();
    // An app in a locker that asked: a line in its diary (src/diary), before its process goes on
    if (LockerDiary *d = LockerDiary::instance())
        d->asked(p->details.value(QStringLiteral("polkit.subject-pid")).toLongLong(), p->action, p->message, ok);
    if (ok) g_task_return_boolean(p->task, TRUE);
    else g_task_return_new_error(p->task, POLKIT_ERROR, cancelled ? POLKIT_ERROR_CANCELLED : POLKIT_ERROR_FAILED,
                                 "Authentication dialog was dismissed by the user");
    g_object_unref(p->task);
    if (p->cancellable) {
        g_cancellable_disconnect(p->cancellable, p->cancelId);
        g_object_unref(p->cancellable);
    }
    g_object_unref(p->identity);
    if (p->prepared) unprepare();
    delete p;
    setError({});
    emit requestChanged();
    m_fingerToken.clear();
    setFinger({});
    // The next one waiting
    if (!m_queue.isEmpty()) {
        Pending *next = m_queue.first();
        if (!m_preparedPassword.isEmpty() && m_preparedAction == next->action) {
            next->prepared = true;
            startSession(QString::fromUtf8(m_preparedPassword));
        } else if (!m_session && fingersHere()) {
            startSession(QString());
        }
    }
}

void AdminAgent::prepare(const QString &actionId, const QString &password)
{
    m_preparedAction = actionId;
    m_preparedPassword = password.toUtf8();
}

void AdminAgent::unprepare()
{
    m_preparedAction.clear();
    m_preparedPassword.fill('\0');
    m_preparedPassword.clear();
}

bool AdminAgent::retryPrepared(const QString &password)
{
    if (m_queue.isEmpty() || !m_queue.first()->prepared || m_session) return false;
    // (a prepared request asks for its password again with a new conversation)
    setError({});
    startSession(password);
    return true;
}

void AdminAgent::setError(const QString &e)
{
    if (m_error == e) return;
    m_error = e;
    emit errorChanged();
}
