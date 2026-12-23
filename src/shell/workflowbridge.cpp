#include "workflowbridge.h"

#include "clipwatch.h"
#include "notifications.h"
#include "opener.h"
#include "sessionsettings.h"
#include "shell.h"
#include "shortcuts.h"
#include "trust.hpp"
#include "wayfire.h"
#include "wayfireini.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QTimer>
#include <QXmlStreamReader>
#include <algorithm>
#include <functional>

#ifdef Q_OS_LINUX
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <thread>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace
{
const char kRunner[] = "/usr/libexec/zirah-workflow-run";
const char kAgent[] = "/usr/libexec/zirah-workflows-agent";
const QString kAgentName = QStringLiteral("org.zirah.WorkflowsAgent");
const QString kAgentPath = QStringLiteral("/org/zirah/WorkflowsAgent");
const QString kAgentIface = QStringLiteral("org.zirah.WorkflowsAgent1");
// The runner's own profile; its "Run a command" child is zirah-workflow-run//command
const QString kRunnerProfile = QStringLiteral("zirah-workflow-run");
constexpr qint64 kMostText = qint64(8) << 20;

WorkflowBridge *s_instance = nullptr;

QString tr(const char *s) { return QCoreApplication::translate("WorkflowBridge", s); }

QJsonDocument parse(const QString &json) { return QJsonDocument::fromJson(json.toUtf8()); }

// ---- Who is calling ----------------------------------------------------------------------------

struct Caller
{
    pid_t pid = 0;
    uid_t uid = uid_t(-1);
    int pidfd = -1;   // the bus's (ProcessFD), or one opened here
    QDBusUnixFileDescriptor busFd;
    bool own = false;
    Caller() = default;
    Caller(const Caller &) = delete;
    Caller &operator=(const Caller &) = delete;
    ~Caller()
    {
#ifdef Q_OS_LINUX
        if (own && pidfd >= 0) ::close(pidfd);
#endif
    }
};

// The bus's word on a connection: its user, process and (when the bus hands
// one out) a pidfd for that process, so a pid used again meanwhile doesn't pass
bool credentialsOf(const QString &sender, Caller *c)
{
#ifdef Q_OS_LINUX
    if (sender.isEmpty()) return false;
    QDBusMessage ask = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                      QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetConnectionCredentials"));
    ask << sender;
    const QDBusMessage reply = QDBusConnection::sessionBus().call(ask, QDBus::Block, 3000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return false;
    const QVariantMap creds = qdbus_cast<QVariantMap>(reply.arguments().constFirst());
    bool okUid = false, okPid = false;
    const uint uid = creds.value(QStringLiteral("UnixUserID")).toUInt(&okUid);
    const uint pid = creds.value(QStringLiteral("ProcessID")).toUInt(&okPid);
    if (!okUid || !okPid || pid == 0) return false;
    c->pid = pid_t(pid);
    c->uid = uid_t(uid);
    const QVariant fd = creds.value(QStringLiteral("ProcessFD"));
    if (fd.isValid()) c->busFd = qdbus_cast<QDBusUnixFileDescriptor>(fd);
    if (c->busFd.isValid()) c->pidfd = c->busFd.fileDescriptor();
    else {
        c->pidfd = int(::syscall(SYS_pidfd_open, c->pid, 0));
        c->own = true;
    }
    return c->pidfd >= 0;
#else
    Q_UNUSED(sender) Q_UNUSED(c)
    return false;
#endif
}

// The pidfd's process hasn't ended (a pidfd turns readable when it does)
bool alive(int pidfd)
{
#ifdef Q_OS_LINUX
    pollfd p{pidfd, POLLIN, 0};
    return pidfd >= 0 && ::poll(&p, 1, 0) == 0;
#else
    Q_UNUSED(pidfd)
    return false;
#endif
}

QByteArray readSmall(const QString &path, qint64 most = 64 * 1024)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(most) : QByteArray();
}

// The process's AppArmor label ("zirah-workflow-run (enforce)")
QString labelOf(pid_t pid) { return QString::fromUtf8(readSmall(QStringLiteral("/proc/%1/attr/current").arg(pid))).trimmed(); }
bool appArmorOn() { return QFileInfo::exists(QStringLiteral("/sys/kernel/security/apparmor/profiles")); }

// The runner reads its workflows under its own HOME (src/workflows/core/flow.cpp):
// it must be the shell's, or the shell would check one file and it would run another
bool sameHome(pid_t pid, uid_t uid)
{
    QString home;
    for (const QByteArray &v : readSmall(QStringLiteral("/proc/%1/environ").arg(pid), 1 << 20).split('\0'))
        if (v.startsWith("HOME=")) home = QFile::decodeName(v.mid(5));
    if (home.isEmpty()) {
        const passwd *pw = ::getpwuid(uid);
        if (pw && pw->pw_dir) home = QFile::decodeName(pw->pw_dir);
    }
    const QString theirs = QFileInfo(home).canonicalFilePath(), mine = QFileInfo(QDir::homePath()).canonicalFilePath();
    return !theirs.isEmpty() && theirs == mine;
}

// What the runner runs, read from its command line as its own main() reads
// it (src/workflows/engine/main.cpp): the workflow's id, and whether its
// results go back to whoever started it (--print, --json) or it only tries
QString flowOfRunner(pid_t pid, bool *tryOnly, bool *handsBack)
{
    *tryOnly = false;
    *handsBack = false;
    QList<QByteArray> raw = readSmall(QStringLiteral("/proc/%1/cmdline").arg(pid), 1 << 20).split('\0');
    if (!raw.isEmpty() && raw.last().isEmpty()) raw.removeLast();
    QStringList args;
    for (const QByteArray &a : std::as_const(raw)) args.append(QString::fromLocal8Bit(a));
    args = args.mid(1);
    if (args.value(0) == QLatin1String("--list")) return {};
    while (!args.isEmpty() && args.first().startsWith(QLatin1String("--"))) {
        const QString a = args.takeFirst();
        if (a == QLatin1String("--try")) *tryOnly = true;
        else if (a == QLatin1String("--json") || a == QLatin1String("--print")) *handsBack = true;
        else if (a == QLatin1String("--quiet") || a == QLatin1String("--text-stdin")) continue;
        else if ((a == QLatin1String("--text") || a == QLatin1String("--detail") || a == QLatin1String("--by") || a == QLatin1String("--again")
                  || a == QLatin1String("--work")) && !args.isEmpty())
            args.removeFirst();
        else if (a == QLatin1String("--")) break;
        else return {};   // the runner stops at it
    }
    return args.value(0);
}

// As src/workflows/core/flow.cpp's validId
bool validId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9](?:[a-z0-9-]{0,37}[a-z0-9])?$"));
    return re.match(id).hasMatch();
}

