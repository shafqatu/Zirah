#include "remotedesktop.h"
#include "notifications.h"
#include "remoteclip.h"
#include "remotecover.h"
#include "remotedesk.h"
#include "remotefiles.h"
#include "remoteparts.h"
#include "remoteprint.h"
#include "remoterelay.h"
#include "remotesound.h"
#include "remotetries.h"
#include "security.h"
#include "shell.h"
#include "wayfireini.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QQmlEngine>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QSysInfo>
#include <QPointer>
#include <QTimer>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <utility>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>

namespace {
RemoteDesktop *s_instance = nullptr;
constexpr quint16 kPort = 4741;                // UDP, and TCP for networks without UDP (src/remote/line/src/lib.rs PORT, tcp.rs)
constexpr int kAskSeconds = 30;               // the Pair question
constexpr int kServiceAwayMs = 30 * 1000;   // the security service not answering: the door as it was, this long
constexpr int kTriesEach = 3;                 // wrong passwords in one connection (from one app, place or the relay: remotetries.h)
constexpr int kMostWaiting = 3, kMostLive = 4;
// Long days (CONTRACT.md): a limit made shorter during a session leaves it this long
constexpr int kEndsGrace = 5 * 60;
const QString kSeal = QStringLiteral("/usr/libexec/zirah-seal");
const QString kSystemdRun = QStringLiteral("/usr/bin/systemd-run");
const QString kScreen = QStringLiteral("/usr/libexec/zirah-remote-desktop");
const QString kCheck = QStringLiteral("/usr/libexec/zirah/zirah-remote-desktop-check");
const QString kService = QStringLiteral("org.zirah.Security");
const QString kPath = QStringLiteral("/org/zirah/Security");
const QString kInterface = QStringLiteral("org.zirah.Security1");

qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

QDBusMessage security(const QString &name) { return QDBusMessage::createMethodCall(kService, kPath, kInterface, name); }

QString plainName(QString s)
{
    // The app's own name for itself: shown, so letters and digits only
    static const QRegularExpression other(QStringLiteral("[^\\p{L}\\p{N} ._'’()-]"));
    s.remove(other);
    return s.left(40).trimmed();
}

QString systemName(const QString &s)
{
    // What the app says it runs on (CONTRACT.md: macos, windows or linux), in words
    if (s == QLatin1String("macos")) return QStringLiteral("Mac");
    if (s == QLatin1String("windows")) return QStringLiteral("Windows PC");
    if (s == QLatin1String("linux")) return QStringLiteral("Linux");
    return plainName(s);
}

QString firstOf(const QString &list) { return list.section(u',', 0, 0).trimmed(); }

// An app's own name (or system) in the log, and so in the company's: in
// quotes, so words it chose for itself can't pass for the log's own
// (plainName keeps no quotes)
QString quoted(const QString &s) { return u'“' + s + u'”'; }
template<class C> QString whoOf(const C &c) { return c.name.isEmpty() ? c.address : quoted(c.name); }
QString systemSaid(const QString &shown)
{
    return shown == QLatin1String("Mac") || shown == QLatin1String("Windows PC") || shown == QLatin1String("Linux") ? shown : quoted(shown);
}

// What the person chose in Control Panel › Keyboard (src/controlpanel/inputsettings.cpp)
QString inputOption(const QString &key)
{
    QFile f(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/session.json"));
    const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("options")).toObject()
                                                      : QJsonObject();
    return o.contains(key) ? o.value(key).toString() : WayfireIni::shipped(key);
}

// The line's short id for an app's key (src/remote/line/src/keys.rs key_id)
QString keyIdOf(const QString &ed25519Hex)
{
    return QString::fromLatin1(QCryptographicHash::hash(QByteArray::fromHex(ed25519Hex.toLatin1()), QCryptographicHash::Sha256).left(8).toHex());
}

// Two secrets the same, in a time that doesn't say how much of them is
bool sameBytes(const QByteArray &a, const QByteArray &b)
{
    if (a.size() != b.size() || a.isEmpty()) return false;
    unsigned char d = 0;
    for (qsizetype i = 0; i < a.size(); ++i) d |= static_cast<unsigned char>(a[i] ^ b[i]);
    return d == 0;
}

// The screen's program, once its line here is closed: it ends by itself; else in two seconds
void letScreenGo(QProcess *screen, QObject *us)
{
    screen->disconnect(us);
    if (screen->state() != QProcess::NotRunning) {
        QTimer::singleShot(2000, screen, [screen] { screen->kill(); });
        QObject::connect(screen, &QProcess::finished, screen, &QObject::deleteLater);
    } else {
        screen->deleteLater();
    }
}

// "1 hour", "10 minutes": how long a dropped session is kept, for Security Center
QString keptFor(int seconds)
{
    if (seconds % 3600 == 0) return seconds == 3600 ? QStringLiteral("an hour") : QStringLiteral("%1 hours").arg(seconds / 3600);
    return QStringLiteral("%1 minutes").arg(seconds / 60);
}

// A session's length, for the log: "8 hours 27 minutes", "45 minutes"
QString lasted(qint64 seconds)
{
    const qint64 h = seconds / 3600, m = seconds % 3600 / 60;
    const QString hours = h == 1 ? QStringLiteral("an hour") : QStringLiteral("%1 hours").arg(h);
    if (!h) return m == 1 ? QStringLiteral("a minute") : QStringLiteral("%1 minutes").arg(m);
    return m ? QStringLiteral("%1 %2 %3").arg(h == 1 ? QStringLiteral("1 hour") : hours, QString::number(m), m == 1 ? QStringLiteral("minute") : QStringLiteral("minutes")) : hours;
}

// One packet, with a file descriptor riding along when there is one
bool sendPacket(int sock, const QByteArray &packet, int fd)
{
    iovec io{const_cast<char *>(packet.constData()), size_t(packet.size())};
    msghdr msg{};
    msg.msg_iov = &io;
    msg.msg_iovlen = 1;
    alignas(cmsghdr) char space[CMSG_SPACE(sizeof(int))] = {};
    if (fd >= 0) {
        msg.msg_control = space;
        msg.msg_controllen = sizeof space;
        cmsghdr *c = CMSG_FIRSTHDR(&msg);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(c), &fd, sizeof(int));
    }
    return ::sendmsg(sock, &msg, MSG_NOSIGNAL | MSG_DONTWAIT) == packet.size();
}

QString refusedWords(const QString &why)
{
    if (why == QLatin1String("key-changed")) return QStringLiteral("an app came with a paired app's name but another key: someone may be pretending to be it");
    if (why == QLatin1String("wrong-numbers")) return QStringLiteral("an app typed the six numbers wrong");
    if (why == QLatin1String("bad-proof")) return QStringLiteral("an app's post-quantum proof was wrong");
    if (why == QLatin1String("no-hybrid")) return QStringLiteral("an app offered no post-quantum key exchange, so it wasn't let in");
    if (why == QLatin1String("knock")) return QStringLiteral("a paired app knocked with a knock that isn't its own (the old way, or another pairing's), so it wasn't let in; if it lost its knock secret, forget it on this Zirah first, then pair it again");
    return {};
}
}   // namespace

static void killScope(const QString &unit);

RemoteDesktop::RemoteDesktop(QObject *parent) : QObject(parent), m_cover(new RemoteCover(this))
{
    s_instance = this;
    // The covered screen: its lines in Security Center's log; the password typed on it ends every connection it covers
    m_cover->log = [this](const QString &text) { log(text); };
    connect(m_cover, &RemoteCover::cameBack, this, [this] {
        // (by their ids: one kept for its app to come back ends at once, and goes)
        for (const QString &id : m_conns.keys()) {
            auto it = m_conns.find(id);
            if (it == m_conns.end() || !m_cover->isCovered(id)) continue;
            // The line tells the app why first; then the screen's program goes, its
            // keys and pointer with it, before the desktop is back here (300 ms)
            const QPointer<QProcess> screen = it->screen;
            end(id, QStringLiteral("back"));
            QTimer::singleShot(100, this, [screen] { if (screen) screen->kill(); });
        }
        stopAll();
    });
    // The cover went without the shell's word (behind the lock: it locked by
    // itself, or the compositor's connection broke): theirs end, as relocked
    connect(m_cover, &RemoteCover::lost, this, [this](const QStringList &ids) {
        for (const QString &id : ids) {
            auto it = m_conns.find(id);
            if (it == m_conns.end()) continue;
            const QPointer<QProcess> screen = it->screen;
            end(id, QStringLiteral("relocked"));
            if (screen) screen->kill();   // (its keys and pointer: gone at once)
        }
    });
    // A screen plugged in while covered has a twin of its own (src/capture/cover.cpp):
    // each covered screen's program is named the twins again, so the app hears of it
    // (SCREENS) as it does uncovered. Never none (that would be this computer's own)
    connect(m_cover, &RemoteCover::changed, this, [this] {
        for (auto it = m_conns.begin(); it != m_conns.end(); ++it) {
            if (it->control < 0 || !it->screen || it->state == State::Ending || it->twins.isEmpty()) continue;
            const QStringList twins = m_cover->screensFor(it.key());
            if (twins.isEmpty() || twins == it->twins) continue;
            it->twins = twins;
            const QByteArray said = "screens " + QJsonDocument(QJsonObject{{"screens", QJsonArray::fromStringList(twins)}}).toJson(QJsonDocument::Compact);
            ::send(it->control, said.constData(), size_t(said.size()), MSG_NOSIGNAL | MSG_DONTWAIT);
        }
    });
    // Esc on the cover: those away (W3, "Coming back for …"), as their Stop in the top bar
    connect(m_cover, &RemoteCover::endAway, this, [this] {
        for (const QVariant &v : sessions())
            if (const QVariantMap m = v.toMap(); m.value(QStringLiteral("away")).toBool()) stop(m.value(QStringLiteral("id")).toString());
    });
    // The security service keeps what Control Panel shows (the key's print, who is
    // in) only in memory: when it starts again (an update, a crash), it's told again
    auto *w = new QDBusServiceWatcher(kService, QDBusConnection::systemBus(),
                                      QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration, this);
    connect(w, &QDBusServiceWatcher::serviceRegistered, this, [this] {
        // (while it's turned on: the door's state, a stop included; the
        // service being away is over)
        if (m_trouble == QLatin1String("service-away")) m_trouble.clear();
        if (m_on || m_wanted) tellSecurity();
        // Back: what it says now (on, off, the apps), asked at once rather than
        // waited for, so the door doesn't shut while it's there again
        if (m_serviceAway) m_serviceAway->stop();
        auto *r = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(security(QStringLiteral("Remote"))), this);
        connect(r, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *r) {
            r->deleteLater();
            const QDBusMessage m = r->reply();
            QVariantMap remote;
            if (m.type() == QDBusMessage::ReplyMessage && !m.arguments().isEmpty())
                remote = QJsonDocument::fromJson(m.arguments().constFirst().toString().toUtf8()).toVariant().toMap();
            apply(remote);
            // (a line through the relay stopped while it was gone starts again
            // now, held again, as any line starts)
            if (m_wanted && !m_line && !m_restarting) fetchDoor(true);
        });
    });
    // Gone from the bus (stopped, crashed, starting again): the door as it
    // was, for a while, but no line. The line is held in the firewall by the
    // security service's own table, which has no owner while the service is
    // gone (root could change it or take it away then, a load of the
    // firewall included: CONTRACT.md "Held in the firewall"), so every line
    // stops now, direct or through a relay, all of its scope: the sessions
    // whose apps can come back are kept for them (lineAwayForService), and
    // a line starts again, held, once the service is back. Remote access
    // says why meanwhile (trouble "service-away")
    connect(w, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        if (m_line) {
            qWarning("zirah-shell: remote desktop: the security service stopped: Zirah Remote's line stops until it's back");
            lineAwayForService();
        }
        if (m_wanted) setTrouble(QStringLiteral("service-away"));
        serviceAway();
    });
    // The other computer's microphone, on or off here: the top bar shows it
    connect(RemoteSound::instance(), &RemoteSound::changed, this, &RemoteDesktop::changed);
    // (its microphone here turned on or off: a line each time)
    connect(RemoteSound::instance(), &RemoteSound::changed, this, [this] {
        for (auto c = m_conns.begin(); c != m_conns.end(); ++c) {
            const bool on = RemoteSound::instance()->micOn(c.key());
            if (on == c->micWas) continue;
            c->micWas = on;
            const QString who = whoOf(*c);
            log(on ? QStringLiteral("%1's microphone is on here").arg(who) : QStringLiteral("%1's microphone is off").arg(who), QStringLiteral("mic"));
        }
    });
    // (Files asks it which computers files may be sent to: there from the start)
    RemotePrint::instance();
    // What went across, for the company's log (kind and size, never what it was)
    connect(RemoteClip::instance(), &RemoteClip::carried, this, [this](const QString &id, bool toHere, bool picture, qint64 bytes) {
        auto c = m_conns.find(id);
        if (c == m_conns.end()) return;
        int &count = picture ? (toHere ? c->picturesIn : c->picturesOut) : (toHere ? c->copiesIn : c->copiesOut);
        qint64 &sum = picture ? (toHere ? c->pictureBytesIn : c->pictureBytesOut) : (toHere ? c->copyBytesIn : c->copyBytesOut);
        ++count;
        sum += bytes;
        // (the company's log hears of them as they go, not only at the end)
        if (!m_copyCount) {
            m_copyCount = new QTimer(this);
            m_copyCount->setInterval(5 * 60 * 1000);
            m_copyCount->setTimerType(Qt::VeryCoarseTimer);
            connect(m_copyCount, &QTimer::timeout, this, &RemoteDesktop::countCopies);
        }
        if (!m_copyCount->isActive()) m_copyCount->start();
    });
    connect(RemoteFiles::instance(), &RemoteFiles::came, this, [this](const QString &id, int count, qint64 bytes) {
        auto c = m_conns.constFind(id);
        if (c == m_conns.cend()) return;
        const QString who = whoOf(*c);
        log(count == 1 ? QStringLiteral("%1 dropped a file here, %2").arg(who, RemoteFiles::sizeText(bytes))
                       : QStringLiteral("%1 dropped %2 files here, %3 in all").arg(who).arg(count).arg(RemoteFiles::sizeText(bytes)),
            QStringLiteral("files"));
    });
    connect(RemotePrint::instance(), &RemotePrint::went, this, [this](const QString &id, bool print, bool ok, qint64 bytes, int pages) {
        auto c = m_conns.constFind(id);
        if (c == m_conns.cend()) return;
        const QString who = whoOf(*c);
        if (print)
            log(!ok ? QStringLiteral("A print job for %1 didn't go").arg(who)
                : pages > 0 ? QStringLiteral("Printed %1 on %2, %3").arg(pages == 1 ? QStringLiteral("a page") : QStringLiteral("%1 pages").arg(pages), who, RemoteFiles::sizeText(bytes))
                            : QStringLiteral("Printed on %1, %2").arg(who, RemoteFiles::sizeText(bytes)),
                QStringLiteral("print"));
        else if (ok)
            log(QStringLiteral("Sent a file to %1, %2").arg(who, RemoteFiles::sizeText(bytes)), QStringLiteral("send"));
    });
    // (the line said "off" as it finished, and the app then said it had all of it)
    connect(RemotePrint::instance(), &RemotePrint::arrivedAfterOff, this, [this](const QString &id, bool print, qint64 bytes, int pages) {
        auto c = m_conns.constFind(id);
        if (c == m_conns.cend()) return;
        const QString who = whoOf(*c);
        if (print)
            log((pages > 0 ? QStringLiteral("Printed %1 on %2, %3").arg(pages == 1 ? QStringLiteral("a page") : QStringLiteral("%1 pages").arg(pages), who, RemoteFiles::sizeText(bytes))
                           : QStringLiteral("Printed on %1, %2").arg(who, RemoteFiles::sizeText(bytes)))
                    + QStringLiteral(": all of it had arrived when printing was turned off"),
                QStringLiteral("print"));
        else
            log(QStringLiteral("Sent a file to %1, %2: all of it had arrived when files from this Zirah were turned off").arg(who, RemoteFiles::sizeText(bytes)),
                QStringLiteral("send"));
    });
}

