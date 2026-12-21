// zirah-health-notices: in every signed-in session (started by the desktop's
// autostart, /etc/xdg/autostart/org.zirah.HealthNotices.desktop), the two
// notes about this computer's hardware that everyone who signs in sees:
//
//   - A disk that may fail: Zirah's disk watcher (zirah-disk-health, every
//     10 minutes) found a disk at "Keep an eye on it" or "Back up now". The
//     notification says so in plain words, with Back up now (Zirah Backup at
//     once, the most important folders first: `zirah-backup run --now
//     --first`; with no backup set up yet, Control Panel › Backup asks where),
//     Details (Control Panel › Hardware › Storage) and Remind me tomorrow. A
//     failing disk's notice stays until someone acts; it comes back each day
//     until the disk is replaced or healthy again.
//   - After a restart for a firmware update: fwupd's history says how it went
//     ("Firmware updated: this computer's firmware is now 1.16", or that it
//     didn't go in and nothing changed), with Show history (Control Panel ›
//     Updates & Recovery). fwupd is asked only when its history changed since
//     this account last looked, so it isn't started at every sign-in.
//
// What was shown is kept in ~/.local/state/zirah/health-notices.json.
#include "healthwords.h"

#include "../firmware/fwupdbus.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

namespace
{
const QString kPending = QStringLiteral("/var/lib/fwupd/pending.db");

QString statePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/health-notices.json");
}

QString today() { return QDate::currentDate().toString(Qt::ISODate); }

void openSettings(const QString &page)
{
    QProcess::startDetached(QStringLiteral("zirah-control-panel"), {QStringLiteral("--page"), page});
}
}   // namespace

class Notices : public QObject
{
    Q_OBJECT
public:
    Notices()
    {
        QFile f(statePath());
        if (f.open(QIODevice::ReadOnly)) m_state = QJsonDocument::fromJson(f.readAll()).object();
        QDBusConnection::sessionBus().connect(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                              QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("ActionInvoked"), this,
                                              SLOT(onAction(uint, QString)));
        QDBusConnection::sessionBus().connect(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                              QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("NotificationClosed"), this,
                                              SLOT(onClosed(uint, uint)));
        // The session ends with the shell: so does this
        auto *shell = new QDBusServiceWatcher(QStringLiteral("org.freedesktop.Notifications"), QDBusConnection::sessionBus(),
                                              QDBusServiceWatcher::WatchForOwnerChange, this);
        connect(shell, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &owner) {
            if (owner.isEmpty()) m_leave.start();
            else m_leave.stop();
        });
        m_leave.setSingleShot(true);
        m_leave.setInterval(8000);
        connect(&m_leave, &QTimer::timeout, this, [] {
            if (!QDBusConnection::sessionBus().interface()->isServiceRegistered(QStringLiteral("org.freedesktop.Notifications")))
                QCoreApplication::quit();
        });
        // The watcher replaces its file whole: the folder is watched, and the file again each time
        const QString dir = QFileInfo(diskhealth::runFile()).path();
        if (QFileInfo::exists(dir)) m_watch.addPath(dir);
        connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
        connect(&m_watch, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
        m_debounce.setSingleShot(true);
        m_debounce.setInterval(1500);
        connect(&m_debounce, &QTimer::timeout, this, &Notices::disks);
        // A new day: the notices come back (and the folder, if it wasn't there at sign-in)
        m_hourly.setInterval(60 * 60 * 1000);
        connect(&m_hourly, &QTimer::timeout, this, [this, dir] {
            if (!m_watch.directories().contains(dir) && QFileInfo::exists(dir)) m_watch.addPath(dir);
            disks();
        });
        m_hourly.start();
    }

    void start()
    {
        disks();
        firmware();
    }

private slots:
    void onAction(uint id, const QString &key)
    {
        if (!m_notes.contains(id)) return;
        const QString what = m_notes.value(id);
        if (what.startsWith(QLatin1String("disk:"))) {
            const QString disk = what.mid(5);
            if (key == QLatin1String("backup")) backUpNow();
            else if (key == QLatin1String("tomorrow")) remember(disk, QStringLiteral("snooze"), QDate::currentDate().addDays(1).toString(Qt::ISODate));
            else openSettings(disk.isEmpty() ? QStringLiteral("hardware/storage") : QStringLiteral("hardware/storage/") + disk);
            if (key != QLatin1String("tomorrow")) remember(disk, QStringLiteral("acted"), today());
        } else if (what == QLatin1String("firmware")) {
            openSettings(QStringLiteral("updates/firmware"));
        }
        m_notes.remove(id);
    }
    void onClosed(uint id, uint) { m_notes.remove(id); }

private:
    void save()
    {
        QDir().mkpath(QFileInfo(statePath()).path());
        QSaveFile f(statePath());
        if (!f.open(QIODevice::WriteOnly)) return;
        f.write(QJsonDocument(m_state).toJson(QJsonDocument::Compact));
        f.commit();
    }
    void remember(const QString &disk, const QString &key, const QString &value)
    {
        QJsonObject disks = m_state.value(QLatin1String("disks")).toObject();
        QJsonObject d = disks.value(disk).toObject();
        d.insert(key, value);
        disks.insert(disk, d);
        m_state.insert(QStringLiteral("disks"), disks);
        save();
    }