// The workflow's file as it is now was allowed (src/workflows/core/trust.cpp's
// isAllowed: allowed.json keeps the sha256 of the file's bytes) and has a box
// doing @action; its name in *name
// A plain file of the person's, at most @most bytes: never a link, a pipe or a
// device (one that never ends would hold up the desktop)
bool readPlainFile(const QString &path, qint64 most, QByteArray *out)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st{};
    bool ok = ::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == ::getuid() && st.st_size <= most;
    if (ok) {
        out->resize(qsizetype(most) + 1);
        qint64 got = 0;
        while (got <= most) {
            const ssize_t n = ::read(fd, out->data() + got, size_t(most + 1 - got));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) { ok = n == 0; break; }
            got += n;
        }
        ok = ok && got <= most;
        out->resize(ok ? qsizetype(got) : 0);
    }
    ::close(fd);
    return ok;
}

bool allowedWithBox(const QString &id, const QString &action, QString *name)
{
    if (!validId(id)) return false;
    QByteArray bytes, allowedBytes;
    if (!readPlainFile(QDir::homePath() + QStringLiteral("/.config/zirah/workflows/") + id + QStringLiteral(".fxflow"), 8 << 20, &bytes)) return false;
    const QByteArray hash = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    if (!readPlainFile(QDir::homePath() + QStringLiteral("/.local/state/zirah/workflows/allowed.json"), 4 << 20, &allowedBytes)) return false;
    const QJsonObject allowed = QJsonDocument::fromJson(allowedBytes).object();
    if (allowed.value(id).toString().toLatin1() != hash) return false;
    const QJsonObject flow = QJsonDocument::fromJson(bytes).object();
    *name = flow.value(QLatin1String("name")).toString();
    for (const QJsonValue &n : flow.value(QLatin1String("nodes")).toArray())
        if (n.toObject().value(QLatin1String("action")).toString() == action) return true;
    return false;
}

