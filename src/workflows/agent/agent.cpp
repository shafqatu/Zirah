// zirah-workflows-agent: in the session (Wayfire's autostart), it starts the
// workflows whose starters are events rather than a person's hand:
//   folder   files new, changed or gone in a folder (patterns, the folders
//            inside, a quiet time: folderwatch.h)
//   usb      a drive plugged in (a new folder under /media/USER)
//   phone    a phone on a cable: its new photos and videos (phones.h)
//   wifi     joining or leaving a Wi-Fi network (iwd on the system bus)
//   vpn      a VPN going on or off; online: back online after being offline
//            (the kernel's network events)
//   wake     waking from sleep (logind), unlocking the screen
//   login    logging in (once a day at most)
//   arrive   files from Nearby Share, or a download finishing (Downloads)
//   hook     a program on this computer calling its web hook (hooks.h:
//            127.0.0.1 only, with the workflow's secret; off until one has it)
// Only workflows that are allowed. Each run is `zirah-workflow-run --by
// STARTER ID FILE…`; the runner keeps to the workflow's run mode (one at a
// time, queue, start again) and does the rest.
//
// It also answers at org.zirah.WorkflowsAgent (interface org.zirah.WorkflowsAgent1):
//   Ask(json) → json        the runner's "Ask me" boxes: a window
//                           (zirah-workflows --ask ID) or a notification with
//                           buttons; the answer when it comes (a day at most)
//   Question(id) / Answer(id, json)   the window reads and answers (Zirah Workflows only)
//   Progress(json)          the runner says how a run goes (the runner only)
//   Running() → json, signal RunningChanged()   what's running: the top bar's light
//   Stop(flow)              stops its runs (the top bar's Stop)
//   List() → json, signal Changed()   allowed workflows: the top bar's "Run…",
//                           Search, keyboard shortcuts
//   Run(flow, by) → why     starts one from there (by: bar | search | shortcut)
// Set times belong to Zirah Jobs; dropping and right-clicking to the desktop
// and Files.
#include "catalog.h"
#include "flow.h"
#include "folderwatch.h"
#include "hooks.h"
#include "mountwatch.h"
#include "phones.h"
#include "run.h"
#include "trust.h"
#include "buscaller.h"   // src/common: who asked, in the bus's words
#ifdef Q_OS_LINUX
#include "protectedcaller.h"   // src/common: the kernel-protected shell
#endif

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <csignal>
#include <cstdio>
#include <functional>
#include <unistd.h>

#ifdef Q_OS_LINUX
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <sys/socket.h>
#endif

namespace
{
void say(const QString &s) { std::fputs((s + u'\n').toUtf8().constData(), stderr); }
QString compact(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
QJsonObject parse(const QString &s) { return QJsonDocument::fromJson(s.toUtf8()).object(); }

QString runner()
{
    const QByteArray env = qgetenv("ZIRAH_WORKFLOW_RUN");   // tests: the build's runner
    return env.isEmpty() ? QStringLiteral("/usr/libexec/zirah-workflow-run") : QString::fromLocal8Bit(env);
}
QString app()
{
    const QByteArray env = qgetenv("ZIRAH_WORKFLOWS_APP");
    return env.isEmpty() ? QStringLiteral("/usr/bin/zirah-workflows") : QString::fromLocal8Bit(env);
}

// The program behind a caller on the bus ("" if it can't be told: one that
// left the bus already, or whose file can't be read, is nobody)
QString callerProgram(const QDBusMessage &msg, uint *pid = nullptr)
{
    const zirah::BusCaller c = zirah::busCaller(QDBusConnection::sessionBus(), msg);
    if (!c.known()) return {};
    const QString exe = QFileInfo(QStringLiteral("/proc/%1/exe").arg(c.pid)).canonicalFilePath();
    if (exe.isEmpty()) return {};
    if (pid) *pid = c.pid;
    return exe;
}
// (nobody is never a program, not even one that isn't installed: "" isn't "")
bool callerIs(const QDBusMessage &msg, const QString &program)
{
#ifdef Q_OS_LINUX
    const QString want = QFileInfo(program).canonicalFilePath();
    return !want.isEmpty() && callerProgram(msg) == want;
#else
    Q_UNUSED(msg) Q_UNUSED(program)
    return true;   // the tests elsewhere
#endif
}

// The kernel-protected shell (its saved group, src/capture/trust.hpp): the
// one that starts runs by a key, from Search or from the top bar
// (src/shell/workflowbridge.cpp). Its /proc/PID/exe can't be read: it isn't dumpable.
bool fromTheShell(const QDBusMessage &msg)
{
#ifdef Q_OS_LINUX
    return zirah::callerIsProtected(QDBusConnection::sessionBus(), msg, zirah_trust::protected_program::shell);
#else
    Q_UNUSED(msg)
    return true;
#endif
}

QStringList patternsOf(const QString &s)
{
    QStringList out;
    for (QString p : s.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts)) {
        if (!p.contains(u'*') && !p.contains(u'?') && p.startsWith(u'.')) p.prepend(u'*');   // ".pdf" means "*.pdf"
        out.append(p);
    }
    return out;
}

bool lockScreenUp()
{
    const QDir proc(QStringLiteral("/proc"));
    const uint me = getuid();
    for (const QString &pid : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!pid.front().isDigit() || QFileInfo(proc.filePath(pid)).ownerId() != me) continue;
        QFile comm(proc.filePath(pid) + QStringLiteral("/comm"));
        if (!comm.open(QIODevice::ReadOnly)) continue;
        const QByteArray name = comm.readAll().trimmed();
        if (name == "zirah-lock" || name == "swaylock") return true;
    }
    return false;
}

