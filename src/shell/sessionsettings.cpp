#include "sessionsettings.h"

#include "shortcuts.h"
#include "wayfire.h"
#include "wayfireini.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QDebug>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace {
// Screenshot's keys (Print Screen and the others): the shell answers them
// itself and asks Screenshot over D-Bus, instead of letting Wayfire run
// `zirah-screenshot --window`. Screenshot takes a picture at once (Window,
// Screen) only for the shell, so a command line any app could run has to
// ask the person first (src/screenshot/callers.h). The command in
// shortcuts.h says what the key stands for.
struct ScreenshotCall {
    QString method;
    QVariantList args;
    bool valid() const { return !method.isEmpty(); }
};

// "zirah-shell --input-action NAME": NAME, else ""
QString shellAction(const QString &command)
{
    static const QString prefix = QStringLiteral("zirah-shell --input-action ");
    return command.startsWith(prefix) ? command.mid(prefix.size()).trimmed() : QString();
}

ScreenshotCall screenshotCall(const QString &command)
{
    const QStringList words = QProcess::splitCommand(command);
    const int at = words.lastIndexOf(QStringLiteral("zirah-screenshot"));
    if (at < 0) return {};
    const QStringList flags = words.mid(at + 1);
    const bool copy = flags.contains(QStringLiteral("--copy"));
    if (flags.contains(QStringLiteral("--area"))) return {QStringLiteral("Area"), {copy}};
    if (flags.contains(QStringLiteral("--window"))) return {QStringLiteral("Window"), {copy}};
    if (flags.contains(QStringLiteral("--screen"))) return {QStringLiteral("Screen"), {copy}};
    if (flags.contains(QStringLiteral("--record"))) return {QStringLiteral("Record"), {}};
    if (flags.contains(QStringLiteral("--colour")) || flags.contains(QStringLiteral("--color"))) return {QStringLiteral("Colour"), {}};
    if (flags.contains(QStringLiteral("--text"))) return {QStringLiteral("Text"), {}};
    if (flags.contains(QStringLiteral("--stop"))) return {QStringLiteral("StopRecording"), {}};
    for (const QString &f : flags)
        if (f != QLatin1String("--bar") && f != QLatin1String("--copy")) return {};
    if (copy) return {QStringLiteral("Open"), {QString(), true}};
    return {QStringLiteral("Bar"), {}};
}

void callScreenshot(const ScreenshotCall &call)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Screenshot"), QStringLiteral("/org/zirah/Screenshot"),
                                                    QStringLiteral("org.zirah.Screenshot"), call.method);
    m.setArguments(call.args);
    // D-Bus starts Screenshot if it isn't running; it answers before it reads the screen
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 10000));
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [watcher, method = call.method] {
        if (watcher->isError())
            qWarning() << "zirah-shell: Screenshot" << method << ":" << watcher->error().message();
        watcher->deleteLater();
    });
}

// The power button's choice (Control Panel › Power & Battery, written by
// zirah-power-helper): menu (the default), sleep or shutdown
QString powerButtonChoice()
{
    QFile f(QStringLiteral("/etc/systemd/logind.conf.d/60-zirah-power.conf"));
    if (f.open(QIODevice::ReadOnly | QIODevice::Text))
        for (const QByteArray &line : f.readAll().split('\n'))
            if (const QByteArrayView pre("# zirah-power-button: "); line.startsWith(pre)) return QString::fromUtf8(line.mid(pre.size())).trimmed();
    return QStringLiteral("menu");
}
}   // namespace

SessionSettings::SessionSettings(WayfireIpc *ipc, QObject *parent) : QObject(parent), m_ipc(ipc)
{
    load();
    // Keys are caught for a new shortcut only briefly; if Control Panel goes
    // away meanwhile, the shortcuts come back by themselves
    m_suspendGuard.setSingleShot(true);
    m_suspendGuard.setInterval(30000);
    connect(&m_suspendGuard, &QTimer::timeout, this, [this] { suspendShortcuts(false); });
    // A key registered without a command (Screenshot's): Wayfire tells us it was pressed
    connect(m_ipc, &WayfireIpc::event, this, [this](const QString &name, const QJsonObject &data) {
        if (name != QLatin1String("command-binding")) return;
        const qint64 bindingId = qint64(data.value(QLatin1String("binding-id")).toDouble());
        for (auto it = m_bindingIds.cbegin(); it != m_bindingIds.cend(); ++it) {
            if (it.value() != bindingId) continue;
            const Shortcuts::Entry *e = Shortcuts::byId(it.key());
            const ScreenshotCall call = e ? screenshotCall(QString::fromLatin1(e->command)) : ScreenshotCall{};
            if (call.valid() && !m_suspended) callScreenshot(call);
            const QString action = e ? shellAction(QString::fromLatin1(e->command)) : QString();
            if (!action.isEmpty() && !m_suspended) emit inputAction(action);
            return;
        }
    });
}

