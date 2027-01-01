#include "service.h"
#include "../common/buscaller.h"
#include "../common/protectedcaller.h"

#include "channel.h"
#include "googlecast.h"
#include "livestream.h"
#include "miracast/miracast.h"
#include "miracast/p2p.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#ifdef ZIRAH_HAVE_TRUST
#include "trust.hpp"
#endif

#include <fcntl.h>
#include <unistd.h>

namespace
{
const QString kErr = QStringLiteral("org.zirah.Cast.Error.");
// Control Panel: it may turn casting on or off (SetOn), beside the shell
[[maybe_unused]] const char *const kControlPanel = "/usr/bin/zirah-control-panel";
constexpr int kIdleMs = 90 * 1000;   // nothing to do for this long: quit (D-Bus starts it again)

// The caller's pid is still its own: the process the bus's pidfd refers to
// hasn't ended, so /proc/<pid> was the caller's (as the widget host checks
// Control Panel; none without the bus's pidfd)
[[maybe_unused]] bool stillThere(const zirah::BusCaller &c)
{
    if (!c.known() || c.fd() < 0) return false;
    QFile info(QStringLiteral("/proc/self/fdinfo/%1").arg(c.fd()));
    if (!info.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &line : info.readAll().split('\n'))   // (readAll: a /proc file says its size is 0)
        if (line.startsWith("Pid:")) return line.mid(4).trimmed().toLong() == long(c.pid);
    return false;
}

QString json(const QJsonValue &v)
{
    return QString::fromUtf8(v.isArray() ? QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact)
                                         : QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact));
}
}

CastService::CastService(QObject *parent)
    : QObject(parent)
    , m_discovery(new Discovery(this))
{
    // Control Panel › Casting's switch (off: nothing below looks or connects)
    m_on = config().value(QLatin1String("on")).toBool(true);
#ifdef ZIRAH_HAVE_TRUST
    // …which only Control Panel and the shell turn (callerMaySwitch): known
    // after an add-on joins too
    zirah_trust::remember_system_file(kControlPanel);
#endif
    connect(m_discovery, &Discovery::changed, this, [this] {
        // Each Google Cast device found gets the genuine-device check once
        if (m_on)
            for (const Screen &s : m_discovery->screens())
                if (s.kind == QLatin1String("googlecast") && !m_genuine.contains(s.id)) prove(s);
        changedSoon();
    });
    m_changed.setSingleShot(true);
    m_changed.setInterval(100);
    connect(&m_changed, &QTimer::timeout, this, &CastService::Changed);
    m_idle.setSingleShot(true);
    m_idle.setInterval(kIdleMs);
    connect(&m_idle, &QTimer::timeout, this, &CastService::idleCheck);
    m_idle.start();
    // Screens added by address earlier
    for (const QString &a : savedAddresses()) {
        const QHostAddress ip(a.section(QLatin1Char(':'), 0, 0));
        const quint16 port = quint16(a.section(QLatin1Char(':'), 1).toUInt());
        if (ip.isNull() || !port) continue;
        Screen s;
        s.id = QStringLiteral("googlecast:address-%1-%2").arg(ip.toString()).arg(port);
        s.kind = QStringLiteral("googlecast");
        s.name = port == 8009 ? ip.toString() : a;
        s.model = QStringLiteral("Google Cast");
        s.address = ip;
        s.port = port;
        m_discovery->addManual(s);
    }
}

bool CastService::registerOnBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(QStringLiteral("/org/zirah/Cast"), this, QDBusConnection::ExportScriptableContents)) return false;
    if (!bus.registerService(QStringLiteral("org.zirah.Cast"))) return false;
    // A caller that looked and went away (the shell restarted, an app quit)
    auto *watcher = new QDBusServiceWatcher(this);
    watcher->setConnection(bus);
    watcher->setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this, watcher](const QString &name) {
        watcher->removeWatchedService(name);
        if (m_lookers.remove(name)) updateLooking();
    });
    setProperty("watcher", QVariant::fromValue(static_cast<QObject *>(watcher)));
    return true;
}

void CastService::changedSoon()
{
    if (!m_changed.isActive()) m_changed.start();
}

void CastService::sendError(const QString &name, const QString &text)
{
    if (calledFromDBus()) sendErrorReply(kErr + name, text);
    else qWarning("cast: %s", qPrintable(text));
}

bool CastService::refusedOff()
{
    if (m_on) return false;
    sendError(QStringLiteral("Off"), QStringLiteral("Casting is off in Control Panel › Casting."));
    return true;
}