void RemoteDesktop::serviceAway()
{
    // The security service not there or not answering (starting again after an
    // update or a crash): nothing changes for a while, so the sessions in go
    // on, as TravelGuard loosens nothing then either. Sign-ins meanwhile get
    // nowhere, since their second step can't be decided (askSecondStep). Gone
    // for longer, the door shuts: without the service the firewall isn't kept
    // to the networks chosen.
    if (!m_wanted) return;
    if (!m_serviceAway) {
        m_serviceAway = new QTimer(this);
        m_serviceAway->setSingleShot(true);
        m_serviceAway->setInterval(kServiceAwayMs);
        connect(m_serviceAway, &QTimer::timeout, this, [this] {
            if (!m_wanted) return;
            qWarning("zirah-shell: remote desktop: the security service hasn't answered for %d s; the door shuts", kServiceAwayMs / 1000);
            m_wanted = false;
            stopLine(QStringLiteral("off"), false);
        });
    }
    if (!m_serviceAway->isActive()) {
        qInfo("zirah-shell: remote desktop: the security service isn't there; the door stays as it is for %d s", kServiceAwayMs / 1000);
        m_serviceAway->start();
    }
}

RemoteDesktop::~RemoteDesktop()
{
    stopLine(QStringLiteral("off"), true);
    if (s_instance == this) s_instance = nullptr;
}

RemoteDesktop *RemoteDesktop::instance() { return s_instance; }

RemoteDesktop *RemoteDesktop::create(QQmlEngine *, QJSEngine *)
{
    // The program's child, so its destructor still ends the line and the screen's programs at the end
    if (!s_instance) new RemoteDesktop(QCoreApplication::instance());
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

QVariantList RemoteDesktop::sessions() const
{
    QVariantList out;
    for (auto it = m_conns.cbegin(); it != m_conns.cend(); ++it) {
        if (it->state != State::Live && it->state != State::Away) continue;
        const QString who = it->name.isEmpty() ? it->address : it->name + QStringLiteral(" · ") + it->address;
        out.append(QVariantMap{{QStringLiteral("id"), it.key()}, {QStringLiteral("address"), who}, {QStringLiteral("name"), it->name.isEmpty() ? it->address : it->name},
                               {QStringLiteral("since"), it->since}, {QStringLiteral("can"), it->can},
                               {QStringLiteral("away"), it->state == State::Away}, {QStringLiteral("until"), it->awayUntil},
                               {QStringLiteral("ends"), it->endsAt},
                               {QStringLiteral("mic"), RemoteSound::instance()->micOn(it.key())}});
    }
    return out;
}

void RemoteDesktop::apply(const QVariantMap &remote)
{
    // No answer from the security service (an empty status): serviceAway()
    if (!remote.contains(QStringLiteral("desktop"))) {
        serviceAway();
        return;
    }
    if (m_serviceAway) m_serviceAway->stop();
    const QVariantMap d = remote.value(QStringLiteral("desktop")).toMap();
    const bool on = d.value(QStringLiteral("on")).toBool() && d.value(QStringLiteral("ownerUid")).toUInt() == getuid();
    m_can = d.value(QStringLiteral("can")).toString() == QLatin1String("see") ? QStringLiteral("see") : QStringLiteral("use");
    m_network = remote.value(QStringLiteral("network")).toString();
    const int keepNow = std::clamp(d.value(QStringLiteral("comeBack"), 600).toInt(), 120, 8 * 3600);
    // Shorter now: sessions already kept end within the new time too
    if (keepNow < m_keep)
        for (const QString &id : m_conns.keys()) {
            const Conn &k = m_conns[id];
            if (k.state == State::Away && k.awayUntil - now() > keepNow) armKept(id, keepNow);
        }
    m_keep = keepNow;
    // The owner's limit for a session (Long days): 0, never, or 1 to 24 hours
    // after signing in. Changed now: each session's end moves with it, but one
    // made shorter leaves a session at least five minutes (its app says so)
    const int endAfter = d.value(QStringLiteral("endAfter")).toInt() <= 0 ? 0 : std::clamp(d.value(QStringLiteral("endAfter")).toInt(), 3600, 24 * 3600);
    if (endAfter != m_endAfter) {
        m_endAfter = endAfter;
        for (auto c = m_conns.begin(); c != m_conns.end(); ++c) {
            if ((c->state != State::Live && c->state != State::Away) || c->since <= 0) continue;
            const qint64 was = c->endsAt;
            c->endsAt = endAfter ? std::max(c->since + endAfter, now() + kEndsGrace) : 0;
            if (c->endsAt != was && c->state == State::Live) tellEnds(c.key());
        }
        limits();
    }
    // The rules (CONTRACT.md "Rules"): the parts off now (a status without
    // them leaves them as they were: never more let across by a gap)
    if (d.contains(QStringLiteral("rules")))
        if (const QStringList off = remoteparts::offOf(d.value(QStringLiteral("rules")).toMap().value(QStringLiteral("off"))); off != m_off) rulesNow(off);
    // The second step (W10): set up for this person, and asked of which apps
    const QVariantMap second = d.value(QStringLiteral("second")).toMap();
    m_secondSet = second.value(QStringLiteral("set")).toBool();
    const QString require = second.value(QStringLiteral("require")).toString();
    m_secondRequire = m_secondSet && (require == QLatin1String("all") || require == QLatin1String("old")) ? require : QStringLiteral("off");
    // Asked now of an app whose session is kept, which signed in without it:
    // that session ends (it signs in again, with the numbers). A live one goes
    // on: its person may be the one setting it up, from there
    for (const QString &id : m_conns.keys()) {
        const auto k = m_conns.constFind(id);
        if (k == m_conns.cend() || k->state != State::Away || k->passedSecond || !needsSecondStep(k->key)) continue;
        gone(id, QStringLiteral("%1's kept session ended: a second step is asked now, so it signs in again").arg(whoOf(*k)));
    }
    if (on) m_until = d.value(QStringLiteral("until")).toLongLong();
    m_relaySet = remoterelay::setOf(d);

    if (on && !m_wanted) {
        m_wanted = true;
        m_lineStarts.clear();
        m_stopped = false;
        m_trouble.clear();
        fetchDoor(true);
    } else if (!on && m_wanted) {
        m_wanted = false;
        m_stopped = false;
        // (at the time chosen, or turned off)
        stopLine(m_until > 0 && now() >= m_until - 5 ? QStringLiteral("time") : QStringLiteral("off"), false);
    }
    if (!on) return;

    // The paired apps changed (Forget, see or use, a new one): the line hears at once
    QStringList seen;
    for (const QVariant &v : d.value(QStringLiteral("apps")).toList()) {
        const QVariantMap a = v.toMap();
        seen << a.value(QStringLiteral("key")).toString() + u':' + a.value(QStringLiteral("may")).toString() + u':' + a.value(QStringLiteral("knock")).toString();
    }
    const QString appsSeen = seen.join(u',');
    if (appsSeen != m_appsSeen) {
        m_appsSeen = appsSeen;
        if (m_line) fetchDoor(false);
    }

    // The relay (CONTRACT.md "Through a relay"): another one set, or none
    // where there was one, starts the line again (its walls differ); the
    // same one at new addresses, or used again or no longer on this network,
    // is told to it, and kept sessions stay kept. (A line starting gets it
    // from RemoteDoor.)
    if (m_line && !m_restarting) {
        const QJsonObject relay = remoterelay::fromStatus(d);
        switch (remoterelay::change(m_lineWalls, m_relay, m_relaySet, relay)) {
        case remoterelay::Change::Again:
            restartLine();
            break;
        case remoterelay::Change::Tell:
            if (relay.isEmpty())
                qInfo("zirah-shell: remote desktop: not through the relay %s on this network", qPrintable(m_relay.value(QLatin1String("name")).toString()));
            else
                qInfo("zirah-shell: remote desktop: the relay %s is at %s now", qPrintable(relay.value(QLatin1String("name")).toString()),
                      qPrintable(QJsonDocument(relay.value(QLatin1String("addresses")).toArray()).toJson(QJsonDocument::Compact)));
            if (remoterelay::idOf(relay) != remoterelay::idOf(m_relay) && !m_relayLink.isEmpty()) {
                m_relayLink = {};
                tellSecurity();
            }
            m_relay = relay;
            toLine("relay", relay);
            break;
        case remoterelay::Change::None:
            break;
        }
    }

    // Pairing: open for as long as the security service says
    const QVariantMap p = d.value(QStringLiteral("pairing")).toMap();
    const bool open = p.value(QStringLiteral("open")).toBool();
    const qint64 until = p.value(QStringLiteral("until")).toLongLong();
    if (open && until != m_pairUntil) {
        m_pairUntil = until;
        m_pairMay = p.value(QStringLiteral("may")).toString() == QLatin1String("see") ? QStringLiteral("see") : QStringLiteral("use");
        if (m_on) openPairing();   // (else once the door is open)
    } else if (!open && m_pairUntil) {
        endPairing();
    }
}

// ---- the line --------------------------------------------------------------------

void RemoteDesktop::fetchDoor(bool start)
{
    // This computer's keys for Zirah Remote and the paired apps: the security
    // service's, given to this shell only
    if (m_fetching && start) return;
    if (start) m_fetching = true;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(security(QStringLiteral("RemoteDoor"))), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, start] {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        if (start) m_fetching = false;
        if (r.isError()) {
            qWarning("zirah-shell: remote desktop: the security service didn't answer: %s", qPrintable(r.error().message()));
            return;
        }
        QByteArray json = r.value().toUtf8();
        QJsonObject door = QJsonDocument::fromJson(json).object();
        json.fill('\0');
        m_apps = door.value(QLatin1String("apps")).toArray();
        if (start) {
            if (!m_wanted || m_line || m_restarting) {
                dropKnockSecrets();
                return;
            }
            QByteArray keys = door.value(QLatin1String("keys")).toString().toUtf8();
            const QJsonObject relay = remoterelay::fromDoor(door);
            door = {};
            startLine(keys, relay);
            keys.fill('\0');
            dropKnockSecrets();   // (startLine drops them too, but it may not start)
            return;
        }
        // Forgotten apps are let go; apps that may now only see stop using
        toLine("peers", QJsonObject{{"peers", peers()}});
        dropKnockSecrets();
        for (const QString &id : m_conns.keys()) {
            const Conn &c = m_conns[id];
            const QString may = mayOf(c.key);
            if (may.isEmpty()) end(id, QStringLiteral("forgotten"));
            else if (may == QLatin1String("see") && c.can == QLatin1String("use") && c.state == State::Live) end(id, QStringLiteral("stopped"));
        }
    });
}