SessionSettings::~SessionSettings()
{
    if (m_sleeper) { m_sleeper->kill(); m_sleeper->waitForFinished(1000); }
}

QString SessionSettings::path()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/session.json");
}

void SessionSettings::load()
{
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    m_options = o.value(QLatin1String("options")).toObject();
    m_shortcuts = o.value(QLatin1String("shortcuts")).toObject();
    m_power = o.value(QLatin1String("power")).toObject();
}

void SessionSettings::save()
{
    QDir().mkpath(QFileInfo(path()).path());
    // Saved whole or not at all: Control Panel reads it as it changes
    QSaveFile f(path());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"options", m_options}, {"shortcuts", m_shortcuts}, {"power", m_power}}).toJson());
    f.commit();
}

QString SessionSettings::effective(const QString &key) const
{
    return m_options.contains(key) ? m_options.value(key).toString() : WayfireIni::shipped(key);
}

QString SessionSettings::keysOf(const QString &id) const
{
    const Shortcuts::Entry *e = Shortcuts::byId(id);
    if (!e) return {};
    const QString keys = *e->option ? effective(QString::fromLatin1(e->option))
                       : m_shortcuts.contains(id) ? m_shortcuts.value(id).toString() : QString::fromLatin1(e->keys);
    return keys == QLatin1String("none") ? QString() : keys;
}

void SessionSettings::applyOption(const QString &key, const QString &value)
{
    if (!m_ipc->connected()) return;
    // Only what changed: every option sent makes Wayfire reload all of its
    // settings (src/capture/guard.cpp)
    if (m_sent.contains(key) && m_sent.value(key) == value) return;
    m_sent.insert(key, value);
    m_ipc->call(QStringLiteral("wayfire/set-config-options"), QJsonObject{{key, value}}, [key](const QJsonObject &r) {
        if (r.contains(QLatin1String("error"))) qWarning() << "zirah-shell: compositor option" << key << ":" << r;
    });
}

void SessionSettings::applyAll()
{
    qInfo("zirah-shell: applying this person's session settings (%d options)", int(m_options.size()));
    if (!m_ipc->connected()) return;
    m_sent.clear();   // a new connection may be a new Wayfire: send everything again
    // A new connection: whatever was registered before is unregistered first
    // (registerApps), so nothing is bound twice
    for (auto it = m_options.begin(); it != m_options.end(); ++it) applyOption(it.key(), it.value().toString());
    registerApps();
    applyIdle();
    // The power button too, from scratch on this connection
    ++m_powerRound;
    m_powerPending = false;
    unregisterId(m_powerId);
    m_powerId = 0;
    applyPowerButton();
}

QString SessionSettings::setOption(const QString &key, const QString &value)
{
    // Only "section/option", letters, digits, - and _
    static const QRegularExpression re(QStringLiteral("^[a-z0-9_-]+/[a-z0-9_-]+$"));
    if (!re.match(key).hasMatch() || value.size() > 512) return tr("That isn’t a setting.");
    if (value.isEmpty()) m_options.remove(key);
    else m_options.insert(key, value);
    save();
    applyOption(key, effective(key));
    return {};
}

QString SessionSettings::setShortcut(const QString &id, const QString &keys)
{
    const Shortcuts::Entry *e = Shortcuts::byId(id);
    if (!e || !e->editable) return tr("That shortcut can’t be changed.");
    if (*e->option) return setOption(QString::fromLatin1(e->option), keys);
    if (keys.isEmpty()) m_shortcuts.remove(id);
    else m_shortcuts.insert(id, keys);
    save();
    if (!m_suspended) registerApps();
    return {};
}

// Each round of registrations has a number. Replies can come back after a
// newer round started (Wayfire is slow on an emulated or busy machine): a
// binding from an older round is unregistered as soon as its id arrives, so a
// key is never bound twice (it would run its command twice).
void SessionSettings::unregisterId(qint64 bindingId)
{
    if (bindingId && m_ipc->connected())
        m_ipc->call(QStringLiteral("command/unregister-binding"), QJsonObject{{"binding-id", double(bindingId)}});
}