// The screen is locked (as security.cpp tells it)
bool lockedNow()
{
    const QDir proc(QStringLiteral("/proc"));
    const uint me = getuid();
    for (const QString &pid : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!pid.front().isDigit() || QFileInfo(proc.filePath(pid)).ownerId() != me) continue;
        const QByteArray name = readSmall(proc.filePath(pid) + QStringLiteral("/comm"), 64).trimmed();
        if (name == "zirah-lock" || name == "swaylock") return true;
    }
    return false;
}

// ---- The agent ---------------------------------------------------------------------------------

// The agent's own connection, once its owner is checked: calls go to it, not
// to whoever holds the name a moment later
QString verifiedAgent()
{
#ifdef Q_OS_LINUX
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    if (!bus) return {};
    const QDBusReply<QString> owner = bus->serviceOwner(kAgentName);
    if (!owner.isValid() || owner.value().isEmpty()) return {};
    Caller c;
    if (!credentialsOf(owner.value(), &c) || c.uid != ::getuid()) return {};
    if (!zirah_trust::runs(c.pid, kAgent)) { qWarning("zirah-shell: %s (pid %d) isn't %s", qPrintable(kAgentName), int(c.pid), kAgent); return {}; }
    const std::string why = zirah_trust::distrust(c.pid, kAgent);
    if (!why.empty()) { qWarning("zirah-shell: not using Zirah Workflows' agent: it %s", why.c_str()); return {}; }
    return alive(c.pidfd) ? owner.value() : QString();
#else
    return {};
#endif
}

QDBusMessage agentCall(const QString &to, const QString &member)
{
    return QDBusMessage::createMethodCall(to, kAgentPath, kAgentIface, member);
}

// ---- Keys ----------------------------------------------------------------------------------------

const QHash<QString, QString> &namedKeys()
{
    static const QHash<QString, QString> k{
        {"Space", "KEY_SPACE"}, {"Enter", "KEY_ENTER"}, {"Tab", "KEY_TAB"}, {"Left", "KEY_LEFT"}, {"Right", "KEY_RIGHT"}, {"Up", "KEY_UP"}, {"Down", "KEY_DOWN"},
        {",", "KEY_COMMA"}, {".", "KEY_DOT"}, {"/", "KEY_SLASH"}, {";", "KEY_SEMICOLON"}, {"'", "KEY_APOSTROPHE"}, {"[", "KEY_LEFTBRACE"},
        {"]", "KEY_RIGHTBRACE"}, {"-", "KEY_MINUS"}, {"=", "KEY_EQUAL"}, {"`", "KEY_GRAVE"}, {"\\", "KEY_BACKSLASH"}};
    return k;
}

// ---- The clipboard box on the bus ------------------------------------------------------------------

class WorkflowClipboardBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Shell.WorkflowClipboard")
public:
    explicit WorkflowClipboardBus(WorkflowBridge *b) : QObject(b), m_b(b) {}

public slots:
    // What you copied goes back through the socket the runner hands over, not
    // in the reply: a program that watches the session bus sees every reply,
    // while a copy of this end of the socket can only send into it, never read
    // what the shell writes (the runner keeps the other end). Its length
    // first (8 bytes, big-endian), then the text in UTF-8.
    void Text(const QDBusUnixFileDescriptor &out, const QDBusMessage &msg)
    {
        if (!allowed(msg, QStringLiteral("clip.get"))) return;
        struct stat st{};
        int type = 0;
        socklen_t len = sizeof type;
        if (!out.isValid() || ::fstat(out.fileDescriptor(), &st) != 0 || !S_ISSOCK(st.st_mode)
            || ::getsockopt(out.fileDescriptor(), SOL_SOCKET, SO_TYPE, &type, &len) != 0 || type != SOCK_STREAM) {
            refuse(msg, QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs"), QStringLiteral("Text takes the runner's end of a stream socket"));
            return;
        }
        const QDBusMessage call = msg;
        whenReady(msg, [call, out](ClipboardWatch *w) {
            bool secret = false;
            const QString text = w->currentText(&secret);
            if (secret) {
                QDBusConnection::sessionBus().send(call.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.AccessDenied"),
                                                                         tr("What you copied last is secret (a password): it isn’t handed on")));
                return;
            }
            const int fd = ::fcntl(out.fileDescriptor(), F_DUPFD_CLOEXEC, 3);
            if (fd < 0) {
                QDBusConnection::sessionBus().send(call.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.Failed"), tr("The clipboard isn’t there right now")));
                return;
            }
            // Written on a thread of its own: a runner that doesn't read must not hold up the desktop
            std::thread([fd, data = text.left(int(kMostText)).toUtf8()] {
                const timeval most{10, 0};
                ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &most, sizeof most);
                const quint64 n = quint64(data.size());
                char head[8];
                for (int i = 0; i < 8; ++i) head[i] = char((n >> (56 - 8 * i)) & 0xff);
                const auto all = [fd](const char *p, size_t left) {
                    while (left > 0) {
                        const ssize_t sent = ::send(fd, p, left, MSG_NOSIGNAL);
                        if (sent < 0 && errno == EINTR) continue;
                        if (sent <= 0) return false;
                        p += sent;
                        left -= size_t(sent);
                    }
                    return true;
                };
                if (all(head, sizeof head)) all(data.constData(), size_t(data.size()));
                ::close(fd);
            }).detach();
            QDBusConnection::sessionBus().send(call.createReply());
        });
    }

    void SetText(const QString &text, const QDBusMessage &msg)
    {
        if (!allowed(msg, QStringLiteral("clip.put"))) return;
        if (text.size() > kMostText) { refuse(msg, QStringLiteral("org.freedesktop.DBus.Error.LimitsExceeded"), tr("That’s too much text for the clipboard")); return; }
        const QDBusMessage call = msg;
        whenReady(msg, [call, text](ClipboardWatch *w) {
            w->setText(text, QStringLiteral("workflow"));
            QDBusConnection::sessionBus().send(call.createReply());
        });
    }