QJsonArray RemoteDesktop::peers() const
{
    QJsonArray out;
    for (const QJsonValue &v : m_apps) {
        const QJsonObject a = v.toObject();
        QJsonObject p{{"ed25519", a.value(QLatin1String("ed25519"))}, {"mldsa", a.value(QLatin1String("mldsa"))},
                      {"name", a.value(QLatin1String("name"))}, {"system", a.value(QLatin1String("system"))},
                      {"may", a.value(QLatin1String("may"))}};
        addKnock(a, p);
        out.append(p);
    }
    return out;
}

// ---- each pairing's knock secret (CONTRACT.md "A knock of its own") -----------------

namespace {
bool hex64(const QString &s)
{
    static const QRegularExpression h(QStringLiteral("^[0-9a-f]{64}$"));
    return h.match(s).hasMatch();
}
}

void RemoteDesktop::addKnock(const QJsonObject &app, QJsonObject &peer)
{
    // For the line only: the pairing's secret, and whether its app holds it
    const QString secret = app.value(QLatin1String("knockSecret")).toString();
    if (hex64(secret)) peer.insert(QStringLiteral("knockSecret"), secret);
    peer.insert(QStringLiteral("own"), app.value(QLatin1String("own")).toBool());
}

void RemoteDesktop::dropKnockSecrets()
{
    // (given to the line: not kept here; the next RemoteDoor brings them again)
    for (qsizetype i = 0; i < m_apps.size(); ++i) {
        QJsonObject a = m_apps.at(i).toObject();
        if (!a.contains(QLatin1String("knockSecret"))) continue;
        a.remove(QStringLiteral("knockSecret"));
        m_apps.replace(i, a);
    }
}

void RemoteDesktop::knockHeld(const QString &key)
{
    // The app with this key showed the line it holds its knock secret: the
    // security service keeps that (from then on only that knocks for it)
    if (!hex64(key)) return;
    QDBusMessage m = security(QStringLiteral("RemoteKnockHeld"));
    m << key;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w] {
        w->deleteLater();
        QDBusPendingReply<bool> r = *w;
        if (r.isError() || !r.value())
            qWarning("zirah-shell: remote desktop: an app's knock of its own wasn't kept: %s", qPrintable(r.isError() ? r.error().message() : QStringLiteral("not paired, or no secret")));
    });
}

QString RemoteDesktop::mayOf(const QString &keyId) const
{
    for (const QJsonValue &v : m_apps) {
        const QJsonObject a = v.toObject();
        if (keyIdOf(a.value(QLatin1String("ed25519")).toString()) == keyId)
            return a.value(QLatin1String("may")).toString() == QLatin1String("see") ? QStringLiteral("see") : QStringLiteral("use");
    }
    return {};
}

void RemoteDesktop::startLine(const QByteArray &keys, const QJsonObject &relay)
{
    // (started again if it stops by itself, but not over and over: stopped
    // then, still turned on, till Try again or off and on; linestops)
    if (linestops::tooOften(m_lineStarts, now())) {
        if (!m_stopped)
            qWarning("zirah-shell: remote desktop: its line stopped %d times in ten minutes; it isn't started again till Try again in Control Panel, "
                     "or till it's turned off and on", linestops::kMost);
        m_stopped = true;
        // (told each time: the security service may be a new one since.
        // The last one's reason, if it's one to mend)
        m_trouble = linestops::stoppedWhy(m_trouble);
        tellSecurity();
        return;
    }
    m_lineStarts.append(now());
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, pair) != 0) return;
    // (its end without O_NONBLOCK: the line makes its own copy non-blocking)
    const int theirs = pair[1];
    fcntl(theirs, F_SETFL, fcntl(theirs, F_GETFL) & ~O_NONBLOCK);
    m_lineFd = pair[0];
    m_line = new QProcess(this);
    m_line->setProcessChannelMode(QProcess::ForwardedChannels);   // its messages go to the journal with the shell's
    m_line->setChildProcessModifier([us = ::getpid(), theirs] {
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (::getppid() != us) ::_exit(127);
        if (::dup2(theirs, 0) != 0) ::_exit(126);
    });
    connect(m_line, &QProcess::finished, this, [this] { lineGone(); });
    connect(m_line, &QProcess::errorOccurred, this, [this, line = m_line](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        qWarning("zirah-shell: remote desktop: %s isn't there", qPrintable(line->program()));
        QTimer::singleShot(0, this, [this] { lineGone(); });
    });
    m_lineNotifier = new QSocketNotifier(qintptr(m_lineFd), QSocketNotifier::Read, this);
    connect(m_lineNotifier, &QSocketNotifier::activated, this, [this] { fromLine(); });
    // (with a relay set its walls let it connect to TCP 443 too: the relay's,
    // which its firewall rule is for, while it's used)
    m_relay = relay;
    m_relayLink = {};
    m_lineWalls = !relay.isEmpty() ? remoterelay::idOf(relay) : m_relaySet;
    // In a scope of its own, relay or not: the security service holds it in
    // the kernel's firewall by that (to the relay while one is used, else to
    // mDNS and itself), and it gets start only then
    connect(m_line, &QProcess::started, this, [this, line = m_line] { fenceLine(line); });
    const QString unit = remoterelay::lineUnit(int(QRandomGenerator::system()->bounded(100000, 1000000)));
    m_lineUnit = unit;
    m_line->start(kSystemdRun, remoterelay::scopeArgs(unit, kSeal, remoterelay::spec(m_lineWalls)));
    ::close(theirs);

    QString name = QSysInfo::machineHostName();
    if (name.isEmpty()) name = QStringLiteral("Zirah");
    const ShellController *shell = ShellController::instance();
    // (announced on this network only while pairing is open: apps find it then by its name)
    QJsonObject body{{"keys", QString::fromUtf8(keys)}, {"port", kPort}, {"name", name}, {"look", shell ? shell->themeName() : QString()},
                     {"announce", true}, {"tcp", true}, {"peers", peers()}, {"off", QJsonArray::fromStringList(m_off)}};
    if (!m_relay.isEmpty()) body.insert(QStringLiteral("relay"), m_relay);
    QByteArray start = "start " + QJsonDocument(body).toJson(QJsonDocument::Compact);
    body = {};
    dropKnockSecrets();
    m_held = {start};
    m_lineHeld = false;
    m_lineLeaving = false;
    if (m_line->state() == QProcess::Running) fenceLine(m_line);   // (already started: its started() came before)
    start.fill('\0');
    if (m_relay.isEmpty()) qInfo("zirah-shell: remote desktop: starting Zirah Remote's line (UDP %d)", kPort);
    else qInfo("zirah-shell: remote desktop: starting Zirah Remote's line (UDP %d), through the relay %s", kPort,
               qPrintable(m_relay.value(QLatin1String("name")).toString()));
}

// A line's whole scope, at once: whatever it started stops with it (the line
// is the scope's main process; QProcess::kill reaches only that one)
static void killScope(const QString &unit)
{
    if (unit.isEmpty()) return;
    const int fd = ::open(QFile::encodeName(remoterelay::scopeDir(::getuid(), unit)).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return;   // (gone already: nothing of it is left)
    const int kill = ::openat(fd, "cgroup.kill", O_WRONLY | O_CLOEXEC);
    ::close(fd);
    if (kill < 0) return;
    if (::write(kill, "1", 1) != 1) qWarning("zirah-shell: remote desktop: couldn't stop all of %s: %s", qPrintable(unit), strerror(errno));
    ::close(kill);
}

void RemoteDesktop::fenceLine(QProcess *line)
{
    if (line != m_line || m_held.isEmpty()) return;
    QDBusMessage m = security(QStringLiteral("FenceRemoteLine"));
    m << uint(line->processId());
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, line = QPointer<QProcess>(line)] {
        w->deleteLater();
        if (!line || line != m_line || m_held.isEmpty()) return;   // (stopped meanwhile)
        const QDBusPendingReply<QString> r = *w;
        // Never out without it (started again later, as a line that
        // stopped): an error of any kind, and any answer but ""
        const QString why = r.isError() ? QStringLiteral("no answer: %1 %2").arg(r.error().name(), r.error().message()) : r.value();
        if (r.isError() || !why.isEmpty()) {
            qWarning("zirah-shell: remote desktop: Zirah Remote's line isn't held in the firewall (%s): it doesn't start",
                     qPrintable(why));
            // (the firewall's refusal, or its library not loaded; not the
            // service being away, or the line gone already: lineGone says
            // why, systemd-run's failure)
            if (!r.isError() && why.startsWith(QLatin1String("the firewall's library"))) setTrouble(QStringLiteral("firewall-library"));
            else if (!r.isError() && why.startsWith(QLatin1String("the firewall"))) setTrouble(QStringLiteral("firewall"));
            dropHeld();
            line->kill();
            killScope(m_lineUnit);
            return;
        }
        for (QByteArray &p : m_held) {
            sendPacket(m_lineFd, p, -1);
            p.fill('\0');
        }
        m_held.clear();
        m_lineHeld = true;
    });
}

void RemoteDesktop::dropHeld()
{
    for (QByteArray &p : m_held) p.fill('\0');
    m_held.clear();
}

void RemoteDesktop::lineAwayForService()
{
    // Only this keeps sessions across a line's start again (any other line
    // that stops lets everyone go, as ever): those in now whose apps can come
    // back, and those kept already for theirs to, each for as long as its key
    // lasts. The line says "service-away" to them as it goes (SIGTERM; an app
    // that doesn't know that word just sees the line close: either comes back
    // at once), and is stopped, all of its scope, if it isn't gone in 3 s
    if (!m_line) return;
    dropHeld();
    // (it didn't stop by itself: its start isn't one of linestops' five)
    if (!m_lineStarts.isEmpty()) m_lineStarts.removeLast();
    for (Conn &c : m_conns)
        c.forService = (c.state == State::Live || c.state == State::Away) && c.comeBack && c.backHash.size() == 32;
    m_lineLeaving = true;
    QProcess *line = m_line;
    const QString unit = m_lineUnit;
    line->terminate();
    QTimer::singleShot(3000, line, [line, unit] {
        line->kill();
        killScope(unit);
    });
}

void RemoteDesktop::keepForNewLine(const QString &id)
{
    // (lineGone, for one lineAwayForService marked: kept as a dropped one is,
    // under an id of the shell's own, as the next line's start again at remote-1)
    auto it = m_conns.find(id);
    if (it == m_conns.end()) return;
    it->forService = false;
    if (it->state == State::Live) keep(id, QStringLiteral("service-away"));
    it = m_conns.find(id);
    if (it == m_conns.end() || it->state != State::Away) return;
    const qint64 left = std::max<qint64>(it->awayUntil - now(), 1);
    const QString kept = QStringLiteral("kept-%1").arg(++m_keptIds);
    Conn c = m_conns.take(id);
    if (c.timer) c.timer->deleteLater();
    c.timer = nullptr;
    m_conns.insert(kept, c);
    m_cover->carry(id, kept);
    armKept(kept, left);
}

void RemoteDesktop::setTrouble(const QString &why)
{
    if (why == m_trouble) return;
    m_trouble = why;
    if (!why.isEmpty()) qWarning("zirah-shell: remote desktop: its door can't open (%s)", qPrintable(why));
    tellSecurity();
}

void RemoteDesktop::restartLine()
{
    // The old line must be gone first: the new one takes the same ports.
    // Who is connected is let go (their line is the old one's), and told why
    if (!m_line || m_restarting) return;
    QProcess *old = m_line;
    m_restarting = true;
    qInfo("zirah-shell: remote desktop: the relay changed: Zirah Remote's line starts again");
    stopLine(QStringLiteral("relay-changed"), false);
    // (a setting changed, not a line that keeps stopping)
    m_lineStarts.clear();
    const auto again = [this] {
        if (!m_restarting) return;
        m_restarting = false;
        if (m_wanted && !m_line) fetchDoor(true);
    };
    if (old->state() == QProcess::NotRunning) QTimer::singleShot(0, this, again);
    else connect(old, &QProcess::finished, this, again);
}

void RemoteDesktop::tryAgain()
{
    // Control Panel's Try again (org.zirah.Shell TryRemoteDesktopAgain), for a
    // door stopped as linestops says and still turned on: five more starts.
    // Nothing else changes (the administrator's choices stay as they are), so
    // it asks no password
    if (!m_wanted || !m_stopped || m_line || m_restarting) return;
    qInfo("zirah-shell: remote desktop: trying again (Control Panel)");
    m_stopped = false;
    m_lineStarts.clear();
    m_trouble.clear();
    tellSecurity();
    fetchDoor(true);
}

