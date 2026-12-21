#include "updates.h"
#include "notifications.h"
#include "shell.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlEngine>

namespace {
const QString kService = QStringLiteral("org.zirah.Updates");
const QString kPath = QStringLiteral("/org/zirah/Updates");
const QString kInterface = QStringLiteral("org.zirah.Updates1");
// A security fix that waited this long asks once more
constexpr qint64 kSecurityWait = 3 * 24 * 3600;
UpdatesWatch *s_instance = nullptr;

QString shownPath()
{
    return qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + QStringLiteral("/.local/state")) + QStringLiteral("/zirah/updates-shown.json");
}
}   // namespace

UpdatesWatch::UpdatesWatch(QObject *parent) : QObject(parent)
{
    s_instance = this;
    loadShown();
    m_soon.setSingleShot(true);
    m_soon.setInterval(800);
    connect(&m_soon, &QTimer::timeout, this, &UpdatesWatch::read);
    m_reminder.setSingleShot(true);
    connect(&m_reminder, &QTimer::timeout, this, &UpdatesWatch::consider);

    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(kService, kPath, kInterface, QStringLiteral("Changed"), this, SLOT(serviceChanged()));
    // The service is started when asked, and may stop when idle: read it again when it's back
    auto *watcher = new QDBusServiceWatcher(kService, bus, QDBusServiceWatcher::WatchForRegistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, [this] { m_soon.start(); });
    // Once, a moment after the desktop is up (and its notification server)
    QTimer::singleShot(4000, this, &UpdatesWatch::read);
}

UpdatesWatch *UpdatesWatch::instance() { return s_instance; }

UpdatesWatch *UpdatesWatch::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new UpdatesWatch;
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

void UpdatesWatch::serviceChanged() { m_soon.start(); }

void UpdatesWatch::read()
{
    if (m_reading) { m_readAgain = true; return; }
    m_reading = true;
    const QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("Status"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        m_reading = false;
        const QDBusMessage r = w->reply();
        // No service (a build that isn't sealed) or no answer: nothing to show, nothing to say
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
            const QJsonObject s = QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).object();
            const QString ready = s.value(QStringLiteral("Ready")).toString();
            const bool security = !ready.isEmpty() && s.value(QStringLiteral("Security")).toBool();
            const qint64 since = qint64(s.value(QStringLiteral("ReadySince")).toDouble());
            if (ready != m_ready || security != m_security || since != m_readySince) {
                m_ready = ready;
                m_security = security;
                m_readySince = since;
                emit changed();
            }
            consider();
            readAddons();
        }
        if (m_readAgain) {
            m_readAgain = false;
            read();
        }
    });
}

// What to say, once each: that it's ready, and (a security fix) after three days
void UpdatesWatch::consider()
{
    m_reminder.stop();
    if (m_ready.isEmpty()) return;
    const qint64 left = m_security && m_readySince > 0 ? m_readySince + kSecurityWait - QDateTime::currentSecsSinceEpoch() : -1;
    const bool remind = m_security && m_readySince > 0 && left <= 0 && m_shownReminder != m_ready;
    const QStringList restartOrLater{QStringLiteral("default"), QString(), QStringLiteral("restart"), tr("Restart now"), QStringLiteral("later"), tr("Later")};
    const QStringList restartOrTonight{QStringLiteral("default"), QString(), QStringLiteral("restart"), tr("Restart now"), QStringLiteral("tonight"), tr("Tonight")};
    if (remind) {
        // (when it has waited that long already, this says both)
        if (say(tr("A security fix has waited 3 days. Restart today?"), tr("Zirah %1 is ready: it goes in when you restart.").arg(m_ready), restartOrTonight)) {
            m_shownReady = m_shownReminder = m_ready;
            saveShown();
        }
        return;
    }
    if (m_shownReady != m_ready) {
        if (!say(tr("Zirah %1 is ready").arg(m_ready), tr("Restart when it suits you."), restartOrLater)) return;
        m_shownReady = m_ready;
        saveShown();
    }
    // Look again when the three days are up (at least every hour: a computer asleep doesn't count the time)
    if (m_security && m_readySince > 0 && m_shownReminder != m_ready && left > 0)
        m_reminder.start(int(qMin<qint64>(left * 1000 + 1000, 3600 * 1000)));
}