private:
    // The clipboard as it is now, once the shell's link to it is up and has
    // read the latest copy (the link starts on first use: clipwatch.h); two
    // seconds at most
    void whenReady(const QDBusMessage &msg, const std::function<void(ClipboardWatch *)> &then)
    {
        msg.setDelayedReply(true);
        const QDBusMessage call = msg;
        const QDeadlineTimer deadline(2000);
        const auto settled = [] {
            ClipboardWatch *w = ClipboardWatch::instance();
            return w && w->ready() && w->seenSelection() && !w->reading();
        };
        const auto finish = [call, then, settled] {
            ClipboardWatch *w = ClipboardWatch::instance();
            if (settled()) then(w);
            else QDBusConnection::sessionBus().send(call.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.Failed"), tr("The clipboard isn’t there right now")));
        };
        if (settled()) { finish(); return; }
        auto *tick = new QTimer(this);
        connect(tick, &QTimer::timeout, this, [tick, deadline, settled, finish] {
            if (!settled() && !deadline.hasExpired()) return;
            tick->stop();
            tick->deleteLater();
            finish();
        });
        tick->start(40);
    }

    bool allowed(const QDBusMessage &msg, const QString &action)
    {
        const QString why = m_b->clipboardRefusal(msg, action);
        if (why.isEmpty()) return true;
        qWarning("zirah-shell: the clipboard box refused %s: %s", qPrintable(msg.service()), qPrintable(why));
        refuse(msg, QStringLiteral("org.freedesktop.DBus.Error.AccessDenied"),
               why.startsWith(u'!') ? why.mid(1) : tr("Only a workflow you allowed, with a clipboard box in it, may use the clipboard"));
        return false;
    }
    static void refuse(const QDBusMessage &msg, const QString &error, const QString &why)
    {
        msg.setDelayedReply(true);
        QDBusConnection::sessionBus().send(msg.createErrorReply(error, why));
    }
    WorkflowBridge *m_b;
};
}   // namespace

// ---- The bridge ----------------------------------------------------------------------------------

WorkflowBridge *WorkflowBridge::instance() { return s_instance; }

WorkflowBridge *WorkflowBridge::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new WorkflowBridge;
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

