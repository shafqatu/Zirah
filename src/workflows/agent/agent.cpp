// zirah-workflows-agent: in the session (Wayfire's autostart), it starts the
// workflows whose starters are events rather than a person's hand:
//   folder   new files in a folder (once they've stopped growing)
//   usb      a drive plugged in (a new folder under /media/USER)
//   wifi     joining a Wi-Fi network (iwd's Station on the system bus)
//   login    logging in (once a day at most)
// Only workflows that are allowed. Each run is `zirah-workflow-run --by
// STARTER ID FILE…`, one at a time per workflow; the runner does the rest
// (and says so in a notification when a run doesn't finish).
// Set times belong to Zirah Jobs; dropping and right-clicking to the desktop
// and Files.
#include "catalog.h"
#include "flow.h"
#include "mountwatch.h"
#include "run.h"
#include "trust.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusArgument>
#include <QDateTime>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDate>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include <cstdio>
#include <functional>
#include <unistd.h>

namespace
{
void say(const QString &s) { std::fputs((s + u'\n').toUtf8().constData(), stderr); }

QString runner()
{
    const QByteArray env = qgetenv("ZIRAH_WORKFLOW_RUN");   // tests: the build's runner
    return env.isEmpty() ? QStringLiteral("/usr/libexec/zirah-workflow-run") : QString::fromLocal8Bit(env);
}

class Agent : public QObject
{
    Q_OBJECT

  public:
    Agent()
    {
        QDir().mkpath(wf::flowsDir());
        m_flowsWatch.addPath(wf::flowsDir());
        connect(&m_flowsWatch, &QFileSystemWatcher::directoryChanged, this, [this] { m_reload.start(); });
        connect(&m_flowsWatch, &QFileSystemWatcher::fileChanged, this, [this] { m_reload.start(); });
        m_reload.setSingleShot(true);
        m_reload.setInterval(800);
        connect(&m_reload, &QTimer::timeout, this, &Agent::reload);

        m_folderTick.setSingleShot(true);
        m_folderTick.setInterval(2000);
        connect(&m_folderTick, &QTimer::timeout, this, &Agent::checkFolders);
        connect(&m_foldersWatch, &QFileSystemWatcher::directoryChanged, this, [this](const QString &dir) { m_dirty.insert(dir); m_folderTick.start(); });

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

        // Wi-Fi: iwd's Station says when it's connected, and to which network
        QDBusConnection::systemBus().connect(QStringLiteral("net.connman.iwd"), QString(), QStringLiteral("org.freedesktop.DBus.Properties"),
                                             QStringLiteral("PropertiesChanged"), this, SLOT(onIwdChanged(QDBusMessage)));

        reload();
        QTimer::singleShot(4000, this, &Agent::loginOnce);   // after the desktop is up
    }

  private slots:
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
        // Folders to watch: those of "new files in a folder" starters
        QSet<QString> want;
        for (const wf::Flow &f : std::as_const(m_flows))
            if (f.hasStarter(QStringLiteral("folder"))) {
                const QString dir = wf::folderPath(f.starter(QStringLiteral("folder")).set.value("folder").toString());
                if (QFileInfo(dir).isDir()) {
                    want.insert(dir);
                    if (!m_known.contains(f.id + u'|' + dir)) remember(f.id, dir);   // what's there now isn't new
                }
            }
        const QStringList now = m_foldersWatch.directories();
        for (const QString &d : now)
            if (!want.contains(d)) m_foldersWatch.removePath(d);
        for (const QString &d : want)
            if (!now.contains(d)) m_foldersWatch.addPath(d);
    }

