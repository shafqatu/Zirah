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
#include <QLocale>
#include <QQmlEngine>

namespace {
const QString kService = QStringLiteral("org.zirah.Updates");
const QString kPath = QStringLiteral("/org/zirah/Updates");
const QString kInterface = QStringLiteral("org.zirah.Updates1");
// A security fix that waited this long asks once more
constexpr qint64 kSecurityWait = 3 * 24 * 3600;
// Later: said again the next day
constexpr qint64 kLaterWait = 24 * 3600;
// "Only when I check": this long without a check is said once
constexpr qint64 kStaleWait = 30 * 24 * 3600;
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
            const bool security = s.value(QStringLiteral("Security")).toBool();
            const qint64 since = qint64(s.value(QStringLiteral("ReadySince")).toDouble());
            if (ready != m_ready || security != m_security || since != m_readySince) {
                m_ready = ready;
                m_security = security;
                m_readySince = since;
                emit changed();
            }
            m_available = s.value(QStringLiteral("Available")).toString();
            // "Zirah 0.9.7 is ready" stayed in the list after restarting into 0.9.7 (24 Dec
            // 2026). Each notice is marked with its version: one about a version that has
            // gone in, isn't ready any more or was skipped goes, also from before a restart;
            // so does "is out" once it has downloaded
            closeSaid(QStringLiteral("updates-ready:"), m_ready.isEmpty() ? QString() : QStringLiteral("updates-ready:") + m_ready);
            closeSaid(QStringLiteral("updates-out:"), m_ready.isEmpty() && !m_available.isEmpty() ? QStringLiteral("updates-out:") + m_available : QString());
            // (Zirah 0.9.7 and older said it without a mark: the one about the version running now goes too)
            const QString current = s.value(QStringLiteral("Current")).toString();
            if (!current.isEmpty() && current != m_ready)
                if (NotificationServer *notes = NotificationServer::instance()) {
                    notes->closeUnmarked(tr("Updates"), tr("Zirah %1 is ready").arg(current));
                    notes->closeUnmarked(tr("Updates"), tr("A security fix has waited 3 days. Restart today?"));
                }
            m_mode = s.value(QStringLiteral("Mode")).toString();
            if (m_mode.isEmpty()) m_mode = s.value(QStringLiteral("AutoDownload")).toBool(true) ? QStringLiteral("auto") : QStringLiteral("ask");
            m_state = s.value(QStringLiteral("State")).toString();
            m_size = qint64(s.value(QStringLiteral("Size")).toDouble());
            m_lastCheck = qint64(s.value(QStringLiteral("LastCheck")).toDouble());
            m_modeSince = qint64(s.value(QStringLiteral("ModeSince")).toDouble());
            m_newsTitles.clear();
            for (const QJsonValue &n : s.value(QStringLiteral("Notes")).toArray()) {
                const QString title = n.toObject().value(QStringLiteral("title")).toString();
                if (!title.isEmpty()) m_newsTitles << title;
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

// What to say, once each: that a version is out (Ask me first), that it's
// ready, a security fix after three days, what Later put off until the next
// day, and with "Only when I check" a month without a check
void UpdatesWatch::consider()
{
    m_reminder.stop();
    const qint64 nowS = QDateTime::currentSecsSinceEpoch();
    qint64 nextIn = -1;   // seconds until there's something to say again
    const auto soon = [&nextIn](qint64 secs) { if (secs > 0 && (nextIn < 0 || secs < nextIn)) nextIn = secs; };
    // Later: due again?
    const auto laterDue = [this, nowS, &soon](const QString &v) {
        const qint64 until = m_later.value(v);
        if (until <= 0) return false;
        if (until > nowS) { soon(until - nowS); return false; }
        return true;
    };
    const QStringList skip{QStringLiteral("skip"), tr("Skip this version")};

    if (!m_ready.isEmpty()) {
        const qint64 left = m_security && m_readySince > 0 ? m_readySince + kSecurityWait - nowS : -1;
        const bool remind = m_security && m_readySince > 0 && left <= 0 && m_shownReminder != m_ready;
        const QStringList restartOrLater = QStringList{QStringLiteral("default"), QString(), QStringLiteral("restart"), tr("Restart now"), QStringLiteral("later"), tr("Later")} + skip;
        const QStringList restartOrTonight{QStringLiteral("default"), QString(), QStringLiteral("restart"), tr("Restart now"), QStringLiteral("tonight"), tr("Tonight")};
        if (remind) {
            // (when it has waited that long already, this says both)
            if (say(tr("A security fix has waited 3 days. Restart today?"), tr("Zirah %1 is ready: it goes in when you restart.").arg(m_ready), restartOrTonight, m_ready,
                    QStringLiteral("updates-ready:") + m_ready)) {
                m_shownReady = m_shownReminder = m_ready;
                m_later.remove(m_ready);
                saveShown();
            }
            return;
        }
        if (m_shownReady != m_ready || laterDue(m_ready)) {
            if (!say(tr("Zirah %1 is ready").arg(m_ready), tr("It goes in when you restart. Your files and settings are kept."), restartOrLater, m_ready,
                     QStringLiteral("updates-ready:") + m_ready))
                return;
            m_shownReady = m_ready;
            m_later.remove(m_ready);
            saveShown();
        }
        // Look again when the three days are up
        if (m_security && m_readySince > 0 && m_shownReminder != m_ready && left > 0) soon(left + 1);
    } else if (!m_available.isEmpty() && m_mode != QLatin1String("auto") && m_state != QLatin1String("downloading")) {
        // Ask me first (or found by a check): nothing downloads until Download
        if (m_shownAvailable != m_available || laterDue(m_available)) {
            QStringList parts;
            if (m_size > 0) parts << tr("%1 to download.").arg(QLocale().formattedDataSize(m_size, 0, QLocale::DataSizeTraditionalFormat));
            if (!m_newsTitles.isEmpty()) parts << tr("What’s new: %1.").arg(QLocale().createSeparatedList(m_newsTitles.mid(0, 3)));
            if (parts.isEmpty()) parts << tr("It goes into the second copy of Zirah, so nothing changes until you restart.");
            if (!say(tr("Zirah %1 is out").arg(m_available), parts.join(QLatin1Char(' ')),
                     QStringList{QStringLiteral("default"), QString(), QStringLiteral("download"), tr("Download"), QStringLiteral("later"), tr("Later")} + skip, m_available,
                     QStringLiteral("updates-out:") + m_available))
                return;
            m_shownAvailable = m_available;
            m_later.remove(m_available);
            saveShown();
        }
    }

    // Only when I check: a month without one, said once (from the last check,
    // or from when the choice was made)
    if (m_mode == QLatin1String("manual")) {
        const qint64 base = qMax(m_lastCheck, m_modeSince);
        if (base > 0 && m_shownStale != base) {
            const qint64 due = base + kStaleWait - nowS;
            if (due > 0) soon(due + 1);
            else if (say(tr("Zirah hasn’t looked for updates in a month"), tr("You chose Only when I check. Security fixes may be waiting."),
                         {QStringLiteral("check"), tr("Check now"), QStringLiteral("dismiss"), tr("Later")})) {
                m_shownStale = base;
                saveShown();
            }
        }
    }
    // (at least every hour: a computer asleep doesn't count the time)
    if (nextIn > 0) m_reminder.start(int(qMin<qint64>(nextIn * 1000, 3600 * 1000)));
}

// The notices said with a mark starting so go, but the one marked keep
void UpdatesWatch::closeSaid(const QString &prefix, const QString &keep)
{
    if (NotificationServer *notes = NotificationServer::instance()) notes->closeTagged(prefix, keep);
}

bool UpdatesWatch::say(const QString &summary, const QString &body, const QStringList &actions, const QString &about, const QString &tag)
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
            const QString version = m_notes.take(id);
            act(key, version);
        });
        connect(notes, &NotificationServer::closed, this, [this](uint id, uint) { m_notes.remove(id); });
    }
    const uint id = notes->notify(tr("Updates"), 0, iconPath(), summary, body, actions,
                                  tag.isEmpty() ? QVariantMap() : QVariantMap{{QStringLiteral("x-zirah-tag"), tag}}, -1);
    if (id) m_notes.insert(id, about);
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