WorkflowBridge::WorkflowBridge(QObject *parent) : QObject(parent)
{
    s_instance = this;
#ifdef Q_OS_LINUX
    // Recognised from the start, before any add-on joins /usr (trust.hpp)
    zirah_trust::remember_system_file(kRunner);
    zirah_trust::remember_system_file(kAgent);
#endif
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.registerObject(QStringLiteral("/org/zirah/Shell/WorkflowClipboard"), new WorkflowClipboardBus(this), QDBusConnection::ExportAllSlots);
    // The agent's news: its list (allowed workflows, their keys) and what runs
    bus.connect(kAgentName, kAgentPath, kAgentIface, QStringLiteral("Changed"), this, SLOT(readList()));
    bus.connect(kAgentName, kAgentPath, kAgentIface, QStringLiteral("RunningChanged"), this, SLOT(readRunning()));
    auto *watcher = new QDBusServiceWatcher(kAgentName, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &now) {
        if (now.isEmpty()) {
            m_all.clear();
            m_startable.clear();
            m_runs.clear();
            unregisterKeys();
            emit listChanged();
            emit runsChanged();
            return;
        }
        QTimer::singleShot(300, this, [this] { readList(); readRunning(); });
    });
    // Keys go on a Wayfire connection of the bridge's own: pressed, Wayfire tells this one
    m_ipc = new WayfireIpc(this);
    connect(m_ipc, &WayfireIpc::connectedChanged, this, [this] {
        m_bindings.clear();   // a new connection holds none of the old ones
        if (m_ipc->connected()) registerKeys();
    });
    connect(m_ipc, &WayfireIpc::event, this, [this](const QString &name, const QJsonObject &data) {
        if (name == QLatin1String("command-binding")) pressed(qint64(data.value(QLatin1String("binding-id")).toDouble()));
    });
    QTimer::singleShot(2000, this, [this] { readList(); readRunning(); });
}

WorkflowBridge::~WorkflowBridge()
{
    if (s_instance == this) s_instance = nullptr;
}

int WorkflowBridge::running() const
{
    int n = 0;
    for (const QVariant &r : m_runs) n += r.toMap().value(QStringLiteral("state")).toString() == QLatin1String("running") ? 1 : 0;
    return n;
}

void WorkflowBridge::readList()
{
    const QString agent = verifiedAgent();
    if (agent.isEmpty()) return;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(agentCall(agent, QStringLiteral("List")), 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage) return;
        m_all = parse(r.arguments().value(0).toString()).array().toVariantList();
        QVariantList startable;
        for (const QVariant &v : std::as_const(m_all)) {
            const QVariantMap f = v.toMap();
            const QStringList starters = f.value(QStringLiteral("starters")).toStringList();
            // The bar's panel and Search offer the ones you start yourself
            const bool search = starters.contains(QStringLiteral("search"));
            if (!f.value(QStringLiteral("fromBar")).toBool() || (!search && !starters.contains(QStringLiteral("shortcut")))) continue;
            startable.append(QVariantMap{{"id", f.value("id")}, {"name", f.value("name")}, {"hue", f.value("hue")}, {"search", search},
                                         {"keys", f.value("shortcut")}});
        }
        std::sort(startable.begin(), startable.end(), [](const QVariant &a, const QVariant &b) {
            return QString::localeAwareCompare(a.toMap().value("name").toString(), b.toMap().value("name").toString()) < 0;
        });
        m_startable = startable;
        emit listChanged();
        registerKeys();
    });
}

void WorkflowBridge::readRunning()
{
    const QString agent = verifiedAgent();
    if (agent.isEmpty()) return;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(agentCall(agent, QStringLiteral("Running")), 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage) return;
        QVariantList runs = parse(r.arguments().value(0).toString()).array().toVariantList();
        std::sort(runs.begin(), runs.end(), [](const QVariant &a, const QVariant &b) {
            const QVariantMap x = a.toMap(), y = b.toMap();
            const bool xr = x.value("state").toString() == QLatin1String("running"), yr = y.value("state").toString() == QLatin1String("running");
            if (xr != yr) return xr;
            return x.value("since").toDouble() < y.value("since").toDouble();
        });
        m_runs = runs;
        emit runsChanged();
    });
}

void WorkflowBridge::stop(const QString &flowId)
{
    const QString agent = verifiedAgent();
    if (agent.isEmpty() || !validId(flowId)) return;
    QDBusMessage m = agentCall(agent, QStringLiteral("Stop"));
    m << flowId;
    QDBusConnection::sessionBus().asyncCall(m, 5000);
}

void WorkflowBridge::start(const QString &flowId, const QString &by)
{
    if (by != QLatin1String("bar") && by != QLatin1String("search") && by != QLatin1String("shortcut")) return;
    const QString agent = verifiedAgent();
    if (agent.isEmpty()) { setProblem(tr("Zirah Workflows isn’t running")); return; }
    QDBusMessage m = agentCall(agent, QStringLiteral("Run"));
    m << flowId << by;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        // Run answers "" when it started, or why it didn't
        const QString why = r.type() == QDBusMessage::ReplyMessage ? r.arguments().value(0).toString() : r.errorMessage();
        if (!why.isEmpty()) setProblem(why);
    });
}