void SessionSettings::registerApps()
{
    if (!m_ipc->connected()) return;
    unregisterApps();
    const quint64 round = m_round;
    for (const Shortcuts::Entry &e : Shortcuts::all()) {
        if (*e.option) continue;
        const QString id = QString::fromLatin1(e.id);
        const QString keys = m_shortcuts.contains(id) ? m_shortcuts.value(id).toString() : QString::fromLatin1(e.keys);
        if (keys.isEmpty() || keys == QLatin1String("none")) continue;
        registerOne(id, keys, QString::fromLatin1(e.command), round);
    }
}

void SessionSettings::registerOne(const QString &id, const QString &keys, const QString &command, quint64 round)
{
    // Screenshot's keys and the shell's own (volume, brightness …) come back
    // to us as "command-binding" events (see the constructor)
    QJsonObject binding{{"binding", keys}, {"exec-always", false}};
    if (!screenshotCall(command).valid() && shellAction(command).isEmpty()) binding.insert(QStringLiteral("command"), command);
    m_ipc->call(QStringLiteral("command/register-binding"), binding,
                [this, id, round](const QJsonObject &r) {
                    // The IPC client hands replies over as {"result": {...}}
                    const QJsonObject res = r.value(QLatin1String("result")).toObject();
                    if (res.contains(QLatin1String("binding-id"))) {
                        const qint64 bindingId = qint64(res.value(QLatin1String("binding-id")).toDouble());
                        if (round != m_round) { unregisterId(bindingId); return; }   // an older round's
                        if (m_bindingIds.contains(id)) unregisterId(m_bindingIds.value(id));
                        m_bindingIds.insert(id, bindingId);
                        return;
                    }
                    qWarning() << "zirah-shell: binding" << id << ":" << r;
                    if (round == m_round) retryLater();
                });
}

void SessionSettings::retryLater()
{
    // Right after login the shell can be faster than Wayfire's command
    // plugin, whose IPC methods aren't there yet: try again in a moment
    if (m_retryPending || m_retries >= 15) return;
    m_retryPending = true;
    ++m_retries;
    QTimer::singleShot(1000, this, [this] {
        m_retryPending = false;
        if (m_suspended) return;
        registerApps();
        applyPowerButton();
    });
}

void SessionSettings::unregisterApps()
{
    // A new round: replies still on their way from the last one are
    // unregistered when they arrive
    ++m_round;
    for (auto it = m_bindingIds.begin(); it != m_bindingIds.end(); ++it) unregisterId(it.value());
    m_bindingIds.clear();
}

void SessionSettings::suspendShortcuts(bool on)
{
    // While Control Panel waits for new keys, the desktop's shortcuts are off,
    // so pressing one reaches the page (which says what uses it) instead of
    // doing it
    if (on == m_suspended) { if (on) m_suspendGuard.start(); return; }
    m_suspended = on;
    if (on) {
        m_suspendGuard.start();
        unregisterApps();
        for (const Shortcuts::Entry &e : Shortcuts::all())
            if (*e.option && e.editable) applyOption(QString::fromLatin1(e.option), QStringLiteral("none"));
    } else {
        m_suspendGuard.stop();
        for (const Shortcuts::Entry &e : Shortcuts::all())
            if (*e.option && e.editable) applyOption(QString::fromLatin1(e.option), effective(QString::fromLatin1(e.option)));
        registerApps();
    }
}

int SessionSettings::powerValue(const QString &key) const
{
    if (m_power.contains(key)) return m_power.value(key).toInt();
    // Laptops: screen off after 2 minutes on battery, 10 plugged in; sleep
    // after 15 and 60. Desktops: screen off after 10, and no sleep (some
    // graphics cards don't wake up reliably).
    static const QHash<QString, int> laptop{{"screenOffBattery", 120}, {"screenOffAC", 600}, {"sleepBattery", 900}, {"sleepAC", 3600},
                                              {"batteryHz", 1}, {"batteryDim", 1}, {"batteryPlain", 1}};
    static const QHash<QString, int> desktop{{"screenOffBattery", 600}, {"screenOffAC", 600}, {"sleepBattery", 0}, {"sleepAC", 0}};
    return (m_hasBattery ? laptop : desktop).value(key);
}