void RemoteDesktop::stopLine(const QString &why, bool atOnce)
{
    const bool was = m_on;
    m_on = false;
    endPairing();
    for (QTimer *t : std::as_const(m_pairAsks)) t->deleteLater();
    for (const QString &q : m_pairAsks.keys())
        if (SecurityAgent *s = SecurityAgent::instance()) s->forget(q);
    m_pairAsks.clear();
    for (const QString &id : m_conns.keys()) {
        if (atOnce) {
            Conn &c = m_conns[id];
            if (c.screen) {
                c.screen->disconnect(this);
                c.screen->kill();
                c.screen->waitForFinished(500);
            }
            gone(id);
        } else {
            end(id, m_conns.value(id).state == State::Live ? why : QStringLiteral("off"));
        }
    }
    if (m_line) {
        toLine("off", {});
        dropHeld();
        QProcess *line = m_line;
        const QString unit = std::exchange(m_lineUnit, QString());
        m_line = nullptr;
        line->disconnect(this);
        if (m_lineNotifier) m_lineNotifier->deleteLater();
        m_lineNotifier = nullptr;
        if (m_lineFd >= 0) ::close(m_lineFd);   // (it stops when its stdin closes)
        m_lineFd = -1;
        if (atOnce) {
            line->kill();
            killScope(unit);
            line->waitForFinished(500);
            line->deleteLater();
        } else {
            // (all of its scope too, once it's gone or in 3 s)
            QTimer::singleShot(3000, line, [line, unit] {
                line->kill();
                killScope(unit);
            });
            connect(line, &QProcess::finished, line, [unit] { killScope(unit); });
            connect(line, &QProcess::finished, line, &QObject::deleteLater);
        }
    }
    m_print.clear();
    m_relayLink = {};
    if (!m_wanted) m_restarting = false;
    tellSecurity();
    if (was) {
        qInfo("zirah-shell: remote desktop is off");
        emit changed();
    }
}

void RemoteDesktop::lineGone()
{
    if (!m_line) return;
    qWarning("zirah-shell: remote desktop: Zirah Remote's line stopped");
    // (gone by itself before it was held, as systemd-run goes when it fails:
    // it couldn't make the line's scope, as the person's own services don't
    // answer. One stopped here for its fence was killed)
    if (!m_lineHeld && m_line->exitStatus() == QProcess::NormalExit && m_line->exitCode() == 1) setTrouble(QStringLiteral("user-manager"));
    m_line->deleteLater();
    m_line = nullptr;
    killScope(std::exchange(m_lineUnit, QString()));   // (what it may have left behind)
    dropHeld();
    if (m_lineNotifier) m_lineNotifier->deleteLater();
    m_lineNotifier = nullptr;
    if (m_lineFd >= 0) ::close(m_lineFd);
    m_lineFd = -1;
    const bool was = m_on;
    m_on = false;
    if (m_code.size()) {
        m_code.clear();
        if (SecurityAgent *s = SecurityAgent::instance()) s->forget(QStringLiteral("remote-paircode"));
    }
    for (const QString &id : m_conns.keys()) {
        const auto c = m_conns.constFind(id);
        if (c != m_conns.cend() && c->forService && (c->state == State::Live || c->state == State::Away)) keepForNewLine(id);
        else gone(id);
    }
    if (!m_relayLink.isEmpty()) {
        m_relayLink = {};
        tellSecurity();
    }
    if (was) emit changed();
    // Again in a few seconds, while it's still on (the pairing, if open, then too)
    if (m_wanted) QTimer::singleShot(5000, this, [this] {
        if (m_wanted && !m_line) fetchDoor(true);
    });
}

bool RemoteDesktop::toLine(const char *kind, const QJsonObject &body, int fd, const QByteArray &secret)
{
    if (m_lineFd < 0) return false;
    QByteArray packet = QByteArray(kind) + ' ' + QJsonDocument(body).toJson(QJsonDocument::Compact);
    // (a secret after a newline, so it's in as few places as can be: the come-back key)
    if (!secret.isEmpty()) {
        packet.append('\n');
        packet.append(secret);
    }
    // (before the line's fence holds: kept, in order, for after start)
    if (!m_held.isEmpty()) {
        if (fd >= 0) {
            packet.fill('\0');
            return false;
        }
        m_held << packet;
        packet.fill('\0');
        return true;
    }
    const bool ok = sendPacket(m_lineFd, packet, fd);
    packet.fill('\0');
    return ok;
}

void RemoteDesktop::fromLine()
{
    for (;;) {
        if (m_lineFd < 0) return;
        static char buf[65536];
        const ssize_t n = ::recv(m_lineFd, buf, sizeof buf, MSG_DONTWAIT);
        if (n == 0) {
            // Its end closed: it's stopping (finished() follows)
            if (m_lineNotifier) m_lineNotifier->setEnabled(false);
            return;
        }
        if (n < 0) return;
        QByteArray packet(buf, int(n));
        explicit_bzero(buf, size_t(n));
        const int sp = packet.indexOf(' ');
        const QByteArray kind = sp < 0 ? packet : packet.left(sp);
        // (a password comes after a newline, as typed, after the JSON)
        const int nl = packet.indexOf('\n', sp < 0 ? 0 : sp);
        const QJsonObject body = QJsonDocument::fromJson(sp < 0 ? QByteArray() : packet.mid(sp + 1, nl < 0 ? -1 : nl - sp - 1)).object();
        QByteArray rest = nl < 0 ? QByteArray() : packet.mid(nl + 1);
        packet.fill('\0');
        lineSaid(kind, body, rest);
        rest.fill('\0');
    }
}

void RemoteDesktop::lineSaid(const QByteArray &kind, const QJsonObject &body, QByteArray &rest)
{
    const QString id = body.value(QLatin1String("id")).toString();
    if (kind == "keys") {
        // The first time: the keys its door made, kept by the security service
        QByteArray keys = body.value(QLatin1String("keys")).toString().toUtf8();
        QDBusMessage m = security(QStringLiteral("SaveRemoteKeys"));
        m << QString::fromUtf8(keys);
        keys.fill('\0');
        QDBusConnection::systemBus().asyncCall(m);
    } else if (kind == "ready") {
        m_on = true;
        m_trouble.clear();
        m_print = body.value(QLatin1String("print")).toString();
        // (TCP 0: the line has no TCP port, so networks without UDP can't reach it)
        qInfo("zirah-shell: remote desktop is on, UDP %d, TCP %d, key %s", body.value(QLatin1String("port")).toInt(),
              body.value(QLatin1String("tcp")).toInt(), qPrintable(m_print));
        tellSecurity();
        if (m_pairUntil > now()) openPairing();
        emit changed();
    } else if (kind == "refused") {
        const QString why = refusedWords(body.value(QLatin1String("why")).toString());
        QString address = body.value(QLatin1String("address")).toString();
        // (through the relay, the address is what the relay says)
        if (body.value(QLatin1String("path")).toString().startsWith(QLatin1String("relay"))) address += QStringLiteral(" (as the relay says)");
        if (!why.isEmpty()) log(QStringLiteral("from %1, %2").arg(address, why), QStringLiteral("refused"));
    } else if (kind == "pair-ask") {
        // The six numbers were right: someone here compares four words and says
        const QString q = QStringLiteral("remote-pair-") + id;
        if (m_pairAsks.contains(q) || m_pairUntil <= now()) {
            toLine("pair-answer", QJsonObject{{"id", id}, {"ok", false}});
            return;
        }
        QStringList words;
        for (const QJsonValue &w : body.value(QLatin1String("words")).toArray()) words << plainName(w.toString());
        auto *t = new QTimer(this);
        t->setSingleShot(true);
        connect(t, &QTimer::timeout, this, [this, q] { pairAnswer(q, false); });
        t->start(kAskSeconds * 1000);
        m_pairAsks.insert(q, t);
        if (SecurityAgent *s = SecurityAgent::instance())
            s->ask(QVariantMap{{QStringLiteral("id"), q}, {QStringLiteral("source"), QStringLiteral("pair")},
                               {QStringLiteral("name"), plainName(body.value(QLatin1String("name")).toString())},
                               {QStringLiteral("system"), systemName(body.value(QLatin1String("system")).toString())},
                               {QStringLiteral("address"), body.value(QLatin1String("address")).toString()},
                               {QStringLiteral("words"), words}, {QStringLiteral("deadline"), now() + kAskSeconds}});
    } else if (kind == "paired") {
        // Kept by the security service (it closes pairing then)
        QDBusMessage m = security(QStringLiteral("RemotePaired"));
        m << QString::fromUtf8(QJsonDocument(QJsonObject{{"ed25519", body.value(QLatin1String("ed25519"))}, {"mldsa", body.value(QLatin1String("mldsa"))},
                                                         {"name", plainName(body.value(QLatin1String("name")).toString())},
                                                         {"system", systemName(body.value(QLatin1String("system")).toString())}})
                                   .toJson(QJsonDocument::Compact));
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [w] {
            w->deleteLater();
            QDBusPendingReply<QString> r = *w;
            if (r.isError() || !r.value().isEmpty())
                qWarning("zirah-shell: remote desktop: the app wasn't kept: %s", qPrintable(r.isError() ? r.error().message() : r.value()));
        });
        endPairing();
    } else if (kind == "pair-closed") {
        QDBusMessage m = security(QStringLiteral("RemotePairingClosed"));
        m << body.value(QLatin1String("why")).toString();
        QDBusConnection::systemBus().asyncCall(m);
        endPairing();
    } else if (kind == "knock-held") {
        knockHeld(body.value(QLatin1String("key")).toString());
    } else if (kind == "relay") {
        // Its link to the relay: for Control Panel and Security Center (the
        // security service says it in words, and keeps only what it knows)
        const QJsonObject link = remoterelay::linkOf(body);
        if (m_relay.isEmpty() || link == m_relayLink) return;
        m_relayLink = link;
        QString said = link.value(QLatin1String("state")).toString();
        if (!link.value(QLatin1String("via")).toString().isEmpty()) said += QStringLiteral(" over ") + link.value(QLatin1String("via")).toString();
        if (!link.value(QLatin1String("why")).toString().isEmpty()) said += QStringLiteral(" (") + link.value(QLatin1String("why")).toString() + u')';
        qInfo("zirah-shell: remote desktop: the relay %s: %s", qPrintable(m_relay.value(QLatin1String("name")).toString()), qPrintable(said));
        tellSecurity();
    } else if (kind == "hello") {
        hello(body);
    } else if (kind == "password") {
        auto it = m_conns.find(id);
        if (it != m_conns.end() && it->state == State::SigningIn) checkPassword(id, rest);
    } else if (kind == "code") {
        // The six numbers of the second step, after a right password
        auto it = m_conns.find(id);
        if (it != m_conns.end() && it->state == State::Numbers) checkNumbers(id, rest);
    } else if (kind == "come-back") {
        comeBack(id, rest, body.value(QLatin1String("leave")).toBool());
    } else if (kind == "live") {
        auto it = m_conns.find(id);
        if (it == m_conns.end() || it->state != State::Letting) return;
        it->state = State::Live;
        // For work (desk.rs): what the app and the line both do, as this
        // connection said (one that came back says it again)
        it->desk.clear();
        for (const QJsonValue &v : body.value(QLatin1String("desk")).toArray())
            if (v.isString() && it->desk.size() < 16) it->desk.append(v.toString().left(32));
        // (what the rules turned off while it was let in stays off for it,
        // even if turned on again since: offFor, as rulesNow keeps it)
        it->off = remoteparts::offFor(it->off, m_off);
        it->desk = remoteparts::allowed(it->desk, it->off);
        const char *can = it->can == QLatin1String("see") ? "can see the screen" : "can see and use the screen";
        if (it->cameBack) {
            qInfo("zirah-shell: remote desktop: %s (%s) came back (%s; %s, %s, %s)", qPrintable(it->name), qPrintable(it->address), can,
                  qPrintable(body.value(QLatin1String("group")).toString()), qPrintable(body.value(QLatin1String("cipher")).toString()),
                  it->path.startsWith(QLatin1String("relay")) ? (it->overTcp ? "the relay, TCP" : "the relay, UDP") : it->overTcp ? "TCP" : "UDP");
            log(QStringLiteral("%1 (%2) came back from %3%4 after its line dropped").arg(quoted(it->name), systemSaid(it->system), it->from(), remoterelay::pathWords(it->path)), QStringLiteral("in"));
        } else {
            it->since = now();
            it->endsAt = m_endAfter ? it->since + m_endAfter : 0;
            // In with its password while a session of its own is kept: the app
            // lost that one's key (it quit, or its computer restarted), so
            // nothing can come back to it; it ends, not to hold a seat for hours
            const QString key = it->key;
            QStringList orphans;
            for (auto o = m_conns.cbegin(); o != m_conns.cend(); ++o)
                if (o.key() != id && o->key == key && o->state == State::Away) orphans << o.key();
            for (const QString &o : std::as_const(orphans)) {
                const Conn &k = m_conns[o];
                gone(o, QStringLiteral("%1 signed in again with its password; its kept session ended").arg(whoOf(k)));
            }
            it = m_conns.find(id);
            if (it == m_conns.end()) return;
            qInfo("zirah-shell: remote desktop: %s (%s) connected (%s; %s, %s, %s)", qPrintable(it->name), qPrintable(it->address), can,
                  qPrintable(body.value(QLatin1String("group")).toString()), qPrintable(body.value(QLatin1String("cipher")).toString()),
                  it->path.startsWith(QLatin1String("relay")) ? (it->overTcp ? "the relay, TCP" : "the relay, UDP") : it->overTcp ? "TCP" : "UDP");
            log(QStringLiteral("%1 (%2) connected from %3%4%5; %6; keys by %7").arg(quoted(it->name), systemSaid(it->system), it->from(),
                                                                         remoterelay::pathWords(it->path),
                                                                         it->passedSecond ? QStringLiteral(" with the second step") : QString(),
                                                                       it->can == QLatin1String("see") ? QStringLiteral("it can see the screen")
                                                                                                       : QStringLiteral("it can see and use the screen"),
                                                                       body.value(QLatin1String("group")).toString().left(32)),
                QStringLiteral("in"));
        }
        giveBackKey(id);
        tellEnds(id);
        limits();
        tellSecurity();
        emit changed();
        forWork(id);
    } else if (kind == "come-back-got") {
        // The app has the newest key: from now on only that one brings it back
        auto it = m_conns.find(id);
        if (it != m_conns.end() && it->state == State::Live && it->nextHash.size() == 32) {
            std::swap(it->backHash, it->nextHash);
            it->nextHash.fill('\0');
            it->nextHash.clear();
        }
    } else if (kind == "bye") {
        // The line dropped (not the app leaving, nor anyone stopping it): kept
        // for the app to come back, if it can
        const QString why = body.value(QLatin1String("why")).toString();
        auto it = m_conns.find(id);
        // (let go while the security service starts again: kept, or not, once the line is gone)
        if (it != m_conns.end() && it->forService) return;
        if (it != m_conns.end() && it->state == State::Live && it->comeBack && it->backHash.size() == 32
            && (why == QLatin1String("lost") || why == QLatin1String("app-gone")))
            keep(id, why);
        else
            gone(id);
    }
    // (stats: the line's and the screen's own lines in the journal say them)
}