void WorkflowBridge::setProblem(const QString &why)
{
    m_problem = why;
    emit problemChanged();
    QTimer::singleShot(6000, this, [this, why] {
        if (m_problem != why) return;
        m_problem.clear();
        emit problemChanged();
    });
}

void WorkflowBridge::openApp(const QString &flowId)
{
    QStringList argv{QStringLiteral("zirah-workflows")};
    if (validId(flowId)) argv << QStringLiteral("--open") << flowId;
    zirah::launchDetached(argv, QStringLiteral("zirah-workflows"));
}

QVariantList WorkflowBridge::find(const QString &query, int most) const
{
    const QStringList words = query.toCaseFolded().split(u' ', Qt::SkipEmptyParts);
    QVariantList out;
    if (words.isEmpty()) return out;
    for (const QVariant &v : m_startable) {
        const QVariantMap f = v.toMap();
        if (!f.value(QStringLiteral("search")).toBool()) continue;
        const QString name = f.value(QStringLiteral("name")).toString().toCaseFolded();
        bool all = true;
        for (const QString &w : words) all &= name.contains(w);
        if (!all) continue;
        out.append(f);
        if (out.size() >= most) break;
    }
    return out;
}

// ---- Keys ----------------------------------------------------------------------------------------

QString WorkflowBridge::wayfireKeys(const QString &keys, bool *reserved)
{
    if (reserved) *reserved = false;
    const QStringList parts = keys.split(u'+');
    if (parts.size() < 2) return {};
    bool super = false, ctrl = false, alt = false, shift = false;
    for (int i = 0; i < parts.size() - 1; ++i) {
        const QString &m = parts.at(i);
        bool *flag = m == QLatin1String("Super") ? &super : m == QLatin1String("Ctrl") ? &ctrl : m == QLatin1String("Alt") ? &alt
                   : m == QLatin1String("Shift") ? &shift : nullptr;
        if (!flag || *flag) return {};   // unknown, or twice
        *flag = true;
    }
    // Super, or Ctrl and Alt together: other keys belong to apps
    if (!super && !(ctrl && alt)) return {};
    const QString k = parts.last();
    QString key;
    static const QRegularExpression letterOrDigit(QStringLiteral("^[A-Z0-9]$")), fkey(QStringLiteral("^F([1-9]|1[0-2])$"));
    if (letterOrDigit.match(k).hasMatch()) key = QStringLiteral("KEY_") + k;
    else if (fkey.match(k).hasMatch()) {
        if (!super) {   // Ctrl+Alt+F1…F12 switch to the text consoles
            if (reserved) *reserved = true;
            return {};
        }
        key = QStringLiteral("KEY_") + k;
    } else key = namedKeys().value(k);
    if (key.isEmpty()) return {};
    // The lock's own keys
    if (super && !ctrl && !alt && !shift && key == QLatin1String("KEY_L")) {
        if (reserved) *reserved = true;
        return {};
    }
    QStringList out;
    if (super) out << QStringLiteral("<super>");
    if (ctrl) out << QStringLiteral("<ctrl>");
    if (alt) out << QStringLiteral("<alt>");
    if (shift) out << QStringLiteral("<shift>");
    out << key;
    return out.join(u' ');
}

QString WorkflowBridge::normalised(const QString &binding)
{
    QStringList toks;
    for (const QString &t : binding.split(u' ', Qt::SkipEmptyParts)) {
        // "<super><shift>" written together, "<Super>", "<control>"
        static const QRegularExpression mod(QStringLiteral("<([^>]+)>"));
        if (t.startsWith(u'<')) {
            auto it = mod.globalMatch(t);
            while (it.hasNext()) {
                QString m = it.next().captured(1).toLower();
                if (m == QLatin1String("control")) m = QStringLiteral("ctrl");
                if (m == QLatin1String("logo") || m == QLatin1String("win") || m == QLatin1String("meta")) m = QStringLiteral("super");
                toks << u'<' + m + u'>';
            }
            const int end = t.lastIndexOf(u'>');
            if (end + 1 < t.size()) toks << t.mid(end + 1).toUpper();
        } else
            toks << t.toUpper();
    }
    std::sort(toks.begin(), toks.end());
    toks.erase(std::unique(toks.begin(), toks.end()), toks.end());
    return toks.join(u' ');
}