    void checkFolders()
    {
        const QSet<QString> dirs = std::exchange(m_dirty, {});
        for (const wf::Flow &f : std::as_const(m_flows)) {
            if (!f.hasStarter(QStringLiteral("folder"))) continue;
            const QString dir = wf::folderPath(f.starter(QStringLiteral("folder")).set.value("folder").toString());
            if (!dirs.contains(dir) || m_running.contains(f.id)) continue;
            const QSet<QString> seen = seenOf(f.id, dir);
            QStringList fresh;
            const QFileInfoList list = QDir(dir).entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
            for (const QFileInfo &fi : list) {
                const QString key = fi.fileName();
                if (seen.contains(key) || key.startsWith(u'.') || key.endsWith(QLatin1String(".part")) || key.endsWith(QLatin1String(".crdownload"))) continue;
                // Still being written? Wait for the next look
                if (fi.lastModified().msecsTo(QDateTime::currentDateTime()) < 1500) { m_dirty.insert(dir); m_folderTick.start(); continue; }
                fresh.append(fi.absoluteFilePath());
            }
            if (fresh.isEmpty()) continue;
            // Taken as seen now, so the run's own results in the same folder don't start it again
            remember(f.id, dir);
            run(f, QStringLiteral("folder"), fresh, [this, id = f.id, dir] { remember(id, dir); });
        }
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
        if (!changed.contains(QStringLiteral("ConnectedNetwork"))) return;
        const QString path = qdbus_cast<QDBusObjectPath>(changed.value(QStringLiteral("ConnectedNetwork"))).path();
        if (path.isEmpty() || path == QLatin1String("/")) return;
        QDBusMessage get = QDBusMessage::createMethodCall(QStringLiteral("net.connman.iwd"), path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
        get << QStringLiteral("net.connman.iwd.Network") << QStringLiteral("Name");
        const QDBusReply<QDBusVariant> name = QDBusConnection::systemBus().call(get, QDBus::Block, 3000);
        if (!name.isValid()) return;
        const QString network = name.value().variant().toString();
        say(QStringLiteral("joined the Wi-Fi network “%1”").arg(network));
        for (const wf::Flow &f : std::as_const(m_flows)) {
            if (!f.hasStarter(QStringLiteral("wifi"))) continue;
            if (f.starter(QStringLiteral("wifi")).set.value("network").toString().compare(network, Qt::CaseInsensitive) != 0) continue;
            // Not again within ten minutes (a wobbly connection)
            const qint64 last = m_wifiAt.value(f.id);
            if (last && QDateTime::currentMSecsSinceEpoch() - last < 10 * 60 * 1000) continue;
            m_wifiAt.insert(f.id, QDateTime::currentMSecsSinceEpoch());
            run(f, QStringLiteral("wifi"), {});
        }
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
    }

  private:
    void drivePluggedIn(const QString &mount, const QString &label)
    {
        for (const wf::Flow &f : std::as_const(m_flows)) {
            if (!f.hasStarter(QStringLiteral("usb")) || m_running.contains(f.id)) continue;
            const QVariantMap s = f.starter(QStringLiteral("usb")).set;
            const QString want = s.value("label").toString();
            if (!want.isEmpty() && want.compare(label, Qt::CaseInsensitive) != 0) continue;
            const QString sub = s.value("folder").toString().trimmed();
            const QString dir = sub.isEmpty() ? mount : QDir::cleanPath(mount + u'/' + sub);
            if (!QFileInfo(dir).isDir() || !QFileInfo(dir).canonicalFilePath().startsWith(QFileInfo(mount).canonicalFilePath())) continue;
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
            run(f, QStringLiteral("usb"), fresh);
        }
    }

    void run(const wf::Flow &f, const QString &by, const QStringList &files, std::function<void()> after = {})
    {
        if (m_running.contains(f.id)) return;
        m_running.insert(f.id);
        auto *p = new QProcess(this);
        p->setProcessChannelMode(QProcess::ForwardedErrorChannel);
        QStringList args{QStringLiteral("--by"), by, f.id};
        args += files;
        connect(p, &QProcess::finished, this, [this, p, id = f.id, after](int code, QProcess::ExitStatus) {
            m_running.remove(id);
            say(QStringLiteral("%1 ended (%2)").arg(id).arg(code));
            if (after) after();
            p->deleteLater();
        });
        p->start(runner(), args);
        say(QStringLiteral("%1 started by %2").arg(f.id, by));
    }

    // The files in a folder now, taken as seen for a workflow
    void remember(const QString &id, const QString &dir)
    {
        m_known.insert(id + u'|' + dir);
        QJsonObject all = readState(QStringLiteral("folders"));
        QJsonArray names;
        const QStringList now = QDir(dir).entryList(QDir::Files | QDir::NoDotAndDotDot);
        for (const QString &n : now) names.append(n);
        all.insert(id + u'|' + dir, names);
        writeState(QStringLiteral("folders"), all);
    }
    QSet<QString> seenOf(const QString &id, const QString &dir)
    {
        QSet<QString> out;
        for (const QJsonValue &v : readState(QStringLiteral("folders")).value(id + u'|' + dir).toArray()) out.insert(v.toString());
        return out;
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
    QFileSystemWatcher m_flowsWatch, m_foldersWatch, m_mediaWatch;
    QTimer m_reload, m_folderTick, m_drivePoll;
    QSet<QString> m_dirty, m_known, m_running, m_mounted;
    QStringList m_mediaRoots;
    QHash<QString, qint64> m_wifiAt;
};
} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-workflows-agent"));
    Agent agent;
    return app.exec();
}

#include "agent.moc"
