// SPDX-License-Identifier: GPL-3.0-or-later
#include "gamemode.h"

#include "lockscreen.h"
#include "notifications.h"
#include "onbattery.h"
#include "polkitagent.h"
#include "security.h"
#include "shell.h"
#include "wayfire.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QQmlEngine>

#include <poll.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace
{
GameMode *s_instance = nullptr;
const QString kService = QStringLiteral("org.zirah.Games");
const QString kPath = QStringLiteral("/org/zirah/Games");
const QString kIface = QStringLiteral("org.zirah.Games1");
const char kProgram[] = "/usr/libexec/zirah/zirah-games";
const char kGameFile[] = "/run/zirah/game-playing";

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }
} // namespace

GameMode::GameMode(QObject *parent) : QObject(parent)
{
    s_instance = this;
    m_tick.setInterval(60 * 1000);
    connect(&m_tick, &QTimer::timeout, this, &GameMode::tick);
    if (!qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE")) return;   // (pictures of the shell: nothing plays)
    // After the desktop is up; asking starts the service (D-Bus activation)
    QTimer::singleShot(5000, this, &GameMode::start);
}

GameMode *GameMode::instance() { return s_instance; }

GameMode *GameMode::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new GameMode(nullptr);
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

bool GameMode::lowPad() const
{
    for (const QVariant &v : m_pads) {
        const QVariantMap p = v.toMap();
        const int b = p.value(QStringLiteral("battery")).toInt();
        if (b >= 0 && b <= 15 && p.value(QStringLiteral("charge")).toString() != QLatin1String("charging")) return true;
    }
    return false;
}

void GameMode::openGames(const QString &)
{
    if (ShellController *c = ShellController::instance()) c->openSettingsPage(QStringLiteral("games"));
}

void GameMode::start()
{
    // A game mode left on by a shell that stopped (it was ours): off, until the service says
    if (QFileInfo::exists(QString::fromLatin1(kGameFile))) {
        QFile f(QString::fromLatin1(kGameFile));
        if (f.open(QIODevice::ReadOnly) && f.read(256).contains("uid=" + QByteArray::number(::getuid()) + '\n'))
            powerHelper({QStringLiteral("game"), QStringLiteral("off")});
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(kService, kPath, kIface, QStringLiteral("Changed"), this, SLOT(onChanged(QString, QDBusMessage)));
    auto *w = new QDBusServiceWatcher(kService, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(w, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &now) {
        m_owner.clear();
        if (now.isEmpty()) {   // it stopped: game mode ends with it
            apply({});
            QTimer::singleShot(3000, this, &GameMode::ask);   // (systemd starts it again)
            return;
        }
        ask();
    });
    connect(NotificationServer::instance(), &NotificationServer::actionInvoked, this, [this](uint id, const QString &) {
        if (id != 0 && id == m_warnNote) openGames(QStringLiteral("play"));
    });
    // Made-up keyboards and mice (Steam's controller as a mouse) stay out of
    // password cards and security questions (G5; the lock screen: always)
    if (AdminAgent *a = AdminAgent::instance()) connect(a, &AdminAgent::requestChanged, this, &GameMode::guard);
    if (SecurityAgent *s = SecurityAgent::instance()) connect(s, &SecurityAgent::questionsChanged, this, &GameMode::guard);
    guard();
    ask();
}

void GameMode::guard()
{
    const AdminAgent *a = AdminAgent::instance();
    const SecurityAgent *s = SecurityAgent::instance();
    const bool on = (a && !a->request().isEmpty()) || (s && !s->questions().isEmpty());
    if (on == m_guard && m_guardSent) return;
    ShellController *c = ShellController::instance();
    if (!c || !c->ipc()) return;
    m_guard = on;
    m_guardSent = true;
    c->ipc()->call(QStringLiteral("wayfire/set-config-options"), {{QStringLiteral("zirah-input/guard_made"), on}});
}

// The service is zirah-games, run by this person: its process's program,
// checked through a pidfd so a pid used again meanwhile doesn't pass
bool GameMode::verify()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString owner = bus.interface() ? bus.interface()->serviceOwner(kService).value() : QString();
    if (owner.isEmpty()) return false;
    if (owner == m_owner) return true;
    QDBusMessage ask = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                      QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetConnectionCredentials"));
    ask << owner;
    const QDBusMessage reply = bus.call(ask, QDBus::Block, 2000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return false;
    const QVariantMap creds = qdbus_cast<QVariantMap>(reply.arguments().constFirst());
    bool okUid = false, okPid = false;
    const uint uid = creds.value(QStringLiteral("UnixUserID")).toUInt(&okUid);
    const uint pid = creds.value(QStringLiteral("ProcessID")).toUInt(&okPid);
    if (!okUid || !okPid || pid == 0 || uid != ::getuid()) return false;
    int pidfd = -1;
    bool own = false;
    const QDBusUnixFileDescriptor busFd = qdbus_cast<QDBusUnixFileDescriptor>(creds.value(QStringLiteral("ProcessFD")));
    if (busFd.isValid()) pidfd = busFd.fileDescriptor();
    else { pidfd = int(::syscall(SYS_pidfd_open, pid_t(pid), 0)); own = true; }
    if (pidfd < 0) return false;
    const QString exe = QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(pid));
    pollfd p{pidfd, POLLIN, 0};
    const bool alive = ::poll(&p, 1, 0) == 0;
    if (own) ::close(pidfd);
    if (!alive || exe != QLatin1String(kProgram)) {
        qWarning("zirah-shell: org.zirah.Games isn't Zirah's game service (%s); not listening to it", qPrintable(exe));
        return false;
    }
    m_owner = owner;
    return true;
}

void GameMode::ask()
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("State"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 8000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        if (r.isError() || !verify()) return;
        apply(QJsonDocument::fromJson(r.value().toUtf8()).object());
    });
}