// ---- pairing ---------------------------------------------------------------------

void RemoteDesktop::openPairing()
{
    const qint64 left = m_pairUntil - now();
    if (left <= 0 || !m_on) return;
    // Six numbers, made here, shown only on this screen
    if (m_code.isEmpty()) m_code = QStringLiteral("%1").arg(QRandomGenerator::system()->bounded(1000000), 6, 10, QLatin1Char('0'));
    toLine("pair-open", QJsonObject{{"code", m_code}, {"may", m_pairMay}, {"seconds", left}});
    if (SecurityAgent *s = SecurityAgent::instance()) {
        s->forget(QStringLiteral("remote-paircode"));
        s->ask(QVariantMap{{QStringLiteral("id"), QStringLiteral("remote-paircode")}, {QStringLiteral("source"), QStringLiteral("pair-code")},
                           {QStringLiteral("code"), m_code}, {QStringLiteral("may"), m_pairMay}, {QStringLiteral("seconds"), 300},
                           {QStringLiteral("deadline"), m_pairUntil}});
    }
    qInfo("zirah-shell: remote desktop: pairing is open for %lld s", left);
}

void RemoteDesktop::endPairing()
{
    const bool was = m_pairUntil != 0 || !m_code.isEmpty();
    m_pairUntil = 0;
    m_code.fill(u'0');
    m_code.clear();
    if (!was) return;
    toLine("pair-close", {});
    if (SecurityAgent *s = SecurityAgent::instance()) s->forget(QStringLiteral("remote-paircode"));
}

void RemoteDesktop::closePairing()
{
    // Stop pairing on the numbers' card: anyone at the computer may
    endPairing();
    QDBusConnection::systemBus().asyncCall(security(QStringLiteral("CloseRemotePairing")));
}

void RemoteDesktop::pairAnswer(const QString &question, bool ok)
{
    QTimer *t = m_pairAsks.take(question);
    if (!t) return;
    t->deleteLater();
    if (SecurityAgent *s = SecurityAgent::instance()) s->forget(question);
    toLine("pair-answer", QJsonObject{{"id", question.mid(int(qstrlen("remote-pair-")))}, {"ok", ok}});
}

// ---- people at the door ----------------------------------------------------------

remotetries::Who RemoteDesktop::Conn::who() const { return remotetries::who(key, address, throughRelay()); }

QString RemoteDesktop::Conn::from() const
{
    // (through the relay, the address is what the relay says, and nothing more)
    return throughRelay() ? address + QStringLiteral(" (as the relay says)") : address;
}

void RemoteDesktop::hello(const QJsonObject &body)
{
    // A paired app, sealed and proven, at the door: next its password
    const QString id = body.value(QLatin1String("id")).toString();
    const QString host = body.value(QLatin1String("address")).toString();
    const QString key = body.value(QLatin1String("key")).toString();
    // (the line's way in: UDP, TCP 443, or through the relay, by UDP or TCP to it)
    const QString said = body.value(QLatin1String("path")).toString();
    const QString path = said == QLatin1String("tcp") || said == QLatin1String("relay") || said == QLatin1String("relay-tcp") ? said : QString();
    const bool relay = path.startsWith(QLatin1String("relay"));
    // (one at a time from each computer: straight here by its address, through
    // the relay by its app's key, never by an address the relay says)
    int waiting = 0, live = 0;
    bool fromThere = false;
    for (const Conn &c : std::as_const(m_conns)) {
        // (a kept session holds its seat, but not against its own app coming back)
        if (c.state == State::Live || (c.state == State::Away && c.key != key)) ++live;
        else if (c.state != State::Ending && c.state != State::Away) {
            ++waiting;
            fromThere |= relay ? c.throughRelay() && c.key == key : !c.throughRelay() && c.address == host;
        }
    }
    const QString may = mayOf(key);
    if (id.isEmpty() || m_conns.contains(id)) return;
    if (!m_on || may.isEmpty() || m_tries.ignored(remotetries::who(key, host, relay), now()) || fromThere || waiting >= kMostWaiting
        || live >= kMostLive) {
        toLine("no", QJsonObject{{"id", id}, {"why", may.isEmpty() ? QStringLiteral("forgotten") : QStringLiteral("busy")}});
        return;
    }
    Conn c;
    c.address = host;
    c.name = plainName(body.value(QLatin1String("name")).toString());
    c.system = systemName(body.value(QLatin1String("system")).toString());
    c.key = key;
    c.may = may;
    c.path = path;
    c.overTcp = c.path == QLatin1String("tcp") || c.path == QLatin1String("relay-tcp");
    for (const QJsonValue &o : body.value(QLatin1String("offers")).toArray()) {
        c.comeBack |= o.toString() == QLatin1String("come-back");
        c.secondStep |= o.toString() == QLatin1String("second-step");
    }
    m_conns.insert(id, c);
    qInfo("zirah-shell: remote desktop: %s (%s) is at the door", qPrintable(c.name), qPrintable(host));
}

void RemoteDesktop::checkPassword(const QString &id, QByteArray &password)
{
    Conn &c = m_conns[id];
    c.state = State::Checking;
    // PAM, for this account only (unix_chkpwd lets a program check no other):
    // the password goes in on a pipe of its own, then it's wiped here
    int pipefd[2];
    if (pipe2(pipefd, O_CLOEXEC) != 0) {
        password.fill('\0');
        checked(id, false);
        return;
    }
    c.secret = QByteArray(password.constData(), password.size());   // (for the lock screen, if it's covered: remotecover.h)
    password.append('\n');
    const ssize_t w = ::write(pipefd[1], password.constData(), size_t(password.size()));
    password.fill('\0');
    ::close(pipefd[1]);
    if (w < 0) {
        ::close(pipefd[0]);
        checked(id, false);
        return;
    }
    auto *p = new QProcess(this);
    c.check = p;
    p->setStandardInputFile(QProcess::nullDevice());
    p->setChildProcessModifier([in = pipefd[0]] {
        if (::dup2(in, 0) != 0) ::_exit(126);
    });
    connect(p, &QProcess::finished, this, [this, id, p](int code, QProcess::ExitStatus status) {
        const bool ok = status == QProcess::NormalExit && code == 0 && p->readAllStandardOutput().startsWith("OK");
        p->deleteLater();
        auto it = m_conns.find(id);
        if (it == m_conns.end() || it->check != p) return;
        it->check = nullptr;
        checked(id, ok);
    });
    connect(p, &QProcess::errorOccurred, this, [this, id, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        qWarning("zirah-shell: remote desktop: %s isn't there", qPrintable(kCheck));
        p->deleteLater();
        auto it = m_conns.find(id);
        if (it == m_conns.end() || it->check != p) return;
        it->check = nullptr;
        checked(id, false);
    });
    p->start(kCheck, {});
    ::close(pipefd[0]);
}

void RemoteDesktop::checked(const QString &id, bool ok)
{
    auto it = m_conns.find(id);
    if (it == m_conns.end() || it->state != State::Checking) return;
    if (ok) {
        qInfo("zirah-shell: remote desktop: %s signed in with the account's password", qPrintable(it->address));
        // A second step asked of this app? The security service decides, by
        // its file and rule as they are now (still Checking meanwhile)
        askSecondStep(id);
        return;
    }
    wrongTry(id, false);
}

void RemoteDesktop::askSecondStep(const QString &id)
{
    Conn &c = m_conns[id];
    const quint64 asking = c.asking = ++m_asked;
    QDBusMessage m = security(QStringLiteral("RemoteSecondStepAsked"));
    m << c.key;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, id, asking](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        // (no answer: asked, so it never goes in on the password alone)
        secondStepDecided(id, asking, r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty() || r.arguments().constFirst().toBool());
    });
}

void RemoteDesktop::secondStepDecided(const QString &id, quint64 asking, bool asked)
{
    auto it = m_conns.find(id);
    if (it == m_conns.end() || it->state != State::Checking || it->asking != asking) return;
    it->asking = 0;
    if (asked) {
        if (!it->secondStep) {
            // An app from before the second step (remote-v0.1.0) can't be
            // asked for it, and never gets in without it
            qInfo("zirah-shell: remote desktop: %s's app can't do the second step; not let in", qPrintable(it->address));
            log(QStringLiteral("%1 (%2) signed in from %3 with an app that can't do the second step; it wasn't let in").arg(quoted(it->name), systemSaid(it->system), it->from()), QStringLiteral("refused"));
            end(id, QStringLiteral("needs-second-step"));
            return;
        }
        // Its six numbers next. (The wrong tries go on counting from the
        // password's: a wrong number is a wrong try, here and from there.)
        it->state = State::Numbers;
        toLine("password-result", QJsonObject{{"id", id}, {"ok", true}, {"left", 0}, {"next", "code"}});
        return;
    }
    m_tries.right(it->who());
    toLine("password-result", QJsonObject{{"id", id}, {"ok", true}, {"left", 0}});
    admit(id);
}

void RemoteDesktop::admit(const QString &id)
{
    auto it = m_conns.find(id);
    if (it == m_conns.end()) return;
    // A paired app's key skips the question on this screen (decided on the
    // boards): the password each time, Screen shared and Stop stand.
    // Locked, or nobody here for 5 minutes: unlocked for them, and covered
    bool sharedHere = false;   // (someone in already, uncovered: as before for this one too)
    for (auto o = m_conns.cbegin(); o != m_conns.cend(); ++o)
        if (o.key() != id && o->screen && !m_cover->isCovered(o.key())) sharedHere = true;
    // (still checking meanwhile: the password's, or the six numbers')
    const State at = it->state;
    m_cover->admit(id, it->name, it->secret, sharedHere, [this, id, at](const QStringList &, const QString &failure) {
        auto c = m_conns.find(id);
        if (c == m_conns.end() || c->state != at) return;
        if (failure.isEmpty()) letIn(id, m_can);
        else end(id, failure);
    });
}

void RemoteDesktop::wrongTry(const QString &id, bool numbers)
{
    auto it = m_conns.find(id);
    if (it == m_conns.end()) return;
    // (the password for the covered screen: a wrong one is no use; with the
    // six numbers wrong it was right, and is kept until they're right too)
    if (!numbers) {
        it->secret.fill('\0');
        it->secret.clear();
    }
    ++it->wrong;
    // (counted against the app's key, and where it came from straight here,
    // or all that comes through the relay: remotetries.h)
    const remotetries::Who who = it->who();
    const int left = std::max(0, std::min(kTriesEach - it->wrong, m_tries.wrong(who, now())));
    qInfo("zirah-shell: remote desktop: %s%s typed %s (%d more tries)", qPrintable(it->address), who.relay ? " (through the relay)" : "",
          numbers ? "the six numbers wrong" : "a wrong password", left);
    QJsonObject answer{{"id", id}, {"ok", false}, {"left", left}};
    if (numbers) answer.insert(QStringLiteral("next"), QStringLiteral("code"));
    toLine("password-result", answer);
    if (left <= 0) {
        const QString what = numbers ? QStringLiteral("the six numbers of the second step wrong") : QStringLiteral("a wrong password");
        log(who.relay ? QStringLiteral("%1 (%2) typed %3 too many times through the relay; that app is ignored for ten minutes").arg(quoted(it->name), it->from(), what)
                      : QStringLiteral("%1 (%2) typed %3 too many times; that app and that address are ignored for ten minutes").arg(quoted(it->name), it->from(), what),
            QStringLiteral("refused"));
        if (m_tries.ignore(who, now())) {
            qInfo("zirah-shell: remote desktop: %d wrong tries through the relay in ten minutes: no sign-ins through it for ten", remotetries::kThroughRelay);
            log(QStringLiteral("Too many wrong tries came through the relay; nobody can sign in through it for ten minutes"), QStringLiteral("refused"));
        }
        it->state = State::Ending;   // (the line ends it: "too-many")
        return;
    }
    it->state = numbers ? State::Numbers : State::SigningIn;
}

