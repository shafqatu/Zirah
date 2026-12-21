// zirah-jobs-agent: Zirah Jobs' part of the session (XDG autostart).
//
// - Starts the person's "when I log in" jobs.
// - Watches the jobs' histories (yours and the system's) and says when a job
//   didn't finish, in plain words, with Run again and Show; by each job's
//   choice: the first time (then quiet until it works again), every time,
//   every run, or never. Runs that ended while nobody was logged in are told
//   once at login, together when there are several.
// - Keeps the count of jobs whose last run didn't finish on the dock's Zirah
//   Jobs icon (com.canonical.Unity.LauncherEntry; the count goes with the agent).
#include "control.h"
#include "job.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDateTime>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

using namespace jobs;

namespace
{
bool bad(const QString &result) { return result == QLatin1String("failed") || result == QLatin1String("limit"); }
}

class Agent : public QObject
{
    Q_OBJECT
  public:
    Agent()
    {
        QDir().mkpath(historyDir(false));
        m_statePath = historyDir(false) + QStringLiteral("/.agent.json");
        loadOffsets();
        connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
        connect(&m_watch, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
        m_debounce.setSingleShot(true);
        m_debounce.setInterval(400);
        connect(&m_debounce, &QTimer::timeout, this, [this] { scan(false); });
        // The agent belongs to the desktop session, but with "Run while logged
        // out" your services outlive it. When the shell's notifications go away
        // and don't come back (a logout, not a shell restart), leave: the next
        // login starts a new agent, which runs the login jobs and sums up the
        // runs you missed.
        auto *shell = new QDBusServiceWatcher(QStringLiteral("org.freedesktop.Notifications"), QDBusConnection::sessionBus(),
                                              QDBusServiceWatcher::WatchForOwnerChange, this);
        connect(shell, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &owner) {
            if (owner.isEmpty()) m_leave.start();
            else {
                m_leave.stop();
                // A restarted shell has no count for the Jobs icon yet
                m_sentCount = -1;
                if (m_count >= 0) setCount(m_count);
            }
        });
        m_leave.setSingleShot(true);
        m_leave.setInterval(8000);
        connect(&m_leave, &QTimer::timeout, this, [] {
            if (!QDBusConnection::sessionBus().interface()->isServiceRegistered(QStringLiteral("org.freedesktop.Notifications")))
                QCoreApplication::quit();
        });
        QDBusConnection::sessionBus().connect(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                              QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("ActionInvoked"), this,
                                              SLOT(onAction(uint, QString)));
    }

    void start()
    {
        // "When I log in" jobs
        for (const Job &j : loadJobs(false))
            if (j.schedule.kind == Schedule::Login && !j.paused) runJob(j.id, nullptr);
        scan(true);
    }

  private slots:
    void onAction(uint id, const QString &key)
    {
        if (!m_notes.contains(id)) return;
        const auto [jobId, system] = m_notes.take(id);
        if (key == QLatin1String("again")) {
            if (system) QProcess::startDetached(QStringLiteral("pkexec"), {QString::fromLatin1(helperPath()), QStringLiteral("run"), jobId});
            else runJob(jobId, nullptr);
            return;
        }
        // Show, or a click on the notification
        QStringList args;
        if (jobId == QLatin1String("*")) args << QStringLiteral("--page") << QStringLiteral("failed");
        else args << QStringLiteral("--job") << ((system ? QStringLiteral("system:") : QString()) + jobId);
        QProcess::startDetached(QStringLiteral("zirah-jobs"), args);
    }