void CastService::SetOn(bool on)
{
    if (!callerMaySwitch()) return;
    if (on == m_on) return;
    m_on = on;
    QJsonObject o = config();
    o.insert(QStringLiteral("on"), on);
    saveConfig(o);
    qInfo("cast: casting turned %s", on ? "on" : "off");
    // Off: what's cast stops (each session closes its firewall door as it ends)
    if (!on) StopAll();
    else
        for (const Screen &s : m_discovery->screens())
            if (s.kind == QLatin1String("googlecast") && !m_genuine.contains(s.id)) prove(s);
    updateLooking();
    changedSoon();
}

void CastService::Look(bool on)
{
    const QString who = calledFromDBus() ? message().service() : QStringLiteral("local");
    if (on) {
        m_lookers.insert(who);
        if (calledFromDBus())
            if (auto *w = qobject_cast<QDBusServiceWatcher *>(property("watcher").value<QObject *>())) w->addWatchedService(who);
    } else {
        m_lookers.remove(who);
    }
    updateLooking();
}

P2P *CastService::p2p()
{
    if (!m_p2p) {
        m_p2p = new P2P(this);
        connect(m_p2p, &P2P::changed, this, &CastService::changedSoon);
    }
    return m_p2p;
}

bool CastService::miracastScreen(const QString &id, Screen *out)
{
    if (!id.startsWith(QLatin1String("miracast:"))) return false;
    const P2P::Peer *p = p2p()->peer(id.section(QLatin1Char(':'), 1));
    if (!p) return false;
    out->id = id;
    out->kind = QStringLiteral("miracast");
    out->name = p->name;
    out->model = QStringLiteral("Miracast");
    return true;
}

void CastService::updateLooking()
{
    // Keep looking while something is cast, so the TV's name and state stay
    // known; never while casting is off (those asking are kept for when it's on)
    m_discovery->setActive(m_on && (!m_lookers.isEmpty() || !m_sessions.isEmpty()));
    // Wi-Fi Direct: only while someone looks (it keeps the card busy)
    p2p()->setDiscovering(m_on && !m_lookers.isEmpty());
    m_idle.start();
    changedSoon();
}

void CastService::idleCheck()
{
    if (m_lookers.isEmpty() && m_sessions.isEmpty() && m_mira.isEmpty() && m_proving.isEmpty()) {
        qInfo("cast: nothing to do, quitting");
        QCoreApplication::quit();
        return;
    }
    m_idle.start();
}

void CastService::prove(const Screen &s)
{
    if (m_proving.contains(s.id)) return;
    m_proving.insert(s.id);
    // Connect, let it prove itself, hang up: nothing is launched on the TV
    auto *ch = new CastChannel(this);
    const QString id = s.id;
    auto done = [this, ch, id](const QString &verdict) {
        m_proving.remove(id);
        if (!verdict.isEmpty()) m_genuine.insert(id, verdict);
        ch->disconnect(this);
        ch->close();
        ch->deleteLater();
        changedSoon();
    };
    connect(ch, &CastChannel::opened, this, [ch, done] { done(ch->proof().genuine ? QStringLiteral("yes") : QStringLiteral("no")); });
    connect(ch, &CastChannel::closed, this, [done](const QString &) { done(QString()); });
    ch->open(s.address, s.port);
}

namespace
{
QString configPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/cast.json");
}
}

// cast.json: "addresses" (screens added by address), "on" (this switch);
// Control Panel › Casting also keeps "sound" and "pointer" there, what a cast
// from the shell's Cast panel starts with
QJsonObject CastService::config()
{
    QFile f(configPath());
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

void CastService::saveConfig(const QJsonObject &o)
{
    QDir().mkpath(QFileInfo(configPath()).path());
    QSaveFile f(configPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(o).toJson());
        f.commit();
    }
}

QStringList CastService::savedAddresses()
{
    QStringList out;
    for (const QJsonValue &v : config().value(QLatin1String("addresses")).toArray()) out << v.toString();
    return out;
}