bool RemoteDesktop::needsSecondStep(const QString &keyId) const
{
    if (!m_secondSet || m_secondRequire == QLatin1String("off")) return false;
    if (m_secondRequire == QLatin1String("all")) return true;
    // "old": apps paired more than a month ago
    for (const QJsonValue &v : m_apps) {
        const QJsonObject a = v.toObject();
        if (keyIdOf(a.value(QLatin1String("ed25519")).toString()) != keyId) continue;
        const qint64 since = a.value(QLatin1String("since")).toInteger();
        return since <= 0 || now() - since > 30LL * 24 * 3600;
    }
    return true;
}

void RemoteDesktop::checkNumbers(const QString &id, QByteArray &code)
{
    // The security service has the secret and checks them (each code once);
    // they pass through here only on their way
    Conn &c = m_conns[id];
    c.state = State::CheckingNumbers;
    const quint64 asking = c.asking = ++m_asked;
    QString text = QString::fromLatin1(code.left(16));
    code.fill('\0');
    QDBusMessage m = security(QStringLiteral("CheckRemoteCode"));
    m << c.key << text;
    text.fill(u'\0');
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, id, asking](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        numbersChecked(id, asking, r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty() ? r.arguments().constFirst().toString()
                                                                                                     : QStringLiteral("error"));
    });
}

void RemoteDesktop::numbersChecked(const QString &id, quint64 asking, const QString &why)
{
    // (by the asking too: after the line restarts, its ids start again)
    auto it = m_conns.find(id);
    if (it == m_conns.end() || it->state != State::CheckingNumbers || it->asking != asking) return;
    it->asking = 0;
    if (why.isEmpty()) {
        qInfo("zirah-shell: remote desktop: %s passed the second step", qPrintable(it->address));
        it->passedSecond = true;
        m_tries.right(it->who());
        toLine("password-result", QJsonObject{{"id", id}, {"ok", true}, {"left", 0}});
        admit(id);
        return;
    }
    if (why == QLatin1String("wrong")) {
        tellWrongNumbers(*it);
        wrongTry(id, true);
        return;
    }
    // Ten wrong ones at this computer lately (from anywhere), none set up any
    // more, or no answer: not let in (it never goes in without them)
    qInfo("zirah-shell: remote desktop: %s's six numbers weren't checked (%s)", qPrintable(it->address), qPrintable(why));
    end(id, why == QLatin1String("too-many") ? QStringLiteral("too-many-codes") : QStringLiteral("error"));
}

void RemoteDesktop::tellWrongNumbers(Conn &c)
{
    // Right password, wrong numbers: the person here hears of it at once (it
    // may be a phone's clock, or someone who has the password), once a connection
    if (c.toldWrong) return;
    c.toldWrong = true;
    NotificationServer *n = NotificationServer::instance();
    if (!n) return;
    if (!m_noteHooked) {
        m_noteHooked = true;
        connect(n, &NotificationServer::actionInvoked, this, [this](uint id, const QString &key) {
            if (!m_wrongNote || id != m_wrongNote) return;
            m_wrongNote = 0;
            if (key == QLatin1String("users"))
                if (ShellController *s = ShellController::instance()) s->openSettingsPage(QStringLiteral("users"));
        });
        connect(n, &NotificationServer::closed, this, [this](uint id, uint) { if (id == m_wrongNote) m_wrongNote = 0; });
    }
    m_wrongNote = n->notify(tr("Remote desktop"), m_wrongNote, QStringLiteral("org.zirah.ControlPanel"),
                            tr("Password typed from another computer"),
                            tr("%1 typed it right from %2, but not the six numbers from your phone, so it wasn’t let in. If that wasn’t you, change your password.")
                                .arg(c.name, c.address),
                            {QStringLiteral("users"), tr("Change password…")},
                            {{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.ControlPanel")}, {QStringLiteral("urgency"), 2},
                             {QStringLiteral("category"), QStringLiteral("x-zirah.remote")}}, 0);
}

QStringList RemoteDesktop::screenArgs(const QString &id, const QString &can) const
{
    // (Control Panel › Keyboard's first layout: keys come as key codes and become this computer's letters)
    const QString layout = firstOf(inputOption(QStringLiteral("input/xkb_layout")));
    const QString variant = firstOf(inputOption(QStringLiteral("input/xkb_variant")));
    QStringList args{QStringLiteral("--can"), can, QStringLiteral("--layout"), layout.isEmpty() ? QStringLiteral("us") : layout,
                     QStringLiteral("--variant"), variant, QStringLiteral("--xkb-options"), inputOption(QStringLiteral("input/xkb_options"))};
    // Covered: the twins of the screens, where the desktop is (remotecover.h)
    if (const QStringList twins = m_cover->screensFor(id); !twins.isEmpty()) args << QStringLiteral("--screens") << twins.join(u',');
    return args;
}

void RemoteDesktop::letIn(const QString &id, const QString &asked)
{
    auto it = m_conns.find(id);
    if (it == m_conns.end()) return;
    // Never more than the app was paired for, or than Control Panel allows
    const QString can = it->may == QLatin1String("see") || m_can == QLatin1String("see") || asked == QLatin1String("see") ? QStringLiteral("see")
                                                                                                                         : QStringLiteral("use");
    // The picture's socket (a stream: one end to the screen's program, one to
    // the line) and the screen's program's line to here
    int media[2], ctl[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, media) != 0) {
        end(id, QStringLiteral("error"));
        return;
    }
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, ctl) != 0) {
        ::close(media[0]);
        ::close(media[1]);
        end(id, QStringLiteral("error"));
        return;
    }
    // Above 4, so moving them to 3 and 4 in the new program can't overwrite one with the other
    const int theirMedia = fcntl(media[1], F_DUPFD_CLOEXEC, 10), theirLine = fcntl(ctl[1], F_DUPFD_CLOEXEC, 10);
    ::close(media[1]);
    ::close(ctl[1]);
    if (theirMedia < 0 || theirLine < 0) {
        if (theirMedia >= 0) ::close(theirMedia);
        if (theirLine >= 0) ::close(theirLine);
        ::close(media[0]);
        ::close(ctl[0]);
        end(id, QStringLiteral("error"));
        return;
    }
    fcntl(theirLine, F_SETFL, fcntl(theirLine, F_GETFL) & ~O_NONBLOCK);
    // See and use: the sound socket (remotesound.h), its program's end on fd 5
    int theirSound = -1;
    if (can == QLatin1String("use")) {
        int sound[2];
        if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sound) == 0) {
            theirSound = fcntl(sound[1], F_DUPFD_CLOEXEC, 10);
            ::close(sound[1]);
            if (theirSound >= 0) it->sound = sound[0];
            else ::close(sound[0]);
        }
    }
    // See and use: the clipboard's socket (remoteclip.h), its program's end on fd 6
    int theirClip = -1;
    if (can == QLatin1String("use")) {
        int clip[2];
        if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, clip) == 0) {
            theirClip = fcntl(clip[1], F_DUPFD_CLOEXEC, 10);
            ::close(clip[1]);
            if (theirClip >= 0) it->clip = clip[0];
            else ::close(clip[0]);
        }
    }
    it->state = State::Letting;
    it->can = can;
    it->control = ctl[0];
    it->screen = new QProcess(this);
    it->screen->setProcessChannelMode(QProcess::ForwardedChannels);   // its messages go to the journal with the shell's
    it->screen->setStandardInputFile(QProcess::nullDevice());
    // Ends with the shell (the kernel's word), the picture's socket on 3, its
    // line to the shell on 4, the sound's on 5 and the clipboard's on 6 (see
    // and use, remotesound.h, remoteclip.h)
    it->screen->setChildProcessModifier([us = ::getpid(), theirMedia, theirLine, theirSound, theirClip] {
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (::getppid() != us) ::_exit(127);
        if (::dup2(theirMedia, 3) != 3 || ::dup2(theirLine, 4) != 4) ::_exit(126);
        if (theirSound >= 0 ? ::dup2(theirSound, 5) != 5 : (::close(5), false)) ::_exit(126);
        if (theirClip >= 0 ? ::dup2(theirClip, 6) != 6 : (::close(6), false)) ::_exit(126);
    });
    // and nothing else of the shell's (Qt closes the rest after the modifier ran)
    QProcess::UnixProcessParameters params;
    params.flags = QProcess::UnixProcessFlag::CloseFileDescriptors | QProcess::UnixProcessFlag::ResetSignalHandlers;
    params.lowestFileDescriptorToClose = 7;
    it->screen->setUnixProcessParameters(params);
    connect(it->screen, &QProcess::finished, this, [this, id] {
        auto c = m_conns.find(id);
        if (c == m_conns.end()) return;
        // The screen's program ended: so does the connection (unless the line
        // stopped it: then the line's own bye says why, and decides)
        if (c->state != State::Ending && !c->lineStopped) end(id, QStringLiteral("screen"));
    });
    connect(it->screen, &QProcess::errorOccurred, this, [this, id](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        qWarning("zirah-shell: remote desktop: %s isn't there", qPrintable(kScreen));
        QTimer::singleShot(0, this, [this, id] { end(id, QStringLiteral("error")); });
    });
    it->notifier = new QSocketNotifier(qintptr(it->control), QSocketNotifier::Read, this);
    connect(it->notifier, &QSocketNotifier::activated, this, [this, id] { fromScreen(id); });
    QProcess *screen = it->screen;
    it->twins = m_cover->screensFor(id);
    screen->start(kScreen, screenArgs(id, can));
    ::close(theirMedia);
    ::close(theirLine);
    if (theirSound >= 0) ::close(theirSound);
    if (theirClip >= 0) ::close(theirClip);
    // The line's end, passed to it; this copy closed (the line keeps its own)
    toLine("media", QJsonObject{{"id", id}, {"can", can}}, media[0]);
    ::close(media[0]);
}

void RemoteDesktop::fromScreen(const QString &id)
{
    for (;;) {
        auto it = m_conns.find(id);
        if (it == m_conns.end() || it->control < 0) return;
        char buf[4096];
        const ssize_t n = ::recv(it->control, buf, sizeof buf, MSG_DONTWAIT);
        if (n == 0) {
            it->notifier->setEnabled(false);
            return;
        }
        if (n < 0) return;
        const QByteArray packet(buf, int(n));
        const int sp = packet.indexOf(' ');
        const QByteArray kind = sp < 0 ? packet : packet.left(sp);
        const QJsonObject body = QJsonDocument::fromJson(sp < 0 ? QByteArray() : packet.mid(sp + 1)).object();
        const bool using_ = it->state == State::Live && it->can == QLatin1String("use");
        if (kind == "live") {
            qInfo("zirah-shell: remote desktop: the screen goes to %s as H.264 by %s", qPrintable(it->address),
                  qPrintable(body.value(QLatin1String("encoder")).toString()));
            it->screenLive = body.value(QLatin1String("can")).toString() == QLatin1String("use");
            // (the line's "live" for it comes first nearly always, but on another socket)
            forWork(id);
        } else if (kind == "bye") {
            const QString why = body.value(QLatin1String("why")).toString();
            if (it->state == State::Live && why == QLatin1String("app")) {
                // "app" is the screen's word for "the line stopped me", whatever
                // the line's reason. The line's own bye follows at once and says
                // it: a dropped line keeps the session (keep()), anything else
                // ends it. Ended here if that bye doesn't come
                it->lineStopped = true;
                if (!it->timer) {
                    it->timer = new QTimer(this);
                    it->timer->setSingleShot(true);
                    connect(it->timer, &QTimer::timeout, this, [this, id] { gone(id); });
                    it->timer->start(3000);
                }
            } else if (it->state != State::Ending) {
                end(id, why);
            }
        } else if (kind == "view") {
            // (covered: the twin at their window's size; not for see only, as
            // the desktop there is laid out again)
            if (it->state == State::Live && it->can == QLatin1String("use")) m_cover->fit(id, body);
        } else if (kind == "showing") {
            // (the twins its windows show: only those are set to a window's size)
            QStringList twins;
            for (const QJsonValue &v : body.value(QLatin1String("screens")).toArray()) twins << v.toString();
            m_cover->showing(id, twins);
        } else {
            RemoteDesk::fromScreen(id, using_, kind, body, RemoteDesk::answerTo(id, [this](const QString &i) {
                auto c = m_conns.constFind(i);
                return c == m_conns.constEnd() ? -1 : c->control;
            }));
        }
    }
}

void RemoteDesktop::coverQuiet()
{
    // Covered, and one of those covered has this Zirah's sound (remotesound.h:
    // every program plays to "Sound on <computer>", so its own speakers are
    // quiet): the cover says so (RemoteCoverScreen.qml)
    bool quiet = false;
    for (auto c = m_conns.cbegin(); c != m_conns.cend(); ++c)
        if (c->deskOn && c->desk.contains(QLatin1String("sound")) && m_cover->isCovered(c.key())) quiet = true;
    m_cover->setQuiet(quiet);
}