  private:
    void watchAll()
    {
        // New histories appear in the watched folders, which brings a scan and
        // this. A folder not there yet (the system's is made at start-up) is
        // waited for in the nearest folder above it that is, until it comes:
        // nothing looks again on a timer.
        QStringList waitIn;
        for (bool system : {false, true}) {
            const QString dir = historyDir(system);
            if (!QFileInfo::exists(dir)) {
                QString up = QFileInfo(dir).absolutePath();
                while (!QFileInfo::exists(up) && up != QLatin1String("/")) up = QFileInfo(up).absolutePath();
                waitIn << up;
                continue;
            }
            if (!m_watch.directories().contains(dir)) m_watch.addPath(dir);
            for (const QFileInfo &fi : QDir(dir).entryInfoList({QStringLiteral("*.jsonl")}, QDir::Files))
                if (!m_watch.files().contains(fi.filePath())) m_watch.addPath(fi.filePath());
        }
        for (const QString &up : std::as_const(m_waitIn))
            if (!waitIn.contains(up) && up != historyDir(false) && up != historyDir(true)) m_watch.removePath(up);
        for (const QString &up : std::as_const(waitIn))
            if (!m_watch.directories().contains(up)) m_watch.addPath(up);
        m_waitIn = waitIn;
    }

    void loadOffsets()
    {
        QFile f(m_statePath);
        if (!f.open(QIODevice::ReadOnly)) return;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        for (auto it = o.begin(); it != o.end(); ++it) {
            if (it.key() == QLatin1String("@scanned")) m_scanned = it.value().toInteger();
            else m_offsets.insert(it.key(), it.value().toInteger());
        }
    }
    void saveOffsets()
    {
        QJsonObject o;
        for (auto it = m_offsets.cbegin(); it != m_offsets.cend(); ++it) o.insert(it.key(), it.value());
        o.insert(QStringLiteral("@scanned"), m_scanned);
        QSaveFile f(m_statePath);
        if (f.open(QIODevice::WriteOnly)) { f.write(QJsonDocument(o).toJson(QJsonDocument::Compact)); f.commit(); }
    }

    struct Missed { Job job; Run run; };

    void scan(bool atLogin)
    {
        watchAll();
        // Saving the offsets below changes the watched folder, which brings one
        // more scan; that one finds nothing new and saves nothing, so it ends
        // there. (Until 9 Dec 2026 every scan saved, and the agent re-read every
        // history, rewrote .agent.json and signalled the dock 2.5 times a second.)
        bool changed = atLogin;
        QList<Missed> told;
        int stillBad = 0;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (bool system : {false, true}) {
            QHash<QString, Job> byId;
            for (const Job &j : loadJobs(system)) byId.insert(j.id, j);
            for (const QFileInfo &fi : QDir(historyDir(system)).entryInfoList({QStringLiteral("*.jsonl")}, QDir::Files)) {
                const QString id = fi.completeBaseName();
                if (!byId.contains(id)) continue;
                const Job &job = byId[id];
                const QString key = (system ? QStringLiteral("s:") : QStringLiteral("u:")) + id;
                const QList<Run> runs = readHistory(id, system, 200);
                if (!runs.isEmpty() && bad(runs.last().result)) ++stillBad;
                qint64 seen = m_offsets.value(key, -1);
                const qint64 size = fi.size();
                if (seen != size) changed = true;
                m_offsets.insert(key, size);
                // A history we haven't read before is a new job's first runs. At
                // login, only the runs since the agent last looked are news (a
                // job made and run while you were logged out); the very first
                // time the agent runs, none are.
                qint64 after = 0;
                if (seen < 0) {
                    if (atLogin) {
                        if (m_scanned <= 0) continue;
                        after = m_scanned;
                    }
                    seen = 0;
                }
                if (size <= seen) continue;
                // The runs added since: those whose end is after the last we told about
                QFile f(fi.filePath());
                if (!f.open(QIODevice::ReadOnly)) continue;
                f.seek(std::max<qint64>(0, seen));
                const QList<QByteArray> lines = f.readAll().split('\n');
                QString before = QStringLiteral("ok");
                // The result just before the new ones, for "the first time"
                if (runs.size() > 1) {
                    int newCount = 0;
                    for (const QByteArray &l : lines) if (!l.trimmed().isEmpty()) ++newCount;
                    const qsizetype at = runs.size() - newCount - 1;
                    if (at >= 0) before = runs[at].result;
                }
                for (const QByteArray &l : lines) {
                    const QJsonObject o = QJsonDocument::fromJson(l).object();
                    if (o.isEmpty()) continue;
                    const Run r = Run::fromJson(o);
                    if (r.end <= after) { before = r.result; continue; }
                    const bool tell = job.notify == QLatin1String("all") ? r.result != QLatin1String("skipped")
                                      : job.notify == QLatin1String("every") ? bad(r.result)
                                      : job.notify == QLatin1String("first") ? bad(r.result) && !bad(before)
                                                                             : false;
                    if (tell) told << Missed{job, r};
                    before = r.result;
                }
            }
        }
        if (changed) {
            m_scanned = now;
            saveOffsets();
        }
        if (atLogin && told.size() > 2) {
            int failed = 0;
            for (const Missed &m : told) failed += bad(m.run.result);
            if (failed > 1) {
                notify(QStringLiteral("*"), false, tr("%1 jobs didn’t finish while you were away").arg(failed),
                       tr("Zirah Jobs shows which, and why."), true, 1);
                told.erase(std::remove_if(told.begin(), told.end(), [](const Missed &m) { return bad(m.run.result); }), told.end());
            }
        }
        for (const Missed &m : told) {
            const QVariantMap e = explain(m.run, m.job);
            if (bad(m.run.result))
                notify(m.job.id, m.job.system, tr("%1 didn’t finish").arg(m.job.name), tr("%1. %2").arg(e.value("title").toString(), e.value("text").toString()), true, 1);
            else
                notify(m.job.id, m.job.system, tr("%1 ran").arg(m.job.name), e.value("short").toString(), false, 0);
        }
        setCount(stillBad);
    }