    uint notify(const QString &app, const QString &icon, const QString &summary, const QString &body, const QStringList &actions, int urgency,
                const QString &what)
    {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
        m << app << uint(0) << icon << summary << body << actions
          << QVariantMap{{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.ControlPanel")},
                         {QStringLiteral("urgency"), QVariant::fromValue(uchar(urgency))}}
          << int(urgency == 2 ? 0 : -1);
        const QDBusMessage reply = QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return 0;
        const uint id = reply.arguments().first().toUInt();
        m_notes.insert(id, what);
        return id;
    }

    // Disks at "Keep an eye on it" or "Back up now": once a day each (Remind me tomorrow: not
    // today), again at once when one gets worse
    void disks()
    {
        const QString runFile = diskhealth::runFile();
        if (QFileInfo::exists(runFile) && !m_watch.files().contains(runFile)) m_watch.addPath(runFile);
        QJsonObject seen = m_state.value(QLatin1String("disks")).toObject();
        bool changed = false;
        for (const QVariant &v : diskhealth::drives()) {
            const QVariantMap d = v.toMap();
            const QString key = d.value(QStringLiteral("key")).toString();
            const QString level = d.value(QStringLiteral("level")).toString();
            QJsonObject s = seen.value(key).toObject();
            if (level != QLatin1String("warn") && level != QLatin1String("bad")) {
                if (!s.isEmpty()) { seen.remove(key); changed = true; }
                continue;
            }
            const bool worse = s.value(QLatin1String("level")).toString() != level;
            const QString snooze = s.value(QLatin1String("snooze")).toString();
            if (!worse && (s.value(QLatin1String("shown")).toString() == today() || (!snooze.isEmpty() && snooze > today()))) continue;
            const bool bad = level == QLatin1String("bad");
            const bool system = d.value(QStringLiteral("system")).toBool();
            QString title = d.value(QStringLiteral("title")).toString();
            if (bad && system) title = tr("This computer’s disk may fail soon");
            else if (bad) title = tr("%1 may fail soon").arg(d.value(QStringLiteral("name")).toString());
            else title = tr("%1: %2").arg(d.value(QStringLiteral("name")).toString(), d.value(QStringLiteral("pill")).toString());
            // (the words already end "Back up now, then replace it.")
            const QString body = d.value(QStringLiteral("text")).toString();
            QStringList actions{QStringLiteral("default"), QString()};
            if (system) actions << QStringLiteral("backup") << tr("Back up now");
            actions << QStringLiteral("details") << tr("Details") << QStringLiteral("tomorrow") << tr("Remind me tomorrow");
            if (notify(tr("Disk health"), QStringLiteral("drive-harddisk"), title, body, actions, bad ? 2 : 1, QStringLiteral("disk:") + key)) {
                s.insert(QStringLiteral("level"), level);
                s.insert(QStringLiteral("shown"), today());
                seen.insert(key, s);
                changed = true;
            }
        }
        if (changed) {
            m_state.insert(QStringLiteral("disks"), seen);
            save();
        }
    }

    void backUpNow() { diskhealth::backUpNow(); }

    // After a restart for a firmware update: how it went, from fwupd's history
    void firmware()
    {
        const qint64 last = qint64(m_state.value(QLatin1String("firmwareSeen")).toDouble());
        const QFileInfo pending(kPending);
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        // The first sign-in of this account: nothing older is news
        if (last == 0) {
            m_state.insert(QStringLiteral("firmwareSeen"), double(now));
            save();
            return;
        }
        if (!pending.exists() || pending.lastModified().toSecsSinceEpoch() <= last) return;
        if (!QDBusConnection::systemBus().interface()->activatableServiceNames().value().contains(fwupd::kService)) return;
        qint64 newest = last;
        for (const QVariantMap &h : fwupd::callList(QStringLiteral("GetHistory"))) {
            const qint64 when = h.value(QStringLiteral("Modified")).toLongLong();
            newest = qMax(newest, when);
            if (when <= last) continue;
            // Only the ones that went in at a restart: plugged-in parts update while you watch
            if (!(fwupd::flags(h) & (fwupd::NeedsReboot | fwupd::NeedsShutdown))) continue;
            const uint state = h.value(QStringLiteral("UpdateState")).toUInt();
            const QList<QVariantMap> rel = fwupd::mapList(h.value(QStringLiteral("Release")));
            const QString to = rel.isEmpty() ? QString() : rel.first().value(QStringLiteral("Version")).toString();
            const QString name = h.value(QStringLiteral("Name")).toString();
            const QStringList actions{QStringLiteral("default"), QString(), QStringLiteral("history"), tr("Show history")};
            if (state == fwupd::StateSuccess)
                notify(tr("Firmware updates"), QStringLiteral("system-software-update"), tr("Firmware updated"),
                       tr("%1 is now %2.").arg(name, to), actions, 1, QStringLiteral("firmware"));
            else if (state == fwupd::StateFailed || state == fwupd::StateFailedTransient)
                notify(tr("Firmware updates"), QStringLiteral("system-software-update"), tr("The firmware update didn’t go in"),
                       tr("%1 still runs %2, so nothing changed. Updates & Recovery says why.").arg(name, h.value(QStringLiteral("Version")).toString()),
                       actions, 1, QStringLiteral("firmware"));
        }
        m_state.insert(QStringLiteral("firmwareSeen"), double(qMax(newest, pending.lastModified().toSecsSinceEpoch())));
        save();
    }

    QJsonObject m_state;
    QHash<uint, QString> m_notes;
    QFileSystemWatcher m_watch;
    QTimer m_debounce, m_hourly, m_leave;
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-health-notices"));
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return 1;
    // One per session
    if (!bus.registerService(QStringLiteral("org.zirah.HealthNotices"))) return 0;
    Notices notices;
    QTimer::singleShot(4000, &notices, &Notices::start);   // let the shell's notifications come up first
    return app.exec();
}

#include "notices.moc"