void RemoteDesktop::forWork(const QString &id)
{
    // For work (remotedesk.h): once the line says the person is in and the
    // screen's program says its keyboard is there, with see and use
    auto it = m_conns.find(id);
    if (it == m_conns.end() || it->deskOn || it->state != State::Live || !it->screenLive || it->can != QLatin1String("use")) return;
    it->deskOn = true;
    const RemoteDesk::Answer answer = RemoteDesk::answerTo(id, [this](const QString &i) {
        auto c = m_conns.constFind(i);
        return c == m_conns.constEnd() ? -1 : c->control;
    });
    RemoteDesk::live(id, it->screen ? it->screen->processId() : 0, it->system, it->desk, answer);
    // Its sound (remotesound.h): this Zirah's speakers quiet from now, the sound
    // to the app; only for an app that takes it (an older one, without "sound",
    // leaves the sound here, or it would go nowhere)
    if (it->desk.contains(QLatin1String("sound"))) {
        RemoteSound::instance()->start(id, it->sound, it->name.isEmpty() ? it->address : it->name, answer);
    } else if (it->sound >= 0) {
        ::close(it->sound);
    }
    it->sound = -1;
    coverQuiet();
    // (its own parts off, taken at let-in, or the rules' now: the stricter)
    const QStringList off = remoteparts::offFor(it->off, m_off);
    // (the microphone off by the rules: held off here too, whatever is asked)
    if (off.contains(QLatin1String("mic"))) RemoteSound::instance()->micOff(id);
    // The clipboard both ways (remoteclip.h): text for every app, pictures for
    // those that take them; each way only while the rules let it, none while
    // they turn both off
    const bool copyTo = !remoteparts::copyOff(off, true), copyFrom = !remoteparts::copyOff(off, false);
    if (copyTo || copyFrom) RemoteClip::instance()->start(id, it->clip, copyTo, copyFrom);
    else if (it->clip >= 0) ::close(it->clip);
    it->clip = -1;
    // Files dropped on the app's window (remotefiles.h): the keeper, and the line
    // its socket's other end
    if (it->desk.contains(QLatin1String("files"))) {
        int files[2];
        if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, files) == 0) {
            if (RemoteFiles::instance()->start(id, files[1], it->name.isEmpty() ? it->address : it->name))
                toLine("files", QJsonObject{{"id", id}}, files[0]);
            ::close(files[0]);
        }
    }
    // Printing to the app's computer and Files › Send to it (remoteprint.h): the
    // shell reads the pages and the files, the line its socket's other end
    const bool print = it->desk.contains(QLatin1String("print")), send = it->desk.contains(QLatin1String("send"));
    if (print || send) {
        int out[2];
        if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, out) == 0) {
            RemotePrint::instance()->start(id, out[1], it->name.isEmpty() ? it->address : it->name, print, send);
            toLine("print-out", QJsonObject{{"id", id}}, out[0]);
            ::close(out[0]);
        }
    }
    logParts(id);
}

void RemoteDesktop::logParts(const QString &id)
{
    auto it = m_conns.constFind(id);
    if (it == m_conns.cend()) return;
    QStringList parts;
    if (!remoteparts::copyOff(m_off, true) && !remoteparts::copyOff(m_off, false)) parts << QStringLiteral("copying");
    else if (!remoteparts::copyOff(m_off, false)) parts << QStringLiteral("copying from here");
    else if (!remoteparts::copyOff(m_off, true)) parts << QStringLiteral("copying to here");
    if (it->desk.contains(QLatin1String("files"))) parts << QStringLiteral("files dropped here");
    if (it->desk.contains(QLatin1String("send"))) parts << QStringLiteral("Send to");
    if (it->desk.contains(QLatin1String("print"))) parts << QStringLiteral("printing there");
    if (it->desk.contains(QLatin1String("sound"))) parts << QStringLiteral("sound there");
    if (it->desk.contains(QLatin1String("sound")) && it->desk.contains(QLatin1String("mic"))) parts << QStringLiteral("its microphone when asked");
    if (!m_off.isEmpty()) parts << QStringLiteral("not %1 (the rules)").arg(m_off.join(QStringLiteral(", ")));
    log(QStringLiteral("%1 works here with: %2").arg(whoOf(*it),
                                                     parts.isEmpty() ? QStringLiteral("the screen only") : parts.join(QStringLiteral(", "))),
        QStringLiteral("parts"));
}

void RemoteDesktop::countCopies()
{
    bool any = false;
    for (auto c = m_conns.begin(); c != m_conns.end(); ++c) {
        if (c->state != State::Live && c->state != State::Away) continue;
        const int all = c->copiesIn + c->copiesOut + c->picturesIn + c->picturesOut;
        if (all == c->copiesSaid) continue;
        logCopies(*c, true);
        any = true;
    }
    // (nothing new in five minutes: no timer until the next copy)
    if (!any && m_copyCount) m_copyCount->stop();
}

void RemoteDesktop::logCopies(Conn &c, bool soFar)
{
    if (!c.copiesIn && !c.copiesOut && !c.picturesIn && !c.picturesOut) return;
    c.copiesSaid = c.copiesIn + c.copiesOut + c.picturesIn + c.picturesOut;
    QStringList said;
    const auto n = [](int k, const char *one, const char *many) { return k == 1 ? QString::fromLatin1(one) : QString::fromLatin1(many).arg(k); };
    if (c.copiesIn) said << QStringLiteral("%1 copied here, %2").arg(n(c.copiesIn, "1 text", "%1 texts"), RemoteFiles::sizeText(c.copyBytesIn));
    if (c.copiesOut) said << QStringLiteral("%1 copied there, %2").arg(n(c.copiesOut, "1 text", "%1 texts"), RemoteFiles::sizeText(c.copyBytesOut));
    if (c.picturesIn) said << QStringLiteral("%1 copied here, %2").arg(n(c.picturesIn, "1 picture", "%1 pictures"), RemoteFiles::sizeText(c.pictureBytesIn));
    if (c.picturesOut) said << QStringLiteral("%1 copied there, %2").arg(n(c.picturesOut, "1 picture", "%1 pictures"), RemoteFiles::sizeText(c.pictureBytesOut));
    log((soFar ? QStringLiteral("%1's copies so far in this session: %2") : QStringLiteral("%1's copies in this session: %2")).arg(whoOf(c), said.join(QStringLiteral("; "))),
        QStringLiteral("clipboard"));
}

// ---- the end ---------------------------------------------------------------------

void RemoteDesktop::end(const QString &id, const QString &why)
{
    // The line tells the app why and ends the connection; it says bye then.
    // If it doesn't, it's ended here
    auto it = m_conns.find(id);
    if (it == m_conns.end() || it->state == State::Ending) return;
    if (it->state == State::Away) {
        // (kept for its app: its line is gone already, so it ends here)
        const QString name = whoOf(*it);
        gone(id, why == QLatin1String("stopped")         ? QStringLiteral("%1's kept session was ended at this computer").arg(name)
                 : why == QLatin1String("relay-changed") ? QStringLiteral("%1's kept session ended: the relay setting changed").arg(name)
                 : why == QLatin1String("time-up")       ? QStringLiteral("%1's kept session reached its time limit and ended").arg(name)
                                                         : QStringLiteral("%1's kept session ended (%2)").arg(name, why));
        return;
    }
    const bool wasLive = it->state == State::Live;
    if (it->check) {
        it->check->disconnect(this);
        it->check->kill();
        it->check->deleteLater();
        it->check = nullptr;
    }
    it->state = State::Ending;
    if (it->control >= 0) {
        const QByteArray stop = "stop " + QJsonDocument(QJsonObject{{"why", why}}).toJson(QJsonDocument::Compact);
        ::send(it->control, stop.constData(), size_t(stop.size()), MSG_NOSIGNAL | MSG_DONTWAIT);
    }
    toLine(wasLive || it->screen ? "stop" : "no", QJsonObject{{"id", id}, {"why", why}});
    if (it->timer) it->timer->deleteLater();
    it->timer = new QTimer(this);
    it->timer->setSingleShot(true);
    connect(it->timer, &QTimer::timeout, this, [this, id] { gone(id); });
    it->timer->start(8000);
    if (wasLive) {
        qInfo("zirah-shell: remote desktop: %s disconnected (%s)", qPrintable(it->address), qPrintable(why));
        tellSecurity();
        emit changed();
    }
}

void RemoteDesktop::gone(const QString &id, const QString &said, bool quiet)
{
    auto it = m_conns.find(id);
    if (it == m_conns.end()) return;
    it->secret.fill('\0');
    Conn c = *it;
    m_conns.erase(it);
    c.backHash.fill('\0');
    c.nextHash.fill('\0');
    RemoteDesk::ended(id);
    RemoteSound::instance()->ended(id);
    RemoteClip::instance()->ended(id);
    RemoteFiles::instance()->ended(id);
    RemotePrint::instance()->ended(id);
    if (c.sound >= 0) ::close(c.sound);
    if (c.clip >= 0) ::close(c.clip);
    const bool wasLive = c.state == State::Live || c.state == State::Away;
    logCopies(c);
    // The covered screen: the last of them left, so it's locked again, then uncovered
    const QString cover = m_cover->left(id);
    coverQuiet();
    if (c.timer) c.timer->deleteLater();
    if (c.check) {
        c.check->disconnect(this);
        c.check->kill();
        c.check->deleteLater();
    }
    if (c.notifier) c.notifier->deleteLater();
    if (c.control >= 0) ::close(c.control);
    if (c.screen) letScreenGo(c.screen, this);
    const QString who = whoOf(c);
    if (cover == QLatin1String("locked")) {
        // (Security Center keeps 40 letters, digits and spaces of a line)
        log(QStringLiteral("%1 left (locked again)").arg(who), QStringLiteral("out"));
    }
    if (wasLive) {
        if (!quiet) {
            qInfo("zirah-shell: remote desktop: %s disconnected", qPrintable(c.address));
            // (covered, the last one: "left (locked again)" says it; ended by the
            // password typed on the cover: the cover's own line does)
            if (!said.isEmpty()) log(said, QStringLiteral("out"));
            else if (cover.isEmpty() || cover == QLatin1String("shared"))
                log(c.since > 0 ? QStringLiteral("%1 disconnected, %2 after signing in").arg(who, lasted(now() - c.since)) : QStringLiteral("%1 disconnected").arg(who),
                    QStringLiteral("out"));
        }
        tellSecurity();
        emit changed();
    }
}

void RemoteDesktop::stop(const QString &id) { end(id, QStringLiteral("stopped")); }

void RemoteDesktop::micOff(const QString &id) { RemoteSound::instance()->micOff(id); }

void RemoteDesktop::rulesNow(const QStringList &off)
{
    const QStringList newly = remoteparts::newlyOff(m_off, off);
    m_off = off;
    // (the line offers none of them from now, and stops them for those in)
    if (m_line) toLine("rules", QJsonObject{{"off", QJsonArray::fromStringList(off)}});
    if (newly.isEmpty()) return;
    static const QHash<QString, QString> words = {
        {QStringLiteral("clipboard"), QStringLiteral("copying between the computers")}, {QStringLiteral("copy-from"), QStringLiteral("copying from here")},
        {QStringLiteral("copy-to"), QStringLiteral("copying to here")}, {QStringLiteral("files"), QStringLiteral("files dropped here")},
        {QStringLiteral("send"), QStringLiteral("Send to")}, {QStringLiteral("print"), QStringLiteral("printing there")},
        {QStringLiteral("sound"), QStringLiteral("sound there")}, {QStringLiteral("mic"), QStringLiteral("its microphone")}};
    for (auto c = m_conns.begin(); c != m_conns.end(); ++c) {
        // (one being let in: kept for it, as the line keeps it, and taken at "live")
        if (c->state == State::Letting) c->off = remoteparts::offFor(c->off, off);
        if (c->state != State::Live) continue;
        const QString id = c.key();
        QStringList stopped;
        const bool copyBoth = newly.contains(QLatin1String("clipboard"));
        for (const QString &n : std::as_const(newly)) {
            const bool copying = n == QLatin1String("clipboard") || n == QLatin1String("copy-to") || n == QLatin1String("copy-from");
            // (both ways off: said once, as copying between the computers)
            if (copyBoth && copying && n != QLatin1String("clipboard")) continue;
            if (c->desk.contains(n) || (copying && c->deskOn)) stopped << words.value(n);
        }
        // Each stops here at once (the line drops what still comes of them)
        if (copyBoth) RemoteClip::instance()->ended(id);
        else if (newly.contains(QLatin1String("copy-to")) || newly.contains(QLatin1String("copy-from")))
            RemoteClip::instance()->turnOff(id, newly.contains(QLatin1String("copy-to")), newly.contains(QLatin1String("copy-from")));
        if (newly.contains(QLatin1String("files"))) RemoteFiles::instance()->ended(id);
        if (newly.contains(QLatin1String("print")) || newly.contains(QLatin1String("send")))
            RemotePrint::instance()->limit(id, c->desk.contains(QLatin1String("print")) && !off.contains(QLatin1String("print")),
                                           c->desk.contains(QLatin1String("send")) && !off.contains(QLatin1String("send")));
        if (newly.contains(QLatin1String("sound"))) RemoteSound::instance()->ended(id);
        else if (newly.contains(QLatin1String("mic"))) RemoteSound::instance()->micOff(id);
        c->desk = remoteparts::allowed(c->desk, off);
        c->off = remoteparts::offFor(c->off, off);
        if (!stopped.isEmpty()) {
            const QString who = whoOf(*c);
            log(QStringLiteral("The rules turned off %1 for %2, at once").arg(stopped.join(QStringLiteral(", ")), who), QStringLiteral("parts"));
        }
    }
    coverQuiet();
    tellSecurity();
    emit changed();
}