// A card's button
void UpdatesWatch::act(const QString &key, const QString &version)
{
    if (key == QLatin1String("restart")) restartToUpdate();
    else if (key == QLatin1String("default")) openPage();
    else if (key == QLatin1String("drivers")) {
        if (ShellController *shell = ShellController::instance()) shell->openSettingsPage(QStringLiteral("drivers"));
    } else if (key == QLatin1String("download")) {
        callService(QStringLiteral("Download"), {}, tr("Zirah couldn’t download the update"));
    } else if (key == QLatin1String("check")) {
        callService(QStringLiteral("Check"), {}, tr("Zirah couldn’t look for updates"));
        openPage();
    } else if (key == QLatin1String("later") && !version.isEmpty()) {
        // Again tomorrow (a ready one still goes in at the next restart)
        m_later.insert(version, QDateTime::currentSecsSinceEpoch() + kLaterWait);
        saveShown();
        consider();
    } else if (key == QLatin1String("skip") && !version.isEmpty()) {
        // A security fix asks once more, in Control Panel; any other goes at once
        if (m_security) {
            if (ShellController *shell = ShellController::instance()) shell->openSettingsPage(QStringLiteral("updates/skip"));
        } else {
            callService(QStringLiteral("Skip"), {version}, tr("Zirah couldn’t skip the update"));
        }
    }
    // Tonight, dismiss: put away; the dot and the power menu's items stay
}