// Every key the desktop uses already: Zirah's shortcuts as this person has
// them, and every binding in wayfire.ini (as this person has it), the lock and the power key
QSet<QString> WorkflowBridge::desktopKeys() const
{
    QSet<QString> out{normalised(QStringLiteral("<super> KEY_L")), normalised(QStringLiteral("KEY_POWER"))};
    const auto add = [&out](const QString &value) {
        for (const QString &alt : value.split(u'|', Qt::SkipEmptyParts)) {
            const QString n = normalised(alt.trimmed());
            if (!n.isEmpty()) out.insert(n);
        }
    };
    SessionSettings *s = ShellController::instance() ? ShellController::instance()->session() : nullptr;
    for (const Shortcuts::Entry &e : Shortcuts::all()) {
        add(QString::fromLatin1(e.keys));
        if (s) add(s->keysOf(QString::fromLatin1(e.id)));
    }
    // Wayfire's plugins' own keys where wayfire.ini leaves them as they come
    // (the workspace switcher's, the output switcher's): every default in their metadata
    const QDir meta(QStringLiteral("/usr/share/wayfire/metadata"));
    for (const QString &x : meta.entryList({QStringLiteral("*.xml")}, QDir::Files)) {
        QFile f(meta.filePath(x));
        if (!f.open(QIODevice::ReadOnly) || f.size() > (1 << 20)) continue;
        QXmlStreamReader xml(&f);
        while (!xml.atEnd()) {
            if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != QLatin1String("default")) continue;
            const QString value = xml.readElementText(QXmlStreamReader::SkipChildElements);
            if (value.contains(QLatin1String("KEY_")) || value.contains(QLatin1String("BTN_"))) add(value);
        }
    }
    const QHash<QString, QString> ini = WayfireIni::read();
    for (auto it = ini.cbegin(); it != ini.cend(); ++it) {
        const QString value = s ? s->option(it.key()) : it.value();
        if (value.contains(QLatin1String("KEY_")) || value.contains(QLatin1String("BTN_"))) add(value);
        if (it.value().contains(QLatin1String("KEY_")) || it.value().contains(QLatin1String("BTN_"))) add(it.value());
    }
    return out;
}

void WorkflowBridge::unregisterKeys()
{
    ++m_round;   // a registration on its way is dropped when it answers
    for (auto it = m_bindings.cbegin(); it != m_bindings.cend(); ++it)
        if (m_ipc && m_ipc->connected()) m_ipc->call(QStringLiteral("command/unregister-binding"), QJsonObject{{"binding-id", double(it.key())}});
    m_bindings.clear();
}

void WorkflowBridge::registerKeys()
{
    unregisterKeys();
    QHash<QString, QString> granted;   // id → the keys it got
    // The panel and Search show only keys that start something
    const auto showGranted = [this, &granted] {
        bool changed = false;
        for (QVariant &v : m_startable) {
            QVariantMap one = v.toMap();
            const QString keys = granted.value(one.value(QStringLiteral("id")).toString());
            if (one.value(QStringLiteral("keys")).toString() == keys) continue;
            one.insert(QStringLiteral("keys"), keys);
            v = one;
            changed = true;
        }
        if (changed) emit listChanged();
    };
    if (!m_ipc || !m_ipc->connected()) { showGranted(); return; }
    const quint64 round = m_round;
    const QSet<QString> taken = desktopKeys();
    QSet<QString> mine;
    // Two with the same keys: the older one keeps them (then by id), so a new
    // workflow never takes another's keys, whatever order the agent lists them in
    QVariantList byAge = m_all;
    std::stable_sort(byAge.begin(), byAge.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        const double mx = x.value(QStringLiteral("made")).toDouble(), my = y.value(QStringLiteral("made")).toDouble();
        if (mx != my) return mx < my;
        return x.value(QStringLiteral("id")).toString() < y.value(QStringLiteral("id")).toString();
    });
    for (const QVariant &v : std::as_const(byAge)) {
        const QVariantMap f = v.toMap();
        const QString id = f.value(QStringLiteral("id")).toString(), name = f.value(QStringLiteral("name")).toString();
        const QString keys = f.value(QStringLiteral("shortcut")).toString();
        if (keys.isEmpty() || !validId(id)) continue;
        bool reserved = false;
        const QString binding = wayfireKeys(keys, &reserved);
        if (binding.isEmpty()) {
            tellRefused(id, name, keys, reserved ? tr("Zirah keeps those keys for itself: locking the screen and the text consoles.")
                                                 : tr("Those keys belong to apps: use Super with them, or Ctrl and Alt together."));
            continue;
        }
        const QString n = normalised(binding);
        if (taken.contains(n)) { tellRefused(id, name, keys, tr("The desktop uses them already.")); continue; }
        if (mine.contains(n)) { tellRefused(id, name, keys, tr("Another workflow has them already.")); continue; }
        mine.insert(n);
        granted.insert(id, keys);
        m_ipc->call(QStringLiteral("command/register-binding"), QJsonObject{{"binding", binding}, {"exec-always", false}},
                    [this, id, round](const QJsonObject &r) {
                        const QJsonObject res = r.value(QLatin1String("result")).toObject();
                        if (!res.contains(QLatin1String("binding-id"))) { qWarning() << "zirah-shell: a workflow's keys:" << r; return; }
                        const qint64 bindingId = qint64(res.value(QLatin1String("binding-id")).toDouble());
                        if (round != m_round) {   // an older list's
                            m_ipc->call(QStringLiteral("command/unregister-binding"), QJsonObject{{"binding-id", double(bindingId)}});
                            return;
                        }
                        m_bindings.insert(bindingId, id);
                    });
    }
    showGranted();
}