bool UpdatesWatch::say(const QString &summary, const QString &body, const QStringList &actions)
{
    NotificationServer *notes = NotificationServer::instance();
    if (!notes) {
        // (not up yet: say it in a moment)
        m_reminder.start(5000);
        return false;
    }
    if (!m_hooked) {
        m_hooked = true;
        connect(notes, &NotificationServer::actionInvoked, this, [this](uint id, const QString &key) {
            if (!m_notes.contains(id)) return;
            m_notes.remove(id);
            if (key == QLatin1String("restart")) restartToUpdate();
            else if (key == QLatin1String("default")) openPage();
            else if (key == QLatin1String("drivers")) {
                if (ShellController *shell = ShellController::instance()) shell->openSettingsPage(QStringLiteral("drivers"));
            }
            // Later, Tonight: put away; the dot and "Restart to update" stay
        });
        connect(notes, &NotificationServer::closed, this, [this](uint id, uint) { m_notes.remove(id); });
    }
    const uint id = notes->notify(tr("Updates"), 0, iconPath(), summary, body, actions, QVariantMap(), -1);
    if (id) m_notes.insert(id, true);
    return id != 0;
}

// A graphics add-on that didn't load at this start: say so once, after login
void UpdatesWatch::readAddons()
{
    QFile bootFile(QStringLiteral("/proc/sys/kernel/random/boot_id"));
    const QString boot = bootFile.open(QIODevice::ReadOnly) ? QString::fromLatin1(bootFile.readAll()).trimmed() : QString();
    if (boot.isEmpty() || boot == m_shownAddonBoot) return;
    const QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("Addons"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, boot](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty() || boot == m_shownAddonBoot) return;
        const QJsonArray list = QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).array();
        for (const QJsonValue &v : list) {
            const QJsonObject a = v.toObject();
            if (a.value(QStringLiteral("kind")).toString() != QLatin1String("graphics") || a.value(QStringLiteral("state")).toString() != QLatin1String("bad")) continue;
            const QString title = a.value(QStringLiteral("title")).toString();
            const QString name = title.endsWith(QLatin1String(" driver")) ? title.chopped(7) : title;   // "NVIDIA"
            if (!say(tr("Safe graphics this time"),
                     tr("The %1 add-on didn’t load, so Zirah started with the free driver. Games and 3D are slow for now.").arg(name),
                     {QStringLiteral("drivers"), tr("Open Drivers"), QStringLiteral("later"), tr("Later")}))
                return;
            m_shownAddonBoot = boot;
            saveShown();
            return;
        }
    });
}

void UpdatesWatch::restartToUpdate()
{
    if (ShellController *shell = ShellController::instance()) shell->closePanels();
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("RestartToUpdate"));
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 5 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (!w->isError()) return;
        const QDBusError e = w->error();
        // The computer going down takes the bus with it: that isn't a failure
        if (e.type() == QDBusError::NoReply || e.type() == QDBusError::Disconnected || e.type() == QDBusError::Timeout) return;
        NotificationServer *notes = NotificationServer::instance();
        if (!notes) return;
        const QString why = e.type() == QDBusError::AccessDenied ? tr("That needs an administrator’s password.")
                          : e.type() == QDBusError::ServiceUnknown ? tr("Zirah’s update service isn’t running.")
                          : e.message();
        notes->notify(tr("Updates"), 0, iconPath(), tr("Zirah couldn’t restart to update"), why, QStringList(),
                      QVariantMap{{QStringLiteral("transient"), true}}, -1);
    });
}

void UpdatesWatch::openPage()
{
    if (ShellController *shell = ShellController::instance()) shell->openSettingsPage(QStringLiteral("updates"));
}

void UpdatesWatch::loadShown()
{
    QFile f(shownPath());
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    m_shownReady = o.value(QStringLiteral("ready")).toString();
    m_shownReminder = o.value(QStringLiteral("reminder")).toString();
    m_shownAddonBoot = o.value(QStringLiteral("addonBoot")).toString();
}

void UpdatesWatch::saveShown()
{
    const QString path = shownPath();
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("ready"), m_shownReady}, {QStringLiteral("reminder"), m_shownReminder},
                                      {QStringLiteral("addonBoot"), m_shownAddonBoot}}).toJson(QJsonDocument::Compact));
}

// The Updates picture for the theme (as Control Panel shows it), or none
QString UpdatesWatch::iconPath() const
{
    static const QHash<QString, QString> keys{{QStringLiteral("Frosted"), QStringLiteral("frosted")}, {QStringLiteral("Glass"), QStringLiteral("glass")},
                                              {QStringLiteral("Gel"), QStringLiteral("gel")}, {QStringLiteral("Unix Classic"), QStringLiteral("unix")},
                                              {QStringLiteral("Gray Classic"), QStringLiteral("gray")}, {QStringLiteral("Mono"), QStringLiteral("mono")}};
    const ShellController *shell = ShellController::instance();
    const QString key = keys.value(shell ? shell->themeName() : QString(), QStringLiteral("frosted"));
    const QString path = QStringLiteral("/usr/share/zirah/icons/%1/updates.png").arg(key);
    return QFileInfo::exists(path) ? path : QString();
}