QString CastService::AddScreen(const QString &address)
{
    if (refusedOff()) return {};
    const QString host = address.count(QLatin1Char(':')) == 1 ? address.section(QLatin1Char(':'), 0, 0) : address;
    const quint16 port = address.count(QLatin1Char(':')) == 1 ? quint16(address.section(QLatin1Char(':'), 1).toUInt()) : 8009;
    const QHostAddress ip(host);
    if (ip.isNull() || ip.protocol() != QAbstractSocket::IPv4Protocol || port == 0) {
        sendError(QStringLiteral("Refused"), QStringLiteral("That isn't an address like 192.168.1.20."));
        return {};
    }
    Screen s;
    s.id = QStringLiteral("googlecast:address-%1-%2").arg(ip.toString()).arg(port);
    s.kind = QStringLiteral("googlecast");
    s.name = port == 8009 ? ip.toString() : QStringLiteral("%1:%2").arg(ip.toString()).arg(port);
    s.model = QStringLiteral("Google Cast");
    s.address = ip;
    s.port = port;
    m_discovery->addManual(s);   // the check runs as for a screen found by itself
    // Kept for next time (~/.config/zirah/cast.json)
    QStringList saved = savedAddresses();
    const QString key = QStringLiteral("%1:%2").arg(ip.toString()).arg(port);
    if (!saved.contains(key)) {
        saved << key;
        QJsonObject o = config();
        o.insert(QStringLiteral("addresses"), QJsonArray::fromStringList(saved));
        saveConfig(o);
    }
    return s.id;
}

void CastService::ForgetScreen(const QString &id)
{
    // googlecast:address-192.168.1.20-8009
    static const QString prefix = QStringLiteral("googlecast:address-");
    if (!id.startsWith(prefix)) {
        sendError(QStringLiteral("Refused"), QStringLiteral("Only a screen added by its address can be forgotten."));
        return;
    }
    const QString rest = id.mid(prefix.size());
    const QString key = rest.section(QLatin1Char('-'), 0, -2) + QLatin1Char(':') + rest.section(QLatin1Char('-'), -1);
    QStringList saved = savedAddresses();
    if (saved.removeAll(key) > 0) {
        QJsonObject o = config();
        o.insert(QStringLiteral("addresses"), QJsonArray::fromStringList(saved));
        saveConfig(o);
    }
    m_genuine.remove(id);
    m_discovery->removeManual(id);
}

QString CastService::Screens()
{
    QJsonArray out;
    if (!m_on) return json(out);   // off: none is listed (apps show no TV)
    QSet<QString> casting;
    for (const auto &s : std::as_const(m_sessions))
        if (s) casting.insert(s->screen().id);
    for (const auto &s : std::as_const(m_mira))
        if (s) casting.insert(s->screen().id);
    // Displays found by Wi-Fi Direct
    for (const P2P::Peer &p : p2p()->displays())
        out.append(QJsonObject{{"id", QStringLiteral("miracast:") + p.path}, {"kind", "miracast"}, {"name", p.name},
                               {"model", p.subcategory.isEmpty() ? QStringLiteral("Miracast") : p.subcategory}, {"status", ""},
                               {"genuine", "n/a"}, {"video", true}, {"group", false}, {"address", p.ip},
                               {"casting", casting.contains(QStringLiteral("miracast:") + p.path)}, {"sound", p.audio},
                               {"contentProtection", p.contentProtection}});
    for (const Screen &s : m_discovery->screens()) {
        out.append(QJsonObject{{"id", s.id},
                               {"kind", s.kind},
                               {"name", s.name},
                               {"model", s.model},
                               {"status", s.status},
                               {"genuine", s.kind != QLatin1String("googlecast") ? QStringLiteral("n/a") : m_genuine.value(s.id, QStringLiteral("unknown"))},
                               {"video", s.video},
                               {"group", s.group},
                               {"address", s.address.toString()},
                               {"manual", s.id.startsWith(QLatin1String("googlecast:address-"))},
                               {"casting", casting.contains(s.id)}});
    }
    return json(out);
}

QString CastService::Status()
{
    QJsonArray sessions;
    for (const auto &s : std::as_const(m_sessions))
        if (s) sessions.append(s->status());
    for (const auto &s : std::as_const(m_mira))
        if (s) sessions.append(s->status());
    return json(QJsonObject{{"on", m_on}, {"looking", m_discovery->active()}, {"sessions", sessions}, {"wifiDirect", p2p()->available()}});
}

GoogleCastSession *CastService::session(const QString &id)
{
    GoogleCastSession *s = m_sessions.value(id);
    if (!s) sendError(QStringLiteral("NoSession"), QStringLiteral("There's no such cast."));
    return s;
}