void WorkflowBridge::pressed(qint64 bindingId)
{
    const QString id = m_bindings.value(bindingId);
    if (id.isEmpty()) return;   // one of the shell's own (sessionsettings.cpp has its own connection)
    if (lockedNow()) return;
    start(id, QStringLiteral("shortcut"));
}

void WorkflowBridge::tellRefused(const QString &flowId, const QString &name, const QString &keys, const QString &why)
{
    const QString key = flowId + u' ' + keys;
    if (m_told.contains(key)) return;
    m_told.insert(key);
    NotificationServer *n = NotificationServer::instance();
    if (!n) return;
    const uint note = n->notify(tr("Zirah Workflows"), 0, QStringLiteral("org.zirah.Workflows"), tr("%1 doesn’t start with %2").arg(name, keys),
                                why + u' ' + tr("Pick other keys for it in Zirah Workflows."), {QStringLiteral("default"), tr("Open Zirah Workflows")},
                                {{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.Workflows")}}, 0);
    QPointer<WorkflowBridge> self(this);
    auto *conn = new QMetaObject::Connection;
    *conn = connect(n, &NotificationServer::actionInvoked, this, [self, note, flowId, conn](uint id, const QString &action) {
        if (id != note) return;
        QObject::disconnect(*conn);
        delete conn;
        if (self && action == QLatin1String("default")) self->openApp(flowId);
    });
}

// ---- The clipboard box ---------------------------------------------------------------------------

QString WorkflowBridge::clipboardRefusal(const QDBusMessage &call, const QString &action) const
{
#ifdef Q_OS_LINUX
    Caller c;
    if (!credentialsOf(call.service(), &c)) return QStringLiteral("no credentials");
    if (c.uid != ::getuid()) return QStringLiteral("another user");
    // The runner itself, the very file, not traced or steered
    if (!zirah_trust::runs(c.pid, kRunner)) return QStringLiteral("not the runner");
    const std::string steered = zirah_trust::distrust(c.pid, kRunner);
    if (!steered.empty()) return QStringLiteral("the runner ") + QString::fromStdString(steered);
    // Under its own profile, not its "Run a command" child's
    if (!appArmorOn()) return QStringLiteral("!") + tr("The clipboard box needs AppArmor, which is off on this computer");
    const QString label = labelOf(c.pid);
    if (label != kRunnerProfile + QLatin1String(" (enforce)") && label != kRunnerProfile + QLatin1String(" (complain)"))
        return QStringLiteral("label ") + label;
    // Running an allowed workflow with that box, for real
    bool tryOnly = false, handsBack = false;
    const QString id = flowOfRunner(c.pid, &tryOnly, &handsBack);
    if (id.isEmpty()) return QStringLiteral("no workflow");
    if (tryOnly) return QStringLiteral("a try");
    if (!sameHome(c.pid, c.uid)) return QStringLiteral("another home folder");
    if (handsBack && action == QLatin1String("clip.get"))
        return QStringLiteral("!") + tr("What you copied isn’t handed to a run that prints its text (one started from the terminal)");
    QString name;
    if (!allowedWithBox(id, action, &name)) return QStringLiteral("%1 isn't allowed or has no %2 box").arg(id, action);
    // Still that process (it didn't end and leave its number to another)
    if (!alive(c.pidfd)) return QStringLiteral("ended");
    return {};
#else
    Q_UNUSED(call) Q_UNUSED(action)
    return QStringLiteral("not on Linux");
#endif
}

#include "workflowbridge.moc"