void RemoteDesktop::stopAll()
{
    for (const QString &id : m_conns.keys())
        if (m_conns.value(id).state == State::Live || m_conns.value(id).state == State::Away) end(id, QStringLiteral("stopped"));
}

// ---- coming back (CONTRACT.md "Coming back") -----------------------------------------

void RemoteDesktop::giveBackKey(const QString &id)
{
    // A one-time key, new each time one is let in: only its SHA-256 stays here
    auto it = m_conns.find(id);
    if (it == m_conns.end() || it->state != State::Live || !it->comeBack) return;
    QByteArray key(32, '\0');
    QRandomGenerator::system()->generate(reinterpret_cast<quint32 *>(key.data()), reinterpret_cast<quint32 *>(key.data() + key.size()));
    // (the key it came back with, if any, still works until the app says it has this one)
    it->nextHash.fill('\0');
    it->nextHash = QCryptographicHash::hash(key, QCryptographicHash::Sha256);
    QByteArray hex = key.toHex();
    key.fill('\0');
    toLine("come-back-key", QJsonObject{{"id", id}, {"seconds", m_keep}}, -1, hex);
    hex.fill('\0');
}

void RemoteDesktop::keep(const QString &id, const QString &why)
{
    // The line dropped: the session here goes on as it was, kept for the app
    // to come back. The screen's program ends (there's nothing to send a
    // picture to); a new one starts when it's back, with a fresh picture
    auto it = m_conns.find(id);
    if (it == m_conns.end()) return;
    it->state = State::Away;
    if (it->notifier) {
        it->notifier->deleteLater();
        it->notifier = nullptr;
    }
    if (it->control >= 0) ::close(it->control);
    it->control = -1;
    if (it->screen) letScreenGo(it->screen, this);
    it->screen = nullptr;
    // For work (remotedesk.h), its parts were its screen's program's: they end
    // with it, as they do at the app (this Zirah's own speakers again, its
    // microphone off, the Mac keys, the clipboard, the file keeper, the
    // printer and Send to gone). Coming back starts them anew, for the new
    // connection, once its screen's program is there (forWork)
    RemoteDesk::ended(id);
    RemoteSound::instance()->ended(id);
    RemoteClip::instance()->ended(id);
    RemoteFiles::instance()->ended(id);
    RemotePrint::instance()->ended(id);
    it = m_conns.find(id);
    if (it == m_conns.end()) return;
    if (it->sound >= 0) ::close(it->sound);
    if (it->clip >= 0) ::close(it->clip);
    it->sound = it->clip = -1;
    it->deskOn = it->screenLive = false;
    it->desk.clear();
    coverQuiet();
    const QString name = whoOf(*it);
    armKept(id, m_keep);
    if (why == QLatin1String("service-away")) {
        qInfo("zirah-shell: remote desktop: %s's line was let go while the security service starts again: kept for %d s", qPrintable(it->address), m_keep);
        log(QStringLiteral("%1's session is kept for %2 while this computer's security service starts again").arg(name, keptFor(m_keep)), QStringLiteral("dropped"));
    } else {
        qInfo("zirah-shell: remote desktop: %s's line dropped (%s): kept for %d s", qPrintable(it->address), qPrintable(why), m_keep);
        log(QStringLiteral("%1's line dropped; the session is kept for %2 for it to come back").arg(name, keptFor(m_keep)), QStringLiteral("dropped"));
    }
    tellSecurity();
    emit changed();
}

void RemoteDesktop::armKept(const QString &id, qint64 seconds)
{
    // Kept for SECONDS from now (keep(), or a shorter time chosen since)
    auto it = m_conns.find(id);
    if (it == m_conns.end() || it->state != State::Away) return;
    it->awayUntil = now() + seconds;
    if (it->timer) it->timer->deleteLater();
    it->timer = new QTimer(this);
    it->timer->setSingleShot(true);
    const QString name = whoOf(*it);
    connect(it->timer, &QTimer::timeout, this, [this, id, name, kept = keptFor(int(seconds))] {
        gone(id, QStringLiteral("%1 didn't come back within %2; its session ended").arg(name, kept));
    });
    it->timer->start(int(seconds * 1000));
    if (seconds < m_keep) {
        tellSecurity();
        emit changed();
    }
}

// ---- long days (CONTRACT.md "Long days") -----------------------------------------------

void RemoteDesktop::limits()
{
    // Each session past its owner's limit ends (its app says why: END
    // "time-up"; one kept for its app just ends); then the timer waits for the
    // next one's end, and with no limit there's no timer at all
    const qint64 t = now();
    qint64 next = 0;
    for (const QString &id : m_conns.keys()) {
        const auto c = m_conns.constFind(id);
        if (c == m_conns.cend() || !c->endsAt || (c->state != State::Live && c->state != State::Away)) continue;
        if (c->endsAt <= t) {
            if (c->state == State::Live) {
                const QString name = whoOf(*c);
                qInfo("zirah-shell: remote desktop: %s (%s) reached the session limit", qPrintable(c->name), qPrintable(c->address));
                log(QStringLiteral("%1's session reached its time limit and ended, %2 after signing in").arg(name, lasted(t - c->since)), QStringLiteral("out"));
            }
            end(id, QStringLiteral("time-up"));
            continue;
        }
        if (!next || c->endsAt < next) next = c->endsAt;
    }
    if (!next) {
        if (m_limit) m_limit->stop();
        return;
    }
    if (!m_limit) {
        m_limit = new QTimer(this);
        m_limit->setSingleShot(true);
        m_limit->setTimerType(Qt::VeryCoarseTimer);   // (to the second: no wake-ups in between)
        connect(m_limit, &QTimer::timeout, this, &RemoteDesktop::limits);
    }
    m_limit->start(int(std::min<qint64>(next - t, 24 * 3600) * 1000) + 500);
}

void RemoteDesktop::tellEnds(const QString &id)
{
    // The app shows it (a chip in its last 15 minutes); 0: the session doesn't end
    const auto c = m_conns.constFind(id);
    if (c == m_conns.cend() || c->state != State::Live) return;
    toLine("ends", QJsonObject{{"id", id}, {"in", c->endsAt ? std::max<qint64>(c->endsAt - now(), 0) : 0}});
}

void RemoteDesktop::comeBack(const QString &id, QByteArray &keyHex, bool leave)
{
    QByteArray key = QByteArray::fromHex(keyHex);
    keyHex.fill('\0');
    QByteArray hash = key.size() == 32 ? QCryptographicHash::hash(key, QCryptographicHash::Sha256) : QByteArray();
    key.fill('\0');
    // (this copy wiped on the way out; the one kept below stays where it's kept)
    struct Wipe {
        QByteArray &b;
        ~Wipe() { b.fill('\0'); }
    } wipe{hash};
    auto it = m_conns.find(id);
    if (it == m_conns.end() || it->state != State::SigningIn) return;
    // (to a line that's leaving for the next one, lineAwayForService: not
    // taken over here, or it would end as this line goes; closed with no word,
    // a dropped line, the app comes back to the next one, its session kept)
    if (m_lineLeaving) {
        qInfo("zirah-shell: remote desktop: %s came back as its line was leaving; it comes back to the next one", qPrintable(it->address));
        toLine("stop", QJsonObject{{"id", id}, {"why", QString()}});
        return;
    }
    // Only from the same paired app, only while the session is kept (or
    // still live here: the app may notice a drop first)
    QString from;
    const qint64 t = now();
    for (auto c = m_conns.cbegin(); c != m_conns.cend(); ++c)
        if (c.key() != id && c->key == it->key && (c->state == State::Live || (c->state == State::Away && c->awayUntil >= t))
            && (sameBytes(c->backHash, hash) || sameBytes(c->nextHash, hash)))
            from = c.key();
    if (from.isEmpty()) {
        // An old key (the time ran out, or this computer restarted): the password then, on this connection
        qInfo("zirah-shell: remote desktop: %s came back with a key that's no longer kept", qPrintable(it->address));
        toLine("come-back-result", QJsonObject{{"id", id}, {"ok", false}, {"why", "gone"}});
        return;
    }
    // (what's taken over, not the keys: those stay in one place, wiped by gone())
    const Conn &o = m_conns[from];
    const bool wasLive = o.state == State::Live;
    const qint64 since = o.since, endsAt = o.endsAt;
    const bool passed = o.passedSecond;
    // (past its owner's limit: the password again, as a new session)
    if (endsAt && endsAt <= now()) {
        if (wasLive) toLine("stop", QJsonObject{{"id", from}, {"why", "time-up"}});
        gone(from, QStringLiteral("%1's kept session reached its time limit and ended").arg(whoOf(o)));
        toLine("come-back-result", QJsonObject{{"id", id}, {"ok", false}, {"why", "gone"}});
        return;
    }
    // (a second step asked since it signed in, which it didn't pass: the
    // password and the numbers then, as for a session no longer kept)
    if (!passed && needsSecondStep(o.key)) {
        const QString who = whoOf(o);
        if (wasLive) toLine("stop", QJsonObject{{"id", from}, {"why", "second-step"}});
        gone(from, QStringLiteral("%1's kept session ended: a second step is asked now, so it signs in again").arg(who));
        toLine("come-back-result", QJsonObject{{"id", id}, {"ok", false}, {"why", "gone"}});
        return;
    }
    const QString can = o.can, name = whoOf(o);
    // Its line, if the line here hasn't seen the drop yet, ends without a word to the app
    if (wasLive) toLine("stop", QJsonObject{{"id", from}, {"why", "came-back"}});
    if (leave) {
        gone(from, QStringLiteral("%1 left; its kept session ended").arg(name));
        toLine("come-back-result", QJsonObject{{"id", id}, {"ok", false}, {"why", "left"}});
        return;
    }
    // Covered for them: covered still, for this connection now (or the cover
    // would lock the screen again as the kept one goes, and uncover it)
    m_cover->carry(from, id);
    gone(from, QString(), true);
    it = m_conns.find(id);
    if (it == m_conns.end()) return;
    it->cameBack = true;
    it->since = since;
    it->endsAt = endsAt;
    it->passedSecond = passed;
    // The app has this key until it says it has the next one (a drop before then: this one again)
    it->backHash = hash;
    qInfo("zirah-shell: remote desktop: %s (%s) is coming back", qPrintable(it->name), qPrintable(it->address));
    toLine("come-back-result", QJsonObject{{"id", id}, {"ok", true}});
    // As before, never more than it may now (the app's pairing, Control Panel)
    letIn(id, can);
}

// ---- the security service --------------------------------------------------------

void RemoteDesktop::tellSecurity()
{
    // Control Panel and Security Center show the key's print and who is connected
    // (and which paired app each one is: one unused for 6 months is forgotten)
    // (a session kept for its app to come back is listed apart: nobody sees the screen through it now)
    QJsonArray sessions, away;
    for (const Conn &c : std::as_const(m_conns)) {
        if (c.state != State::Live && c.state != State::Away) continue;
        QString ed;
        for (const QJsonValue &v : m_apps)
            if (keyIdOf(v.toObject().value(QLatin1String("ed25519")).toString()) == c.key) ed = v.toObject().value(QLatin1String("ed25519")).toString();
        QJsonObject o{{"name", c.name}, {"system", c.system}, {"address", c.address}, {"since", c.since}, {"can", c.can}, {"key", ed}};
        if (c.state == State::Away) {
            o.insert(QStringLiteral("until"), c.awayUntil);
            away.append(o);
        } else {
            sessions.append(o);
        }
    }
    QJsonObject state{{"print", m_on ? m_print : QString()}, {"sessions", sessions}, {"away", away}};
    // (why the door couldn't open, while it's wanted and not open)
    if (m_wanted && !m_on && !m_trouble.isEmpty()) state.insert(QStringLiteral("trouble"), m_trouble);
    // (and whether it's stopped for now, as linestops says, not starting again)
    if (m_wanted && !m_on && m_stopped) state.insert(QStringLiteral("stopped"), true);
    // (the link to the relay, as the line said, and which relay that is)
    const QJsonObject relay = remoterelay::forSecurity(m_relayLink, m_relay);
    if (!relay.isEmpty()) state.insert(QStringLiteral("relay"), relay);
    QDBusMessage m = security(QStringLiteral("RemoteDoorState"));
    m << QString::fromUtf8(QJsonDocument(state).toJson(QJsonDocument::Compact));
    QDBusConnection::systemBus().asyncCall(m);
}

void RemoteDesktop::log(const QString &text, const QString &kind)
{
    // (the same words at most once a minute: someone knocking over and over
    // isn't a page of lines; what went across is counted each time)
    if (kind == QLatin1String("door") || kind == QLatin1String("refused")) {
        if (m_logged.value(text) > now() - 60) return;
        m_logged.insert(text, now());
        if (m_logged.size() > 64) m_logged.clear();
    }
    // (with what it's about, for the company's log: the security service's remotelog.h)
    QDBusMessage m = security(QStringLiteral("RemoteDoorLogAs"));
    m << kind << text;
    QDBusConnection::systemBus().asyncCall(m);
}