GoogleCastSession *CastService::startGoogleCast(const Screen &s, bool trust, QString *error)
{
    if (s.kind != QLatin1String("googlecast")) {
        if (error) *error = QStringLiteral("%1 isn't a Google Cast device.").arg(s.name);
        return nullptr;
    }
    // One cast per TV: a new one replaces what this computer cast there before
    for (const auto &old : std::as_const(m_sessions))
        if (old && old->screen().id == s.id) old->stop();
    const QString id = QStringLiteral("c%1").arg(m_next++);
    auto *session = new GoogleCastSession(s, id, this);
    m_sessions.insert(id, session);
    connect(session, &GoogleCastSession::changed, this, &CastService::changedSoon);
    connect(session, &GoogleCastSession::ended, this, [this, id, session](const QString &why) {
        if (!session->proof().isEmpty()) m_genuine.insert(session->screen().id, session->proof());
        if (!why.isEmpty()) qInfo("cast: %s ended: %s", qPrintable(id), qPrintable(why));
        // Keep its last state a moment so callers can read why it ended
        QTimer::singleShot(4000, this, [this, id] {
            if (auto s = m_sessions.take(id)) s->deleteLater();
            updateLooking();
        });
        changedSoon();
    });
    session->start(trust);
    updateLooking();
    return session;
}

GoogleCastSession *CastService::open(const QString &screenId, const QVariantMap &options)
{
    if (refusedOff()) return nullptr;
    const Screen *s = m_discovery->screen(screenId);
    if (!s) {
        sendError(QStringLiteral("NoScreen"), QStringLiteral("That screen isn't here any more."));
        return nullptr;
    }
    const bool trust = options.value(QStringLiteral("trust")).toBool();
    if (!trust && m_genuine.value(s->id) == QLatin1String("no")) {
        sendError(QStringLiteral("NotProven"), QStringLiteral("%1 couldn't prove it's a genuine Google Cast device.").arg(s->name));
        return nullptr;
    }
    QString error;
    GoogleCastSession *session = startGoogleCast(*s, trust, &error);
    if (!session) sendError(QStringLiteral("Refused"), error);
    return session;
}

QString CastService::CastFile(const QString &screen, const QString &path, const QVariantMap &options)
{
    const QFileInfo fi(path);
    if (!fi.isAbsolute() || !fi.isFile() || !fi.isReadable()) {
        sendError(QStringLiteral("Refused"), QStringLiteral("Can't read %1.").arg(path));
        return {};
    }
    GoogleCastSession *s = open(screen, options);
    if (!s) return {};
    s->playFile(fi.absoluteFilePath(), options.value(QStringLiteral("position")).toDouble(), options.value(QStringLiteral("subtitle")).toString(),
                options.value(QStringLiteral("audio"), -1).toInt(), options.value(QStringLiteral("autoplay"), true).toBool());
    return s->id();
}

QString CastService::CastPhotos(const QString &screen, const QStringList &paths, int index, const QVariantMap &options)
{
    QStringList ok;
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        if (fi.isAbsolute() && fi.isFile() && fi.isReadable()) ok.append(fi.absoluteFilePath());
    }
    if (ok.isEmpty()) {
        sendError(QStringLiteral("Refused"), QStringLiteral("None of the pictures can be read."));
        return {};
    }
    GoogleCastSession *s = open(screen, options);
    if (!s) return {};
    s->showPhotos(ok, qBound(0, index, int(ok.size()) - 1), options.value(QStringLiteral("slideshow")).toInt());
    return s->id();
}

void CastService::ShowPhoto(const QString &id, int index)
{
    if (auto *s = session(id)) s->showPhoto(index);
}

bool CastService::callerIsShell() const
{
    if (!calledFromDBus()) return true;
    if (qEnvironmentVariableIntValue("ZIRAH_CAST_DEV") == 1) return true;   // development, not set in the image
#ifdef ZIRAH_HAVE_TRUST
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    const QDBusReply<QString> owner = bus->serviceOwner(QStringLiteral("org.zirah.Shell"));
    if (!owner.isValid() || owner.value() != message().service()) return false;
    // The kernel-protected shell (src/capture/capture.h): not dumpable, so
    // known by the group it keeps, never by its file
    return zirah::callerIsProtected(connection(), message(), zirah_trust::protected_program::shell);
#else
    return false;
#endif
}

bool CastService::callerMaySwitch()
{
    if (!calledFromDBus()) return true;
    // One answer from the bus for every check: a caller it can't name is nobody
    const zirah::BusCaller caller = connection().interface() ? zirah::busCaller(connection(), message()) : zirah::BusCaller();
    if (caller.known()) {
#ifdef ZIRAH_HAVE_TRUST
        // The shell can't be looked at (not dumpable): the group it keeps says it
        if (zirah::callerIsProtected(connection(), message(), zirah_trust::protected_program::shell)) return true;
        if (stillThere(caller) && zirah_trust::runs(pid_t(caller.pid), kControlPanel)) {
            const std::string why = zirah_trust::distrust(pid_t(caller.pid), kControlPanel);
            if (why.empty() && stillThere(caller)) return true;   // (still that very process after /proc was read)
            if (!why.empty()) qWarning("cast: not trusting %s (pid %u): it %s", kControlPanel, caller.pid, why.c_str());
        }
#endif
    }
    qWarning("cast: SetOn refused: not Control Panel or the desktop (%s)", qPrintable(message().service()));
    sendError(QStringLiteral("Refused"), QStringLiteral("Only Control Panel › Casting turns casting on or off."));
    return false;
}