// Online: a default route through something other than a tunnel. VPN: a tunnel that's up.
void netState(bool *online, bool *vpn)
{
    static const QRegularExpression tunnel(QStringLiteral("^(wg|tun|tap|ppp|vpn|tailscale|nordlynx|proton)"));
    *online = false;
    *vpn = false;
    const QDir ifs(QStringLiteral("/sys/class/net"));
    for (const QString &name : ifs.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!tunnel.match(name).hasMatch()) continue;
        QFile f(ifs.filePath(name + QStringLiteral("/operstate")));
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QByteArray s = f.readAll().trimmed();
        if (s == "up" || s == "unknown") *vpn = true;
    }
    for (const QString &table : {QStringLiteral("/proc/net/route"), QStringLiteral("/proc/net/ipv6_route")}) {
        QFile f(table);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const bool v6 = table.endsWith(QLatin1String("ipv6_route"));
        for (const QByteArray &line : f.readAll().split('\n')) {
            const QList<QByteArray> c = line.simplified().split(' ');
            if (v6) {
                if (c.size() >= 10 && c.at(0) == QByteArray(32, '0') && c.at(1) == "00" && c.at(9) != "lo" && !tunnel.match(QString::fromLatin1(c.at(9))).hasMatch()) *online = true;
            } else if (c.size() >= 2 && c.at(1) == "00000000" && !tunnel.match(QString::fromLatin1(c.at(0))).hasMatch()) {
                *online = true;
            }
        }
    }
}