void GameMode::onChanged(const QString &state, const QDBusMessage &message)
{
    if (!verify() || message.service() != m_owner) return;
    apply(QJsonDocument::fromJson(state.toUtf8()).object());
}

void GameMode::apply(const QJsonObject &state)
{
    QVariantList pads;
    for (const QJsonValue &v : state.value(QLatin1String("pads")).toArray())
        if (!v.toObject().value(QLatin1String("made")).toBool()) pads << v.toObject().toVariantMap();
    m_settings = state.value(QLatin1String("settings")).toObject();
    m_padIdleMs = state.value(QLatin1String("padIdleMs")).toInteger(-1);
    m_padIdleAt = nowMs();
    const QJsonObject game = state.value(QLatin1String("game")).toObject();
    const bool playing = state.value(QLatin1String("playing")).toBool();
    const QString name = game.value(QLatin1String("name")).toString();
    const bool moved = pads != m_pads || playing != m_playing || name != m_game;
    m_pads = pads;
    m_game = name == QLatin1String("?") ? QString() : name;
    if (playing != m_playing || (playing && game.value(QLatin1String("key")).toString() != m_gameKey)) setPlaying(playing, state);
    if (moved) emit changed();
}

void GameMode::setPlaying(bool on, const QJsonObject &state)
{
    const QJsonObject game = state.value(QLatin1String("game")).toObject();
    m_playing = on;
    m_gameKey = on ? game.value(QLatin1String("key")).toString() : QString();
    NotificationServer *n = NotificationServer::instance();
    if (n) n->setGameQuiet(on && m_settings.value(QLatin1String("quiet")).toBool(true));
    // Full speed (Balanced on battery); updates and backups after it
    if (on != m_powerOn) {
        if (on) powerHelper(m_settings.value(QLatin1String("waitUpdates")).toBool(true) ? QStringList{QStringLiteral("game"), QStringLiteral("on"), QStringLiteral("wait")}
                                                                                        : QStringList{QStringLiteral("game"), QStringLiteral("on")});
        else powerHelper({QStringLiteral("game"), QStringLiteral("off")});
        m_powerOn = on;
    }
    hold(on);
    if (on) m_tick.start();
    else m_tick.stop();
    if (on) warnCantPlay(game);
}