QString CastService::CastStream(const QString &screen, const QDBusUnixFileDescriptor &fd, const QString &what, const QString &title,
                                const QVariantMap &options)
{
    if (!callerIsShell()) {
        sendError(QStringLiteral("Refused"), QStringLiteral("Only the desktop casts the screen; apps ask through the screen-sharing portal."));
        return {};
    }
    if (!fd.isValid() || (what != QLatin1String("screen") && what != QLatin1String("window"))) {
        sendError(QStringLiteral("Refused"), QStringLiteral("Nothing to cast."));
        return {};
    }
    GoogleCastSession *s = open(screen, options);
    if (!s) return {};
    const int own = fcntl(fd.fileDescriptor(), F_DUPFD_CLOEXEC, 3);
    s->playLive(new LiveStream(own), what, title);
    return s->id();
}

QString CastService::CastMiracast(const QString &screenId, const QString &what, const QString &title, const QVariantMap &options)
{
    if (!callerIsShell()) {
        sendError(QStringLiteral("Refused"), QStringLiteral("Only the desktop casts the screen."));
        return {};
    }
    if (refusedOff()) return {};
    Screen s;
    if (!miracastScreen(screenId, &s)) {
        const Screen *found = m_discovery->screen(screenId);
        if (!found || found->kind != QLatin1String("mice")) {
            sendError(QStringLiteral("NoScreen"), QStringLiteral("That display isn't here any more."));
            return {};
        }
        s = *found;
    }
    for (const auto &old : std::as_const(m_mira))
        if (old && old->screen().id == s.id) old->stop();
    const QString id = QStringLiteral("m%1").arg(m_next++);
    auto *session = new MiracastSession(s, id, p2p(), what, title, this);
    m_mira.insert(id, session);
    connect(session, &MiracastSession::changed, this, &CastService::changedSoon);
    connect(session, &MiracastSession::ended, this, [this, id](const QString &why) {
        if (!why.isEmpty()) qInfo("cast: %s ended: %s", qPrintable(id), qPrintable(why));
        QTimer::singleShot(4000, this, [this, id] {
            if (auto s = m_mira.take(id)) s->deleteLater();
            updateLooking();
        });
        changedSoon();
    });
    session->start(options.value(QStringLiteral("pin")).toString());
    updateLooking();
    return id;
}

void CastService::GivePicture(const QString &id, const QDBusUnixFileDescriptor &fd)
{
    if (!callerIsShell()) {
        sendError(QStringLiteral("Refused"), QStringLiteral("Only the desktop casts the screen."));
        return;
    }
    MiracastSession *s = m_mira.value(id);
    if (!s || !fd.isValid()) {
        sendError(QStringLiteral("NoSession"), QStringLiteral("There's no such cast."));
        return;
    }
    s->givePicture(fcntl(fd.fileDescriptor(), F_DUPFD_CLOEXEC, 3));
}

void CastService::SetPin(const QString &id, const QString &pin)
{
    if (MiracastSession *s = m_mira.value(id)) s->setPin(pin);
}

void CastService::Play(const QString &id)
{
    if (auto *s = session(id)) s->play();
}

void CastService::Pause(const QString &id)
{
    if (auto *s = session(id)) s->pause();
}

void CastService::Seek(const QString &id, double seconds)
{
    if (auto *s = session(id)) s->seek(seconds);
}

void CastService::SetVolume(const QString &id, double level)
{
    if (auto *s = session(id)) s->setVolume(level);
}

void CastService::SetMuted(const QString &id, bool muted)
{
    if (auto *s = session(id)) s->setMuted(muted);
}

void CastService::SetSubtitle(const QString &id, const QString &subtitle)
{
    if (auto *s = session(id)) s->setSubtitle(subtitle);
}

void CastService::Stop(const QString &id)
{
    if (MiracastSession *m = m_mira.value(id)) {
        m->stop(QStringLiteral("Stopped."));
        return;
    }
    if (auto *s = session(id)) s->stop(QStringLiteral("Stopped."));
}

void CastService::StopAll()
{
    for (const auto &s : std::as_const(m_sessions))
        if (s) s->stop(QStringLiteral("Stopped."));
    for (const auto &s : std::as_const(m_mira))
        if (s) s->stop(QStringLiteral("Stopped."));
}