    void notify(const QString &jobId, bool system, const QString &summary, const QString &body, bool withAgain, int urgency)
    {
        QStringList actions{QStringLiteral("default"), QString()};
        if (withAgain && jobId != QLatin1String("*")) actions << QStringLiteral("again") << tr("Run again");
        actions << QStringLiteral("show") << tr("Show");
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
        m << tr("Zirah Jobs") << uint(0) << QStringLiteral("org.zirah.Jobs") << summary << body << actions
          << QVariantMap{{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.Jobs")}, {QStringLiteral("urgency"), QVariant::fromValue(uchar(urgency))}}
          << int(-1);
        const QDBusMessage reply = QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty())
            m_notes.insert(reply.arguments().first().toUInt(), {jobId, system});
    }

    void setCount(int n)
    {
        m_count = n;
        if (n == m_sentCount) return;
        m_sentCount = n;
        QDBusMessage s = QDBusMessage::createSignal(QStringLiteral("/org/zirah/Jobs/launcher"), QStringLiteral("com.canonical.Unity.LauncherEntry"), QStringLiteral("Update"));
        s << QStringLiteral("application://org.zirah.Jobs.desktop")
          << QVariantMap{{QStringLiteral("count"), qint64(n)}, {QStringLiteral("count-visible"), n > 0}};
        QDBusConnection::sessionBus().send(s);
    }

    QFileSystemWatcher m_watch;
    QStringList m_waitIn;   // folders watched only until a history folder appears in them
    QTimer m_debounce;
    QString m_statePath;
    QHash<QString, qint64> m_offsets;
    qint64 m_scanned = 0;   // when the agent last found something new (ms), kept in .agent.json as "@scanned"
    QTimer m_leave;
    QHash<uint, QPair<QString, bool>> m_notes;
    int m_count = -1, m_sentCount = -1;   // jobs whose last run failed; what the dock was last told
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-jobs-agent"));
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return 1;
    // One per session
    if (!bus.registerService(QStringLiteral("org.zirah.JobsAgent"))) return 0;
    Agent agent;
    QTimer::singleShot(3000, &agent, &Agent::start);   // let the shell's notifications come up first
    return app.exec();
}

#include "agent.moc"