class Agent : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.WorkflowsAgent1")

  public:
    Agent()
        : m_folders(wf::stateDir() + QStringLiteral("/agent-folders2.json")),
          m_arrivals(wf::stateDir() + QStringLiteral("/agent-arrivals.json"))
    {
        QDir().mkpath(wf::flowsDir());
        m_flowsWatch.addPath(wf::flowsDir());
        connect(&m_flowsWatch, &QFileSystemWatcher::directoryChanged, this, [this] { m_reload.start(); });
        connect(&m_flowsWatch, &QFileSystemWatcher::fileChanged, this, [this] { m_reload.start(); });
        m_reload.setSingleShot(true);
        m_reload.setInterval(800);
        connect(&m_reload, &QTimer::timeout, this, &Agent::reload);

        connect(&m_folders, &wf::FolderWatch::changed, this, &Agent::folderChanged);
        // A program called a workflow's web hook: what it sent is the text that goes in
        connect(&m_hooks, &wf::HookServer::hit, this, [this](const QString &id, const QString &text) {
            const auto it = m_flows.constFind(id);
            if (it == m_flows.cend() || !it->hasStarter(QStringLiteral("hook"))) return;
            run(*it, QStringLiteral("hook"), {}, {}, {}, {}, text);
        });
        connect(&m_arrivals, &wf::FolderWatch::changed, this, &Agent::downloadsArrived);

        // Drives: Debian mounts them under /media/USER (udisks2)
        // (it may not be there until the first drive ever): watched when it is, and
        // looked at whenever something is mounted or goes
        const QString user = QString::fromLocal8Bit(qgetenv("USER"));
        m_mediaRoots = {QStringLiteral("/media/") + user, QStringLiteral("/run/media/") + user};
        for (const QString &m : std::as_const(m_mediaRoots)) {
            const QStringList there = QDir(m).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const QString &l : there) m_mounted.insert(l);   // plugged in before: not new
        }
        connect(&m_mediaWatch, &QFileSystemWatcher::directoryChanged, this, [this] { QTimer::singleShot(1500, this, &Agent::checkDrives); });
        m_drivePoll.setInterval(1000);
        m_drivePoll.setSingleShot(true);
        connect(&m_drivePoll, &QTimer::timeout, this, &Agent::checkDrives);
        if (!zirah::watchMounts(this, [this] { m_drivePoll.start(); })) {
            m_drivePoll.setSingleShot(false);
            m_drivePoll.setInterval(10000);
            m_drivePoll.start();
        }

        // Phones on a cable
        connect(&m_phones, &wf::Phones::plugged, this, &Agent::phonePluggedIn);

        // Wi-Fi: iwd's Station says when it's connected, and to which network
        QDBusConnection sys = QDBusConnection::systemBus();
        sys.connect(QStringLiteral("net.connman.iwd"), QString(), QStringLiteral("org.freedesktop.DBus.Properties"),
                    QStringLiteral("PropertiesChanged"), this, SLOT(onIwdChanged(QDBusMessage)));
        // Waking from sleep
        sys.connect(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.login1.Manager"),
                    QStringLiteral("PrepareForSleep"), this, SLOT(onSleep(bool)));
        // Zirah Downloads: a download that finished (its signal comes to this agent alone)
        QDBusConnection::sessionBus().connect(QStringLiteral("org.zirah.Downloads"), QStringLiteral("/org/zirah/Downloads"), QStringLiteral("org.zirah.Downloads"),
                                              QStringLiteral("Finished"), this, SLOT(onDownloadFinished(QString,QDBusMessage)));
        // Nearby Share: what came
        QDBusConnection::sessionBus().connect(QStringLiteral("org.zirah.Nearby"), QStringLiteral("/org/zirah/Nearby"), QStringLiteral("org.zirah.Nearby1"),
                                              QStringLiteral("Received"), this, SLOT(onNearby(QString)));
        // Notifications' buttons (Wait for me)
        QDBusConnection::sessionBus().connect(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                              QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("ActionInvoked"), this, SLOT(onAction(uint,QString)));
        QDBusConnection::sessionBus().connect(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                              QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("NotificationClosed"), this, SLOT(onClosed(uint,uint)));

        // The network: the kernel says when a link or address changes
        netState(&m_online, &m_vpn);
        m_offlineSince = m_online ? 0 : QDateTime::currentMSecsSinceEpoch();
        m_netSettle.setSingleShot(true);
        m_netSettle.setInterval(3000);
        connect(&m_netSettle, &QTimer::timeout, this, &Agent::checkNet);
        listenToNetwork();

        // The lock screen, looked for only while a workflow starts on unlocking
        m_lockPoll.setInterval(4000);
        connect(&m_lockPoll, &QTimer::timeout, this, &Agent::checkLock);

        // Runs whose runner went without saying so
        m_prune.setInterval(10000);
        connect(&m_prune, &QTimer::timeout, this, &Agent::pruneRuns);
        m_prune.start();

        m_askWatch.setConnection(QDBusConnection::sessionBus());
        m_askWatch.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
        connect(&m_askWatch, &QDBusServiceWatcher::serviceUnregistered, this, &Agent::askerGone);

        reload();
        readWifiNow();
        QTimer::singleShot(4000, this, &Agent::loginOnce);   // after the desktop is up
    }

  public slots:
    // ---- On the bus ---------------------------------------------------------------------------

    Q_SCRIPTABLE QString List()
    {
        QJsonArray out;
        for (const wf::Flow &f : std::as_const(m_flows)) {
            QJsonArray kinds;
            for (const wf::Starter &s : f.starters) kinds.append(s.kind);
            const QString takes = f.start() ? wf::kindOut(f, f.start()->id) : QString();
            out.append(QJsonObject{{"id", f.id}, {"name", f.name}, {"hue", f.hue}, {"takes", takes}, {"starters", kinds},
                                   {"shortcut", f.hasStarter(QStringLiteral("shortcut")) ? f.starter(QStringLiteral("shortcut")).set.value("keys").toString() : QString()},
                                   {"fromBar", runnableFromBar(f)}, {"made", double(f.made)}});
        }
        return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
    }

    Q_SCRIPTABLE QString Running()
    {
        QJsonArray out;
        for (const QJsonObject &r : std::as_const(m_runs)) out.append(r);
        return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
    }

    Q_SCRIPTABLE QString Run(const QString &flowId, const QString &by, const QDBusMessage &msg)
    {
        if (!fromTheShell(msg)) return tr("Only Zirah’s desktop starts workflows this way");
        const auto it = m_flows.constFind(flowId);
        if (it == m_flows.cend()) return tr("That workflow isn’t allowed to run yet");
        const wf::Flow &f = *it;
        if (by == QLatin1String("shortcut") && !f.hasStarter(QStringLiteral("shortcut"))) return tr("It has no keyboard shortcut");
        if (by == QLatin1String("search") && !f.hasStarter(QStringLiteral("search"))) return tr("It isn’t in Search");
        if (by != QLatin1String("shortcut") && by != QLatin1String("search") && by != QLatin1String("bar")) return tr("It can’t be started from there");
        if (!runnableFromBar(f)) return tr("It works on files: start it from Files or by dropping them on its icon");
        run(f, by, {});
        return {};
    }

    Q_SCRIPTABLE void Stop(const QString &flowId, const QDBusMessage &msg)
    {
        // The top bar's Stop, the app's, the terminal's
        if (!fromTheShell(msg) && !callerIs(msg, app()) && !callerIs(msg, QStringLiteral("/usr/bin/zirah-workflow"))) return;
        for (auto it = m_runs.cbegin(); it != m_runs.cend(); ++it)
            if (it->value("flow").toString() == flowId && it->value("state").toString() == QLatin1String("running")) stopRunner(it.key());
    }

    Q_SCRIPTABLE void Progress(const QString &json, const QDBusMessage &msg)
    {
        uint pid = 0;
        const QString caller = callerProgram(msg, &pid);
#ifdef Q_OS_LINUX
        if (caller.isEmpty() || caller != QFileInfo(runner()).canonicalFilePath()) return;
#endif
        QJsonObject o = parse(json);
        if (pid) o.insert("pid", qint64(pid));
        const qint64 key = o.value("pid").toInteger();
        if (!key) return;
        const QJsonObject was = m_runs.value(key);
        o.insert("since", was.contains("since") ? was.value("since") : QJsonValue(double(QDateTime::currentMSecsSinceEpoch())));
        m_runs.insert(key, o);
        const QString state = o.value("state").toString();
        if (state != QLatin1String("running"))
            QTimer::singleShot(6000, this, [this, key] {   // the light shows how it ended for a moment
                if (m_runs.value(key).value("state").toString() != QLatin1String("running") && m_runs.remove(key)) emit RunningChanged();
            });
        emit RunningChanged();
    }

    Q_SCRIPTABLE QString Ask(const QString &json, const QDBusMessage &msg)
    {
        // Only a run asks: a window with Zirah Workflows' name on it is no one else's to open
        if (!callerIs(msg, runner())) return QStringLiteral(R"({"ok":false,"code":"refused"})");
        Asked q;
        q.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        q.json = parse(json);
        q.json.insert("id", q.id);
        q.asker = msg.service();
        msg.setDelayedReply(true);
        q.reply = msg;
        m_asks.insert(q.id, q);
        m_askWatch.addWatchedService(q.asker);
        say(QStringLiteral("asking (%1) for %2").arg(q.json.value("kind").toString(), q.json.value("flow").toString()));
        if (q.json.value("kind").toString() == QLatin1String("confirm")) {
            notifyAsk(q.id);
        } else {
            showAsk(q.id);
        }
        emit Asking(q.id);
        return {};
    }

    Q_SCRIPTABLE QString Question(const QString &id, const QDBusMessage &msg)
    {
        if (!callerIs(msg, app()) || !m_asks.contains(id)) return {};
        return compact(m_asks.value(id).json);
    }

    Q_SCRIPTABLE void Answer(const QString &id, const QString &json, const QDBusMessage &msg)
    {
        if (!callerIs(msg, app())) return;
        answer(id, parse(json));
    }

  signals:
    Q_SCRIPTABLE void Changed();
    Q_SCRIPTABLE void RunningChanged();
    Q_SCRIPTABLE void Asking(const QString &id);

  private slots:
    // Zirah Downloads finished one (sent to this agent alone: src/downloads/service.cpp)
    void onDownloadFinished(const QString &path, const QDBusMessage &msg)
    {
        if (!callerIs(msg, QStringLiteral("/usr/bin/zirah-downloads"))) return;
        // Only what landed in the Downloads folder, as the starter says ("Files arrive")
        const QFileInfo fi(path);
        const QString folder = QFileInfo(downloadsDir()).canonicalFilePath();
        if (!fi.isFile() || folder.isEmpty() || !fi.canonicalFilePath().startsWith(folder + u'/')) return;
        const QString p = fi.absoluteFilePath();
        say(QStringLiteral("Zirah Downloads finished one"));
        for (const wf::Flow &f : std::as_const(m_flows)) {
            if (!f.hasStarter(QStringLiteral("arrive")) || f.starter(QStringLiteral("arrive")).set.value("from").toString() == QLatin1String("nearby")) continue;
            if (!firstTime(f.id, p)) continue;   // its Downloads folder's watch saw it already
            arrived(f, {p}, QStringLiteral("downloads"));
        }
    }

    void reload()
    {
        m_flows.clear();
        for (const QString &id : wf::flowIds()) {
            wf::Flow f;
            if (!wf::loadFlow(id, &f) || !wf::isAllowed(id)) continue;
            m_flows.insert(id, f);
            const QString file = wf::flowFile(id);
            if (!m_flowsWatch.files().contains(file)) m_flowsWatch.addPath(file);
        }
        QList<wf::FolderSpec> folders, arrivals;
        QStringList hooks;
        bool unlock = false;
        for (const wf::Flow &f : std::as_const(m_flows)) {
            if (f.hasStarter(QStringLiteral("hook")) && !wf::hookSecret(f.id).isEmpty()) hooks.append(f.id);
            if (m_folderOff.contains(f.id) && m_folderOff.value(f.id) != QFileInfo(wf::flowFile(f.id)).lastModified().toMSecsSinceEpoch()) m_folderOff.remove(f.id);
            if (f.hasStarter(QStringLiteral("folder")) && !m_folderOff.contains(f.id)) {
                const QVariantMap s = f.starter(QStringLiteral("folder")).set;
                wf::FolderSpec spec;
                spec.key = f.id;
                spec.dir = wf::folderPath(s.value("folder").toString());
                spec.events = s.value("events", QStringLiteral("new")).toString();
                spec.patterns = patternsOf(s.value("patterns").toString());
                spec.sub = s.value("sub").toBool();
                spec.quietMs = int(qBound(1.0, s.value("quiet", 2).toDouble(), 600.0) * 1000);
                folders.append(spec);
            }
            if (f.hasStarter(QStringLiteral("arrive")) && f.starter(QStringLiteral("arrive")).set.value("from").toString() != QLatin1String("nearby")) {
                wf::FolderSpec spec;
                spec.key = f.id;
                spec.dir = downloadsDir();
                spec.events = QStringLiteral("new");
                spec.quietMs = 3000;
                arrivals.append(spec);
            }
            if (f.hasStarter(QStringLiteral("wake")) && f.starter(QStringLiteral("wake")).set.value("when").toString() != QLatin1String("wake")) unlock = true;
        }
        m_folders.setSpecs(folders);
        m_arrivals.setSpecs(arrivals);
        m_hooks.setFlows(hooks);
        if (unlock && !m_lockPoll.isActive()) { m_locked = lockScreenUp(); m_lockPoll.start(); }
        if (!unlock) m_lockPoll.stop();
        emit Changed();
    }

    void folderChanged(const QString &key, const QStringList &files, const QStringList &gone, const QString &event)
    {
        const auto it = m_flows.constFind(key);
        if (it == m_flows.cend()) return;
        const wf::Flow &f = *it;
        const QString takes = f.start() ? wf::kindOut(f, f.start()->id) : QString();
        QStringList fitting;
        for (const QString &p : files)
            if (wf::kindFits(wf::kindOfFile(p), takes)) fitting.append(p);
        if (fitting.isEmpty() && gone.isEmpty()) return;
        // A workflow that keeps filling its own folder would start itself for ever
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        QList<qint64> &times = m_burst[f.id];
        times.append(now);
        while (!times.isEmpty() && now - times.first() > 2 * 60 * 1000) times.removeFirst();
        if (times.size() > 12) {
            notify(f.name, tr("It kept starting itself in its own folder, so the folder isn’t watched until the workflow is saved again."));
            m_folderOff.insert(f.id, QFileInfo(wf::flowFile(f.id)).lastModified().toMSecsSinceEpoch());
            times.clear();
            reload();
            return;
        }
        say(QStringLiteral("%1: %2 %3, %4 gone").arg(f.id, event).arg(fitting.size()).arg(gone.size()));
        // While it runs, its own results in the folder aren't news; after it they're taken as seen
        m_folders.pause(f.id, true);
        const QString id = f.id;
        run(f, QStringLiteral("folder"), fitting, gone.mid(0, 500), {{"event", event.isEmpty() ? QStringLiteral("both") : event}},
            [this, id] { m_folders.pause(id, false, lastOutputs(id)); });
    }

    void downloadsArrived(const QString &key, const QStringList &files, const QStringList &, const QString &)
    {
        const auto it = m_flows.constFind(key);
        if (it == m_flows.cend()) return;
        const QString from = it->starter(QStringLiteral("arrive")).set.value("from").toString();
        QStringList fresh;
        for (const QString &p : files)
            if ((!m_fromNearby.contains(p) || from == QLatin1String("downloads")) && firstTime(key, p)) fresh.append(p);
        arrived(*it, fresh, QStringLiteral("downloads"));
    }

    void onNearby(const QString &json)
    {
        QStringList paths;
        for (const QJsonValue &v : parse(json).value("items").toArray()) {
            const QString p = v.toObject().value("path").toString();
            if (!p.isEmpty() && QFileInfo(p).isFile()) paths.append(p);
        }
        if (paths.isEmpty()) return;
        for (const QString &p : std::as_const(paths)) m_fromNearby.insert(p);
        QTimer::singleShot(5 * 60 * 1000, this, [this, paths] { for (const QString &p : paths) m_fromNearby.remove(p); });
        for (const wf::Flow &f : std::as_const(m_flows))
            if (f.hasStarter(QStringLiteral("arrive")) && f.starter(QStringLiteral("arrive")).set.value("from").toString() != QLatin1String("downloads"))
                arrived(f, paths, QStringLiteral("nearby"));
    }

    void checkDrives()
    {
        for (const QString &root : std::as_const(m_mediaRoots)) {
            if (!QFileInfo(root).isDir()) continue;
            if (!m_mediaWatch.directories().contains(root)) m_mediaWatch.addPath(root);
            const QStringList now = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const QString &label : now) {
                if (m_mounted.contains(label)) continue;
                m_mounted.insert(label);
                QTimer::singleShot(1500, this, [this, root, label] { drivePluggedIn(root + u'/' + label, label); });
            }
            const QSet<QString> nowSet(now.begin(), now.end());
            for (auto it = m_mounted.begin(); it != m_mounted.end();)
                if (!nowSet.contains(*it)) it = m_mounted.erase(it); else ++it;
        }
    }

    void onIwdChanged(const QDBusMessage &m)
    {
        if (m.arguments().value(0).toString() != QLatin1String("net.connman.iwd.Station")) return;
        const QVariantMap changed = qdbus_cast<QVariantMap>(m.arguments().value(1));
        const QStringList invalid = m.arguments().value(2).toStringList();
        if (!changed.contains(QStringLiteral("ConnectedNetwork")) && !invalid.contains(QStringLiteral("ConnectedNetwork"))) return;
        const QString station = m.path();
        const QString path = changed.contains(QStringLiteral("ConnectedNetwork")) ? qdbus_cast<QDBusObjectPath>(changed.value(QStringLiteral("ConnectedNetwork"))).path() : QString();
        const QString network = path.isEmpty() || path == QLatin1String("/") ? QString() : networkName(path);
        const QString was = m_wifiNow.value(station);
        if (network == was) return;
        if (network.isEmpty()) m_wifiNow.remove(station); else m_wifiNow.insert(station, network);
        if (!was.isEmpty()) wifiEvent(QStringLiteral("leave"), was);
        if (!network.isEmpty()) wifiEvent(QStringLiteral("join"), network);
    }

    void onSleep(bool going)
    {
        if (going) return;
        say(QStringLiteral("woke up"));
        wakeEvent(QStringLiteral("wake"));
    }

    void checkLock()
    {
        const bool now = lockScreenUp();
        if (m_locked && !now) wakeEvent(QStringLiteral("unlock"));
        m_locked = now;
    }

    void checkNet()
    {
        bool online = false, vpn = false;
        netState(&online, &vpn);
        const qint64 at = QDateTime::currentMSecsSinceEpoch();
        if (vpn != m_vpn) {
            m_vpn = vpn;
            say(vpn ? QStringLiteral("a VPN went on") : QStringLiteral("the VPN went off"));
            for (const wf::Flow &f : std::as_const(m_flows))
                if (f.hasStarter(QStringLiteral("vpn")) && (f.starter(QStringLiteral("vpn")).set.value("when").toString() == QLatin1String("off")) == !vpn)
                    once(f, QStringLiteral("vpn"), 60);
        }
        if (online != m_online) {
            m_online = online;
            if (!online) m_offlineSince = at;
            else if (m_offlineSince && at - m_offlineSince > 20000) {   // a wobble isn't "being offline"
                say(QStringLiteral("back online"));
                for (const wf::Flow &f : std::as_const(m_flows))
                    if (f.hasStarter(QStringLiteral("online"))) once(f, QStringLiteral("online"), 5 * 60);
            }
        }
    }

    void onNetEvent()
    {
#ifdef Q_OS_LINUX
        char buf[8192];
        while (::recv(m_netFd, buf, sizeof buf, 0) > 0) {}
#endif
        m_netSettle.start();
    }

    void onAction(uint id, const QString &key)
    {
        for (auto it = m_asks.begin(); it != m_asks.end(); ++it)
            if (it->notification == id) {
                const QString askId = it.key();
                it->notification = 0;
                if (key == QLatin1String("go")) answer(askId, {{"ok", true}});
                else if (key == QLatin1String("stop")) answer(askId, {{"stopped", true}});
                else showAsk(askId);   // the notification itself: the window
                return;
            }
    }

    void onClosed(uint id, uint)
    {
        for (auto it = m_asks.begin(); it != m_asks.end(); ++it)
            if (it->notification == id) {
                it->notification = 0;
                // Put away without an answer: the run still waits, so it mustn't get lost
                const QString askId = it.key();
                QTimer::singleShot(500, this, [this, askId] { if (m_asks.contains(askId) && !m_asks.value(askId).window) showAsk(askId); });
                return;
            }
    }

    void askerGone(const QString &service)
    {
        const QStringList ids = m_asks.keys();
        for (const QString &id : ids)
            if (m_asks.value(id).asker == service) closeAsk(id);
        m_askWatch.removeWatchedService(service);
    }

    void loginOnce()
    {
        const QString today = QDate::currentDate().toString(Qt::ISODate);
        QJsonObject state = readState(QStringLiteral("login"));
        for (const wf::Flow &f : std::as_const(m_flows)) {
            if (!f.hasStarter(QStringLiteral("login")) || state.value(f.id).toString() == today) continue;
            state.insert(f.id, today);
            run(f, QStringLiteral("login"), {});
        }
        writeState(QStringLiteral("login"), state);
        checkDrives();
        // Phones plugged in before logging in
        const QDir usb(QStringLiteral("/sys/bus/usb/devices"));
        for (const QString &d : usb.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (d.contains(u':')) continue;
            wf::Phone p;
            if (wf::Phones::phoneAt(usb.filePath(d), &p)) phonePluggedIn(p);
        }
    }

    void pruneRuns()
    {
        bool changed = false;
        for (auto it = m_runs.begin(); it != m_runs.end();) {
            if (::kill(pid_t(it.key()), 0) != 0 && it->value("state").toString() == QLatin1String("running")) { it = m_runs.erase(it); changed = true; }
            else ++it;
        }
        if (changed) emit RunningChanged();
    }

  private:
    struct Asked
    {
        QString id, asker;
        QJsonObject json;
        QDBusMessage reply;
        uint notification = 0;
        QPointer<QProcess> window;
    };

    static QString downloadsDir()
    {
        const QString d = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        return d.isEmpty() ? QDir::homePath() + QStringLiteral("/Downloads") : d;
    }

    static bool runnableFromBar(const wf::Flow &f)
    {
        if (!f.start()) return false;
        const QString accepts = f.start()->set.value("accepts").toString();
        return accepts == QLatin1String("nothing") || accepts == QLatin1String("text") || accepts.isEmpty();
    }

    QStringList lastOutputs(const QString &id)
    {
        const QList<wf::RunResult> runs = wf::runsOf(id);
        return runs.isEmpty() ? QStringList() : runs.first().outputs;
    }

    // A download seen once per workflow: Zirah Downloads says so, and the
    // Downloads folder's watch sees it too (each forgets it after 5 minutes)
    bool firstTime(const QString &flowId, const QString &path)
    {
        const QString key = flowId + u'\n' + QFileInfo(path).absoluteFilePath();
        if (m_seenArrivals.contains(key)) return false;
        m_seenArrivals.insert(key);
        QTimer::singleShot(5 * 60 * 1000, this, [this, key] { m_seenArrivals.remove(key); });
        return true;
    }

    void arrived(const wf::Flow &f, const QStringList &files, const QString &from)
    {
        const QString takes = f.start() ? wf::kindOut(f, f.start()->id) : QString();
        QStringList fitting;
        for (const QString &p : files)
            if (wf::kindFits(wf::kindOfFile(p), takes)) fitting.append(p);
        if (fitting.isEmpty()) return;
        say(QStringLiteral("%1: %2 from %3").arg(f.id).arg(fitting.size()).arg(from));
        run(f, QStringLiteral("arrive"), fitting, {}, {{"from", from}});
    }

    QString networkName(const QString &path)
    {
        QDBusMessage get = QDBusMessage::createMethodCall(QStringLiteral("net.connman.iwd"), path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
        get << QStringLiteral("net.connman.iwd.Network") << QStringLiteral("Name");
        const QDBusReply<QDBusVariant> name = QDBusConnection::systemBus().call(get, QDBus::Block, 3000);
        return name.isValid() ? name.value().variant().toString() : QString();
    }

    // The network each Wi-Fi card is on now (so leaving it later is known)
    void readWifiNow()
    {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("net.connman.iwd"), QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                                        QStringLiteral("GetManagedObjects"));
        const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 3000);
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return;
        const QDBusArgument arg = r.arguments().first().value<QDBusArgument>();
        QMap<QDBusObjectPath, QMap<QString, QVariantMap>> objects;
        arg >> objects;
        for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
            const QVariantMap st = it.value().value(QStringLiteral("net.connman.iwd.Station"));
            if (!st.contains(QStringLiteral("ConnectedNetwork"))) continue;
            const QString path = qdbus_cast<QDBusObjectPath>(st.value(QStringLiteral("ConnectedNetwork"))).path();
            const QString name = path.isEmpty() ? QString() : networkName(path);
            if (!name.isEmpty()) m_wifiNow.insert(it.key().path(), name);
        }
    }

    void wifiEvent(const QString &when, const QString &network)
    {
        say(QStringLiteral("%1 the Wi-Fi network “%2”").arg(when == QLatin1String("leave") ? QStringLiteral("left") : QStringLiteral("joined"), network));
        for (const wf::Flow &f : std::as_const(m_flows)) {
            if (!f.hasStarter(QStringLiteral("wifi"))) continue;
            const QVariantMap s = f.starter(QStringLiteral("wifi")).set;
            if (s.value("when", QStringLiteral("join")).toString() != when) continue;
            const QString want = s.value("network").toString();
            if (!want.isEmpty() && want.compare(network, Qt::CaseInsensitive) != 0) continue;
            once(f, QStringLiteral("wifi"), 10 * 60, {{"network", network}});   // not again within ten minutes (a wobbly connection)
        }
    }

    void wakeEvent(const QString &what)
    {
        for (const wf::Flow &f : std::as_const(m_flows)) {
            if (!f.hasStarter(QStringLiteral("wake"))) continue;
            const QString when = f.starter(QStringLiteral("wake")).set.value("when", QStringLiteral("wake")).toString();
            if (when != what && when != QLatin1String("both")) continue;
            once(f, QStringLiteral("wake"), when == QLatin1String("both") ? 120 : 20, {{"event", what}});   // waking then unlocking: one run
        }
    }

    // Runs it unless it was started the same way in the last `seconds`
    void once(const wf::Flow &f, const QString &by, int seconds, const QVariantMap &details = {})
    {
        const QString key = f.id + u'|' + by;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (const qint64 last = m_lastAt.value(key); last && now - last < seconds * 1000LL) return;
        m_lastAt.insert(key, now);
        run(f, by, {}, {}, details);
    }

    void drivePluggedIn(const QString &mount, const QString &label)
    {
        for (const wf::Flow &f : std::as_const(m_flows)) {
            if (!f.hasStarter(QStringLiteral("usb"))) continue;
            const QVariantMap s = f.starter(QStringLiteral("usb")).set;
            const QString want = s.value("label").toString();
            if (!want.isEmpty() && want.compare(label, Qt::CaseInsensitive) != 0) continue;
            const QString sub = s.value("folder").toString().trimmed();
            const QString dir = sub.isEmpty() ? mount : QDir::cleanPath(mount + u'/' + sub);
            if (!QFileInfo(dir).isDir() || !QFileInfo(dir).canonicalFilePath().startsWith(QFileInfo(mount).canonicalFilePath())) continue;
            if (f.start() && f.start()->set.value("accepts").toString() == QLatin1String("nothing")) {   // the drive itself is the news
                say(QStringLiteral("%1: the drive “%2”").arg(f.name, label));
                run(f, QStringLiteral("usb"), {}, {}, {{"drive", label}, {"where", mount}});
                continue;
            }
            // Only files not seen on this drive before
            const QString key = f.id + QStringLiteral("|usb|") + label;
            QJsonObject seen = readState(QStringLiteral("usb"));
            QJsonObject mine = seen.value(key).toObject();
            const QString takes = wf::kindOut(f, f.start()->id);
            QStringList fresh;
            QDirIterator it(dir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (it.hasNext() && fresh.size() < 5000) {
                const QString p = it.next();
                const QFileInfo fi(p);
                const QString id = fi.absoluteFilePath().mid(mount.size()) + u'|' + QString::number(fi.size());
                if (mine.contains(id) || !wf::kindFits(wf::kindOfFile(p), takes)) continue;
                mine.insert(id, true);
                fresh.append(p);
            }
            if (fresh.isEmpty()) continue;
            seen.insert(key, mine);
            writeState(QStringLiteral("usb"), seen);
            say(QStringLiteral("%1 on “%2”: %3").arg(f.name, label, wf::kindWord(takes, int(fresh.size()))));
            run(f, QStringLiteral("usb"), fresh, {}, {{"drive", label}});
        }
    }

    void phonePluggedIn(const wf::Phone &phone)
    {
        QList<wf::Flow> wanting;
        for (const wf::Flow &f : std::as_const(m_flows)) {
            if (!f.hasStarter(QStringLiteral("phone"))) continue;
            const QVariantMap s = f.starter(QStringLiteral("phone")).set;
            const QString want = s.value("name").toString().trimmed();
            if (!want.isEmpty() && !phone.name.contains(want, Qt::CaseInsensitive) && want.compare(phone.serial, Qt::CaseInsensitive) != 0) continue;
            wanting.append(f);
        }
        const QString key = phone.serial.isEmpty() ? phone.sysPath : phone.serial;
        if (wanting.isEmpty() || m_phonesOpen.contains(key)) return;
        // Only iPhones are read by cable: an Android phone hears why once a
        // sign-in (it's plugged in again and again to charge), and nothing runs
        if (const QString no = wf::Phones::unsupported(phone); !no.isEmpty()) {
            say(QStringLiteral("a phone (%1, %2) plugged in: only iPhones are read by cable").arg(phone.kind, phone.name));
            if (!m_toldNoCable.contains(key)) {
                m_toldNoCable.insert(key);
                notify(phone.name.isEmpty() ? tr("A phone") : phone.name, no);
            }
            return;
        }
        m_phonesOpen.insert(key);
        say(QStringLiteral("a phone (%1, %2) plugged in").arg(phone.kind, phone.name));
        // Opening it waits for the person to say yes on the phone: not on this thread
        auto *t = QThread::create([this, phone, key, wanting] {
            QString folder;
            QString why = wf::Phones::mount(phone, &folder, 0);
            if (!why.isEmpty()) {
                notify(phone.name.isEmpty() ? tr("A phone") : phone.name, tr("Unlock the iPhone and tap Trust, so Zirah Workflows can copy its photos."));
                why = wf::Phones::mount(phone, &folder, 90 * 1000);
            }
            const QStringList media = why.isEmpty() ? wf::Phones::media(folder) : QStringList();
            QMetaObject::invokeMethod(this, [this, phone, key, wanting, folder, why, media] { phoneOpen(phone, key, wanting, folder, why, media); });
        });
        connect(t, &QThread::finished, t, &QObject::deleteLater);
        t->start();
    }

    void phoneOpen(const wf::Phone &phone, const QString &key, const QList<wf::Flow> &wanting, const QString &folder, const QString &why, const QStringList &media)
    {
        if (!why.isEmpty()) {
            say(QStringLiteral("the phone didn’t open: ") + why);
            notify(phone.name.isEmpty() ? tr("A phone") : phone.name, why);
            m_phonesOpen.remove(key);
            return;
        }
        auto left = std::make_shared<int>(0);
        const auto done = [this, key, folder, left] {
            if (--*left > 0) return;
            wf::Phones::unmount(folder);
            m_phonesOpen.remove(key);
        };
        QJsonObject seen = readState(QStringLiteral("phone"));
        for (const wf::Flow &f : wanting) {
            if (f.start() && f.start()->set.value("accepts").toString() == QLatin1String("nothing")) {   // the phone itself is the news
                ++*left;
                run(f, QStringLiteral("phone"), {}, {}, {{"phone", phone.name}}, done);
                continue;
            }
            const QString seenKey = f.id + QStringLiteral("|phone|") + key;
            QJsonObject mine = seen.value(seenKey).toObject();
            const QString takes = wf::kindOut(f, f.start()->id);
            QStringList fresh;
            for (const QString &p : media) {
                const QString id = p.mid(folder.size()) + u'|' + QString::number(QFileInfo(p).size());
                if (mine.contains(id) || !wf::kindFits(wf::kindOfFile(p), takes)) continue;
                mine.insert(id, true);
                fresh.append(p);
            }
            if (fresh.isEmpty()) continue;
            seen.insert(seenKey, mine);
            ++*left;
            run(f, QStringLiteral("phone"), fresh, {}, {{"phone", phone.name}}, done);
        }
        writeState(QStringLiteral("phone"), seen);
        if (*left == 0) { ++*left; done(); }
    }

    void run(const wf::Flow &f, const QString &by, const QStringList &files, const QStringList &texts = {}, const QVariantMap &details = {},
             std::function<void()> after = {}, const QString &input = QString())
    {
        auto *p = new QProcess(this);
        p->setProcessChannelMode(QProcess::ForwardedErrorChannel);
        QStringList args{QStringLiteral("--by"), by};
        // (a web hook's text on the runner's input, not in its arguments for all to see)
        if (!input.isNull()) args << QStringLiteral("--text-stdin");
        for (auto it = details.cbegin(); it != details.cend(); ++it) args << QStringLiteral("--detail") << it.key() + u'=' + it.value().toString();
        for (const QString &t : texts) args << QStringLiteral("--text") << t;
        args << f.id;
        args += files;
        connect(p, &QProcess::finished, this, [p, id = f.id, after](int code, QProcess::ExitStatus) {
            say(QStringLiteral("%1 ended (%2)").arg(id).arg(code));
            if (after) after();
            p->deleteLater();
        });
        connect(p, &QProcess::errorOccurred, this, [p, id = f.id, after](QProcess::ProcessError e) {
            if (e != QProcess::FailedToStart) return;
            say(QStringLiteral("%1 didn’t start").arg(id));
            if (after) after();
            p->deleteLater();
        });
        p->start(runner(), args);
        if (!input.isNull()) { p->write(input.toUtf8()); p->closeWriteChannel(); }
        say(QStringLiteral("%1 started by %2").arg(f.id, by));
    }

    void stopRunner(qint64 pid)
    {
#ifdef Q_OS_LINUX
        if (QFileInfo(QStringLiteral("/proc/%1/exe").arg(pid)).canonicalFilePath() != QFileInfo(runner()).canonicalFilePath()) return;
#endif
        ::kill(pid_t(pid), SIGTERM);
    }

    // ---- Ask me -----------------------------------------------------------------------------------

    void showAsk(const QString &id)
    {
        auto it = m_asks.find(id);
        if (it == m_asks.end() || it->window) return;
        auto *p = new QProcess(this);
        p->setProcessChannelMode(QProcess::ForwardedChannels);
        it->window = p;
        connect(p, &QProcess::finished, this, [this, p, id] {
            p->deleteLater();
            // Closed without an answer: the run stops there
            if (m_asks.contains(id)) answer(id, {{"stopped", true}});
        });
        p->start(app(), {QStringLiteral("--ask"), id});
    }

    void notifyAsk(const QString &id)
    {
        auto it = m_asks.find(id);
        if (it == m_asks.end()) return;
        const QJsonObject &q = it->json;
        QString body = q.value("question").toString();
        const QJsonArray items = q.value("items").toArray();
        if (!items.isEmpty()) {
            QStringList names;
            for (qsizetype i = 0; i < qMin<qsizetype>(3, items.size()); ++i) names.append(items.at(i).toString());
            const int count = q.value("count").toInt(int(items.size()));
            body += u'\n' + names.join(QStringLiteral(", ")) + (count > 3 ? tr(" and %1 more").arg(count - 3) : QString());
        }
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
        const QVariantMap hints{{"desktop-entry", QStringLiteral("org.zirah.Workflows")}, {"resident", true}, {"urgency", QVariant::fromValue(uchar(1))}};
        m << QStringLiteral("Zirah Workflows") << uint(0) << QStringLiteral("zirah-workflows") << q.value("title").toString() << body
          << QStringList{QStringLiteral("go"), tr("Go on"), QStringLiteral("stop"), tr("Stop"), QStringLiteral("default"), tr("Open")} << hints << int(0);
        const QDBusReply<uint> r = QDBusConnection::sessionBus().call(m, QDBus::Block, 3000);
        if (r.isValid()) it->notification = r.value();
        else showAsk(id);   // no notifications: the window
    }

    void answer(const QString &id, QJsonObject a)
    {
        auto it = m_asks.find(id);
        if (it == m_asks.end()) return;
        Asked q = *it;
        m_asks.erase(it);
        if (!a.contains("ok") && !a.contains("stopped")) a.insert("ok", true);
        QDBusConnection::sessionBus().send(q.reply.createReply(compact(a)));
        if (q.notification) closeNotification(q.notification);
        if (q.window) closeWindow(q.window);
        emit Asking(QString());
    }

    // The Ask me window goes when its input closes (src/workflows/app/main.cpp):
    // no signal is sent, so the agent's walls name no program outside them it
    // may signal (zirah.workflows-agent)
    void closeWindow(QProcess *w)
    {
        w->disconnect(this);
        connect(w, &QProcess::finished, w, &QObject::deleteLater);
        w->closeWriteChannel();
    }

    void closeAsk(const QString &id)
    {
        auto it = m_asks.find(id);
        if (it == m_asks.end()) return;
        Asked q = *it;
        m_asks.erase(it);
        if (q.notification) closeNotification(q.notification);
        if (q.window) closeWindow(q.window);
    }

    void closeNotification(uint n)
    {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("CloseNotification"));
        m << n;
        QDBusConnection::sessionBus().call(m, QDBus::NoBlock);
    }

    void notify(const QString &title, const QString &body)
    {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
        m << QStringLiteral("Zirah Workflows") << uint(0) << QStringLiteral("zirah-workflows") << title << body << QStringList()
          << QVariantMap{{"desktop-entry", QStringLiteral("org.zirah.Workflows")}} << int(10000);
        QDBusConnection::sessionBus().call(m, QDBus::NoBlock);
    }

    void listenToNetwork()
    {
#ifdef Q_OS_LINUX
        m_netFd = ::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_ROUTE);
        if (m_netFd < 0) return;
        sockaddr_nl a{};
        a.nl_family = AF_NETLINK;
        a.nl_groups = RTMGRP_LINK | RTMGRP_IPV4_ROUTE | RTMGRP_IPV6_ROUTE;
        if (::bind(m_netFd, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0) { ::close(m_netFd); m_netFd = -1; return; }
        auto *n = new QSocketNotifier(m_netFd, QSocketNotifier::Read, this);
        connect(n, &QSocketNotifier::activated, this, &Agent::onNetEvent);
#endif
    }

    static QString stateFile(const QString &what) { return wf::stateDir() + QStringLiteral("/agent-") + what + QStringLiteral(".json"); }
    static QJsonObject readState(const QString &what)
    {
        QFile f(stateFile(what));
        if (!f.open(QIODevice::ReadOnly)) return {};
        return QJsonDocument::fromJson(f.readAll()).object();
    }
    static void writeState(const QString &what, const QJsonObject &o)
    {
        QDir().mkpath(wf::stateDir());
        QSaveFile f(stateFile(what));
        if (f.open(QIODevice::WriteOnly)) { f.write(QJsonDocument(o).toJson(QJsonDocument::Compact)); f.commit(); }
    }

    QHash<QString, wf::Flow> m_flows;
    QFileSystemWatcher m_flowsWatch, m_mediaWatch;
    wf::FolderWatch m_folders, m_arrivals;
    wf::HookServer m_hooks;
    wf::Phones m_phones;
    QTimer m_reload, m_drivePoll, m_netSettle, m_lockPoll, m_prune;
    QSet<QString> m_mounted, m_phonesOpen, m_toldNoCable, m_fromNearby, m_seenArrivals;
    QStringList m_mediaRoots;
    QHash<QString, QString> m_wifiNow;        // iwd station → the network it's on
    QHash<QString, qint64> m_lastAt;          // flow|starter → when it last started so
    QHash<qint64, QJsonObject> m_runs;        // runner pid → how it goes
    QHash<QString, QList<qint64>> m_burst;    // folder starts in the last minutes
    QHash<QString, qint64> m_folderOff;       // flows that kept starting themselves → their file's time then
    QHash<QString, Asked> m_asks;
    QDBusServiceWatcher m_askWatch;
    bool m_online = false, m_vpn = false, m_locked = false;
    qint64 m_offlineSince = 0;
    int m_netFd = -1;
};
} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-workflows-agent"));
    std::signal(SIGPIPE, SIG_IGN);
    Agent agent;
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        bus.registerObject(QStringLiteral("/org/zirah/WorkflowsAgent"), &agent, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals);
        if (!bus.registerService(QStringLiteral("org.zirah.WorkflowsAgent"))) {
            say(QStringLiteral("another zirah-workflows-agent is running"));
            return 0;
        }
    }
    return app.exec();
}

#include "agent.moc"