// The screen stays on while a controller plays (the Inhibit portal's
// "idle": Zirah's backend holds a Wayland idle inhibitor and logind's lock)
void GameMode::hold(bool on)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!on) {
        if (!m_inhibit.isEmpty())
            bus.asyncCall(QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), m_inhibit,
                                                         QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Close")));
        m_inhibit.clear();
        return;
    }
    if (!m_inhibit.isEmpty()) return;
    m_inhibit = QStringLiteral("…");   // (asked; not again meanwhile)
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                    QStringLiteral("org.freedesktop.portal.Inhibit"), QStringLiteral("Inhibit"));
    m << QString() << uint(8) << QVariantMap{{QStringLiteral("reason"), tr("A game is playing")}};
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(m, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusPendingReply<QDBusObjectPath> r = *w;
        const QString path = r.isError() ? QString() : r.value().path();
        if (r.isError()) qWarning("zirah-shell: game mode can't keep the screen on: %s", qPrintable(r.error().message()));
        if (!m_playing || zirahLockScreenUp()) {   // (over meanwhile)
            if (!path.isEmpty())
                QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), path,
                                                                                       QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Close")));
            m_inhibit.clear();
            return;
        }
        m_inhibit = path;
    });
}

// Once a minute while a game plays: nobody touched a controller, the
// keyboard, the mouse or the touchpad for the minutes set: lock (G7)
void GameMode::tick()
{
    if (!m_playing) return;
    if (zirahLockScreenUp()) { hold(false); return; }   // (the lock screen's own rest takes the screen off)
    hold(true);
    ask();   // (the controllers' newest word, for the next minute)
    ShellController *c = ShellController::instance();
    if (!c || !c->ipc()) return;
    const qint64 limit = qint64(qBound(15, m_settings.value(QLatin1String("lockMinutes")).toInt(30), 60)) * 60 * 1000;
    c->ipc()->call(QStringLiteral("zirah-input/idle"), {}, [this, limit](const QJsonObject &r) {
        if (!m_playing || zirahLockScreenUp()) return;
        const QJsonValue v = r.contains(QLatin1String("idle_ms")) ? r.value(QLatin1String("idle_ms")) : r.value(QLatin1String("result")).toObject().value(QLatin1String("idle_ms"));
        if (!v.isDouble()) return;   // (no input plugin: Wayfire's own idle rules)
        const qint64 hands = qint64(v.toDouble());
        const qint64 pads = m_padIdleMs < 0 ? limit : m_padIdleMs + (nowMs() - m_padIdleAt);
        if (hands < limit || pads < limit) return;
        qInfo("zirah-shell: a game played untouched for %lld minutes: locking", static_cast<long long>(limit / 60000));
        hold(false);
        if (ShellController *s = ShellController::instance()) s->lock();
    });
}

// "Will it play?" as it starts (G9): only when it won't, or may not, online
void GameMode::warnCantPlay(const QJsonObject &game)
{
    if (!game.value(QLatin1String("warn")).toBool()) return;
    const QString key = game.value(QLatin1String("key")).toString();
    if (key.isEmpty() || key == m_warned) return;
    m_warned = key;
    const QJsonObject v = game.value(QLatin1String("verdict")).toObject();
    const QString name = m_game.isEmpty() ? tr("This game") : m_game;
    const QString verdict = v.value(QLatin1String("verdict")).toString();
    QStringList cheats;
    for (const QJsonValue &a : v.value(QLatin1String("anticheats")).toArray()) cheats << a.toString();
    QString summary, body;
    if (verdict == QLatin1String("refused")) {
        summary = tr("%1’s makers keep Linux out of its online games").arg(name);
        body = tr("Its anti-cheat refuses Linux on purpose, so online play won’t work here. Playing alone may still work.");
    } else if (verdict == QLatin1String("notyet")) {
        summary = tr("%1 may not play online on Linux yet").arg(name);
        body = tr("Its makers say Linux is coming, but it isn’t there yet. Playing alone may work.");
    } else {
        summary = tr("%1 won’t play online on Linux").arg(name);
        body = cheats.isEmpty() ? tr("Its anti-cheat doesn’t let Linux in. Playing alone may still work.")
                                : tr("Its anti-cheat (%1) doesn’t let Linux in. Playing alone may still work.").arg(cheats.join(QStringLiteral(", ")));
    }
    body += u' ' + tr("From AreWeAntiCheatYet’s list.");
    NotificationServer *n = NotificationServer::instance();
    if (!n) return;
    // (urgent: it shows though game mode keeps the others for later)
    m_warnNote = n->notify(tr("Games"), m_warnNote, QStringLiteral("org.zirah.ControlPanel"), summary, body,
                           {QStringLiteral("default"), tr("Will it play?")},
                           {{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.ControlPanel")}, {QStringLiteral("urgency"), 2},
                            {QStringLiteral("category"), QStringLiteral("x-zirah.game")}}, 12000);
}