// A method of the update service that may ask for a password; a failure is said on a card
void UpdatesWatch::callService(const QString &method, const QVariantList &args, const QString &failTitle)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 5 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, failTitle](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (!w->isError()) return;
        const QDBusError e = w->error();
        NotificationServer *notes = NotificationServer::instance();
        if (!notes) return;
        const QString why = e.type() == QDBusError::AccessDenied ? tr("That needs an administrator’s password.")
                          : e.type() == QDBusError::ServiceUnknown ? tr("Zirah’s update service isn’t running.")
                          : e.message();
        notes->notify(tr("Updates"), 0, iconPath(), failTitle, why, QStringList(), QVariantMap{{QStringLiteral("transient"), true}}, -1);
    });
}

// The power menu's plain Restart or Shut down while an update is ready
void UpdatesWatch::powerWithout(const QString &what)
{
    if (ShellController *shell = ShellController::instance()) shell->askPowerKeeping(what);
}

// Just before the computer goes down that way: today's version starts next, this once
void UpdatesWatch::keepThen(const std::function<void()> &then)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("KeepForNextStart"));
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, then](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (!w->isError()) { then(); return; }
        // Not kept: don't go down, or the update would go in after all
        const QDBusError e = w->error();
        // (the service's two reasons, in the person's language)
        QString why = e.message();
        if (e.type() == QDBusError::ServiceUnknown) why = tr("Zirah’s update service isn’t running.");
        else if (why.startsWith(QLatin1String("This computer's start-up doesn't say"))) why = tr("This computer’s start-up doesn’t say which version it started.");
        else if (why.startsWith(QLatin1String("The start-up choice couldn't"))) why = tr("The start-up choice couldn’t be set.");
        if (NotificationServer *notes = NotificationServer::instance())
            notes->notify(tr("Updates"), 0, iconPath(), tr("Zirah couldn’t keep this version for the next start"),
                          tr("Nothing was restarted. %1").arg(why),
                          QStringList(), QVariantMap{{QStringLiteral("transient"), true}}, -1);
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
    m_shownAvailable = o.value(QStringLiteral("available")).toString();
    m_shownStale = qint64(o.value(QStringLiteral("stale")).toDouble());
    const QJsonObject later = o.value(QStringLiteral("later")).toObject();
    for (auto it = later.begin(); it != later.end(); ++it) m_later.insert(it.key(), qint64(it.value().toDouble()));
}

void UpdatesWatch::saveShown()
{
    const QString path = shownPath();
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    QJsonObject later;
    for (auto it = m_later.cbegin(); it != m_later.cend(); ++it)
        if (it.key() == m_ready || it.key() == m_available) later.insert(it.key(), double(it.value()));   // (only what can still be said)
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("ready"), m_shownReady}, {QStringLiteral("reminder"), m_shownReminder},
                                      {QStringLiteral("addonBoot"), m_shownAddonBoot}, {QStringLiteral("available"), m_shownAvailable},
                                      {QStringLiteral("stale"), double(m_shownStale)}, {QStringLiteral("later"), later}})
                .toJson(QJsonDocument::Compact));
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