void SessionSettings::setPower(const QString &key, int value)
{
    static const QStringList keys{"screenOffBattery", "screenOffAC", "sleepBattery", "sleepAC"};
    static const QStringList choices{"batteryHz", "batteryDim", "batteryPlain"};
    if (key == QLatin1String("powerButton")) { applyPowerButton(); return; }   // the helper changed it: look again
    if (choices.contains(key) && (value == 0 || value == 1)) {
        if (powerValue(key) == value) return;
        m_power.insert(key, value);
        save();
        emit powerChanged(key);
        return;
    }
    if (!keys.contains(key) || value < 0 || value > 24 * 3600) return;
    m_power.insert(key, value);
    save();
    applyIdle();
}

void SessionSettings::setBattery(bool present, bool onBattery)
{
    // On battery only when there is one. A desktop or a virtual machine has
    // none and is "not charging" every time it's asked, which used to count
    // as a change every 5 seconds: the idle option went to Wayfire again,
    // Wayfire reloaded its settings, and every screen went back to its own
    // resolution at 100%.
    const bool on = present && onBattery;
    if (present == m_hasBattery && on == m_onBattery) return;
    m_hasBattery = present;
    m_onBattery = on;
    applyIdle();
}

void SessionSettings::applyIdle()
{
    const int screenOff = powerValue(m_onBattery ? QStringLiteral("screenOffBattery") : QStringLiteral("screenOffAC"));
    applyOption(QStringLiteral("idle/dpms_timeout"), QString::number(screenOff > 0 ? screenOff : -1));
    const int sleep = powerValue(m_onBattery ? QStringLiteral("sleepBattery") : QStringLiteral("sleepAC"));
    if (sleep == m_sleepAfter && (sleep == 0 || (m_sleeper && m_sleeper->state() != QProcess::NotRunning))) return;
    m_sleepAfter = sleep;
    if (m_sleeper) {
        m_sleeper->disconnect(this);
        m_sleeper->kill();
        m_sleeper->waitForFinished(1000);
        m_sleeper->deleteLater();
        m_sleeper = nullptr;
    }
    if (sleep <= 0) return;
    m_sleeper = new QProcess(this);
    m_sleeper->setProcessChannelMode(QProcess::ForwardedChannels);
    m_sleeper->start(QStringLiteral("swayidle"), {QStringLiteral("-w"), QStringLiteral("timeout"), QString::number(sleep), QStringLiteral("systemctl suspend")});
}

void SessionSettings::applyPowerButton()
{
    const bool menu = powerButtonChoice() == QLatin1String("menu");
    if (menu && !m_powerKeyLock.isValid()) {
        // logind leaves the key to this session while the lock is held
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                                        QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Inhibit"));
        m << QStringLiteral("handle-power-key") << QStringLiteral("Zirah") << QStringLiteral("The power button shows the power menu") << QStringLiteral("block");
        const QDBusReply<QDBusUnixFileDescriptor> r = QDBusConnection::systemBus().call(m, QDBus::Block, 3000);
        if (r.isValid() && r.value().isValid()) m_powerKeyLock = r.value();
        else qWarning() << "zirah-shell: no power key lock:" << (r.isValid() ? QStringLiteral("no file descriptor") : r.error().message());
    } else if (!menu && m_powerKeyLock.isValid()) {
        m_powerKeyLock = QDBusUnixFileDescriptor();   // closes it: logind handles the key again
    }
    if (!m_ipc->connected()) return;
    if (menu && !m_powerId && !m_powerPending) {
        m_powerPending = true;
        const quint64 round = ++m_powerRound;
        m_ipc->call(QStringLiteral("command/register-binding"),
                    QJsonObject{{"binding", "KEY_POWER"}, {"command", "zirah-shell --power-menu"}, {"exec-always", false}},
                    [this, round](const QJsonObject &r) {
                        if (round != m_powerRound) return;   // a newer round's reply decides
                        m_powerPending = false;
                        const QJsonObject res = r.value(QLatin1String("result")).toObject();
                        if (!res.contains(QLatin1String("binding-id"))) { retryLater(); return; }
                        const qint64 bindingId = qint64(res.value(QLatin1String("binding-id")).toDouble());
                        // Turned off meanwhile, or already bound: don't keep a second one
                        if (powerButtonChoice() != QLatin1String("menu") || m_powerId) unregisterId(bindingId);
                        else m_powerId = bindingId;
                    });
    } else if (!menu) {
        ++m_powerRound;              // a registration on its way is dropped
        m_powerPending = false;
        unregisterId(m_powerId);
        m_powerId = 0;
    }
}
