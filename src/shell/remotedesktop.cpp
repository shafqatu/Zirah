#include "remotedesktop.h"
#include "remoteclip.h"
#include "remotedesk.h"
#include "remotefiles.h"
#include "remoteprint.h"
#include "remotesound.h"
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
#include <QProcess>
#include <QQmlEngine>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>

#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>

namespace {
RemoteDesktop *s_instance = nullptr;
constexpr quint16 kPort = 4741;                // UDP (src/remote/line/src/lib.rs PORT)
constexpr int kAskSeconds = 30;               // the Pair question
constexpr int kTriesEach = 3, kTriesAll = 5;   // wrong passwords: in one connection, from one address in ten minutes
constexpr int kMostWaiting = 3, kMostLive = 4;
const QString kSeal = QStringLiteral("/usr/libexec/zirah-seal");
const QString kScreen = QStringLiteral("/usr/libexec/zirah-remote-desktop");
const QString kCheck = QStringLiteral("/usr/libexec/zirah/zirah-remote-desktop-check");
const QString kService = QStringLiteral("org.zirah.Security");
const QString kPath = QStringLiteral("/org/zirah/Security");
const QString kInterface = QStringLiteral("org.zirah.Security1");

qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

QDBusMessage security(const QString &name) { return QDBusMessage::createMethodCall(kService, kPath, kInterface, name); }

void prune(QList<qint64> &times)
{
    times.erase(std::remove_if(times.begin(), times.end(), [](qint64 t) { return now() - t > 600; }), times.end());
}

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
    return {};
}
}   // namespace

RemoteDesktop::RemoteDesktop(QObject *parent) : QObject(parent)
{
    s_instance = this;
    // The security service keeps what Control Panel shows (the key's print, who is
    // in) only in memory: when it starts again (an update, a crash), it's told again
    auto *w = new QDBusServiceWatcher(kService, QDBusConnection::systemBus(), QDBusServiceWatcher::WatchForRegistration, this);
    connect(w, &QDBusServiceWatcher::serviceRegistered, this, [this] {
        if (m_on) tellSecurity();
    });
    // The other computer's microphone, on or off here: the top bar shows it
    connect(RemoteSound::instance(), &RemoteSound::changed, this, &RemoteDesktop::changed);
    // (Files asks it which computers files may be sent to: there from the start)
    RemotePrint::instance();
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
        if (it->state != State::Live) continue;
        const QString who = it->name.isEmpty() ? it->address : it->name + QStringLiteral(" · ") + it->address;
        out.append(QVariantMap{{QStringLiteral("id"), it.key()}, {QStringLiteral("address"), who},
                               {QStringLiteral("since"), it->since}, {QStringLiteral("can"), it->can},
                               {QStringLiteral("name"), it->name.isEmpty() ? it->address : it->name},
                               {QStringLiteral("mic"), RemoteSound::instance()->micOn(it.key())}});
    }
    return out;
}

void RemoteDesktop::apply(const QVariantMap &remote)
{
    const QVariantMap d = remote.value(QStringLiteral("desktop")).toMap();
    const bool on = d.value(QStringLiteral("on")).toBool() && d.value(QStringLiteral("ownerUid")).toUInt() == getuid();
    m_can = d.value(QStringLiteral("can")).toString() == QLatin1String("see") ? QStringLiteral("see") : QStringLiteral("use");
    m_network = remote.value(QStringLiteral("network")).toString();
    if (on) m_until = d.value(QStringLiteral("until")).toLongLong();

    if (on && !m_wanted) {
        m_wanted = true;
        m_lineStarts.clear();
        fetchDoor(true);
    } else if (!on && m_wanted) {
        m_wanted = false;
        // (at the time chosen, or turned off)
        stopLine(m_until > 0 && now() >= m_until - 5 ? QStringLiteral("time") : QStringLiteral("off"), false);
    }
    if (!on) return;

    // The paired apps changed (Forget, see or use, a new one): the line hears at once
    QStringList seen;
    for (const QVariant &v : d.value(QStringLiteral("apps")).toList()) {
        const QVariantMap a = v.toMap();
        seen << a.value(QStringLiteral("key")).toString() + u':' + a.value(QStringLiteral("may")).toString();
    }
    const QString appsSeen = seen.join(u',');
    if (appsSeen != m_appsSeen) {
        m_appsSeen = appsSeen;
        if (m_line) fetchDoor(false);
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
            if (!m_wanted || m_line) return;
            QByteArray keys = door.value(QLatin1String("keys")).toString().toUtf8();
            door = {};
            startLine(keys);
            keys.fill('\0');
            return;
        }
        // Forgotten apps are let go; apps that may now only see stop using
        toLine("peers", QJsonObject{{"peers", peers()}});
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
        out.append(QJsonObject{{"ed25519", a.value(QLatin1String("ed25519"))}, {"mldsa", a.value(QLatin1String("mldsa"))},
                               {"name", a.value(QLatin1String("name"))}, {"system", a.value(QLatin1String("system"))},
                               {"may", a.value(QLatin1String("may"))}});
    }
    return out;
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

void RemoteDesktop::startLine(const QByteArray &keys)
{
    // (started again if it stops by itself, but not over and over)
    prune(m_lineStarts);
    if (m_lineStarts.size() >= 5) {
        qWarning("zirah-shell: remote desktop: its line stopped 5 times in ten minutes; it stays off until it's turned on again");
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
    connect(m_line, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        qWarning("zirah-shell: remote desktop: %s isn't there", qPrintable(kSeal));
        QTimer::singleShot(0, this, [this] { lineGone(); });
    });
    m_lineNotifier = new QSocketNotifier(qintptr(m_lineFd), QSocketNotifier::Read, this);
    connect(m_lineNotifier, &QSocketNotifier::activated, this, [this] { fromLine(); });
    m_line->start(kSeal, {QStringLiteral("remote-line"), QStringLiteral("--")});
    ::close(theirs);

    QString name = QSysInfo::machineHostName();
    if (name.isEmpty()) name = QStringLiteral("Zirah");
    const ShellController *shell = ShellController::instance();
    // (announced on this network only while pairing is open: apps find it then by its name)
    QByteArray start = "start " + QJsonDocument(QJsonObject{{"keys", QString::fromUtf8(keys)}, {"port", kPort}, {"name", name},
                                                            {"look", shell ? shell->themeName() : QString()}, {"announce", true},
                                                            {"peers", peers()}}).toJson(QJsonDocument::Compact);
    sendPacket(m_lineFd, start, -1);
    start.fill('\0');
    qInfo("zirah-shell: remote desktop: starting Zirah Remote's line (UDP %d)", kPort);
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
        QProcess *line = m_line;
        m_line = nullptr;
        line->disconnect(this);
        if (m_lineNotifier) m_lineNotifier->deleteLater();
        m_lineNotifier = nullptr;
        if (m_lineFd >= 0) ::close(m_lineFd);   // (it stops when its stdin closes)
        m_lineFd = -1;
        if (atOnce) {
            line->kill();
            line->waitForFinished(500);
            line->deleteLater();
        } else {
            QTimer::singleShot(3000, line, [line] { line->kill(); });
            connect(line, &QProcess::finished, line, &QObject::deleteLater);
        }
    }
    m_print.clear();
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
    m_line->deleteLater();
    m_line = nullptr;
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
    for (const QString &id : m_conns.keys()) gone(id);
    if (was) emit changed();
    // Again in a few seconds, while it's still on (the pairing, if open, then too)
    if (m_wanted) QTimer::singleShot(5000, this, [this] {
        if (m_wanted && !m_line) fetchDoor(true);
    });
}

bool RemoteDesktop::toLine(const char *kind, const QJsonObject &body, int fd)
{
    if (m_lineFd < 0) return false;
    QByteArray packet = QByteArray(kind) + ' ' + QJsonDocument(body).toJson(QJsonDocument::Compact);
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
        m_print = body.value(QLatin1String("print")).toString();
        qInfo("zirah-shell: remote desktop is on, UDP %d, key %s", body.value(QLatin1String("port")).toInt(), qPrintable(m_print));
        tellSecurity();
        if (m_pairUntil > now()) openPairing();
        emit changed();
    } else if (kind == "refused") {
        const QString why = refusedWords(body.value(QLatin1String("why")).toString());
        const QString address = body.value(QLatin1String("address")).toString();
        if (!why.isEmpty()) log(QStringLiteral("from %1, %2").arg(address, why));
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
    } else if (kind == "hello") {
        hello(body);
    } else if (kind == "password") {
        auto it = m_conns.find(id);
        if (it != m_conns.end() && it->state == State::SigningIn) checkPassword(id, rest);
    } else if (kind == "live") {
        auto it = m_conns.find(id);
        if (it == m_conns.end() || it->state != State::Letting) return;
        it->state = State::Live;
        it->since = now();
        for (const QJsonValue &v : body.value(QLatin1String("desk")).toArray())
            if (v.isString() && it->desk.size() < 16) it->desk.append(v.toString().left(32));
        qInfo("zirah-shell: remote desktop: %s (%s) connected (%s; %s, %s)", qPrintable(it->name), qPrintable(it->address),
              it->can == QLatin1String("see") ? "can see the screen" : "can see and use the screen",
              qPrintable(body.value(QLatin1String("group")).toString()), qPrintable(body.value(QLatin1String("cipher")).toString()));
        log(QStringLiteral("%1 (%2) connected from %3; %4").arg(it->name, it->system, it->address,
                                                                 it->can == QLatin1String("see") ? QStringLiteral("it can see the screen")
                                                                                                 : QStringLiteral("it can see and use the screen")));
        tellSecurity();
        emit changed();
        forWork(id);
    } else if (kind == "bye") {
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

bool RemoteDesktop::ignored(const QString &address)
{
    // Too many wrong passwords: ignored for ten minutes
    if (m_blocked.value(address) > now()) return true;
    m_blocked.remove(address);
    return false;
}

void RemoteDesktop::hello(const QJsonObject &body)
{
    // A paired app, sealed and proven, at the door: next its password
    const QString id = body.value(QLatin1String("id")).toString();
    // (one at a time from each computer)
    const QString host = body.value(QLatin1String("address")).toString();
    int waiting = 0, live = 0;
    bool fromThere = false;
    for (const Conn &c : std::as_const(m_conns)) {
        if (c.state == State::Live) ++live;
        else if (c.state != State::Ending) {
            ++waiting;
            fromThere |= c.address == host;
        }
    }
    const QString key = body.value(QLatin1String("key")).toString();
    const QString may = mayOf(key);
    if (id.isEmpty() || m_conns.contains(id)) return;
    if (!m_on || may.isEmpty() || ignored(host) || fromThere || waiting >= kMostWaiting || live >= kMostLive) {
        toLine("no", QJsonObject{{"id", id}, {"why", may.isEmpty() ? QStringLiteral("forgotten") : QStringLiteral("busy")}});
        return;
    }
    Conn c;
    c.address = host;
    c.name = plainName(body.value(QLatin1String("name")).toString());
    c.system = systemName(body.value(QLatin1String("system")).toString());
    c.key = key;
    c.may = may;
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
        m_wrong.remove(it->address);
        toLine("password-result", QJsonObject{{"id", id}, {"ok", true}, {"left", 0}});
        // A paired app's key skips the question on this screen (decided on the
        // boards): the password each time, Screen shared and Stop stand
        letIn(id, m_can);
        return;
    }
    ++it->wrong;
    QList<qint64> &all = m_wrong[it->address];
    prune(all);
    all.append(now());
    const int left = std::max(0, std::min(kTriesEach - it->wrong, kTriesAll - int(all.size())));
    qInfo("zirah-shell: remote desktop: %s typed a wrong password (%d more tries)", qPrintable(it->address), left);
    toLine("password-result", QJsonObject{{"id", id}, {"ok", false}, {"left", left}});
    if (left <= 0) {
        log(QStringLiteral("%1 (%2) typed a wrong password too many times; that address is ignored for ten minutes").arg(it->name, it->address));
        m_blocked.insert(it->address, now() + 600);
        m_wrong.remove(it->address);
        it->state = State::Ending;   // (the line ends it: "too-many")
        return;
    }
    it->state = State::SigningIn;
}

QStringList RemoteDesktop::screenArgs(const QString &can) const
{
    // (Control Panel › Keyboard's first layout: keys come as key codes and become this computer's letters)
    const QString layout = firstOf(inputOption(QStringLiteral("input/xkb_layout")));
    const QString variant = firstOf(inputOption(QStringLiteral("input/xkb_variant")));
    return {QStringLiteral("--can"), can, QStringLiteral("--layout"), layout.isEmpty() ? QStringLiteral("us") : layout,
            QStringLiteral("--variant"), variant, QStringLiteral("--xkb-options"), inputOption(QStringLiteral("input/xkb_options"))};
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
        // The screen's program ended: so does the connection
        if (c->state != State::Ending) end(id, QStringLiteral("screen"));
    });
    connect(it->screen, &QProcess::errorOccurred, this, [this, id](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        qWarning("zirah-shell: remote desktop: %s isn't there", qPrintable(kScreen));
        QTimer::singleShot(0, this, [this, id] { end(id, QStringLiteral("error")); });
    });
    it->notifier = new QSocketNotifier(qintptr(it->control), QSocketNotifier::Read, this);
    connect(it->notifier, &QSocketNotifier::activated, this, [this, id] { fromScreen(id); });
    QProcess *screen = it->screen;
    screen->start(kScreen, screenArgs(can));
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
            if (it->state != State::Ending) end(id, body.value(QLatin1String("why")).toString());
        } else {
            RemoteDesk::fromScreen(id, using_, kind, body, RemoteDesk::answerTo(id, [this](const QString &i) {
                auto c = m_conns.constFind(i);
                return c == m_conns.constEnd() ? -1 : c->control;
            }));
        }
    }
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
    // The clipboard both ways (remoteclip.h): text for every app, pictures for those that take them
    RemoteClip::instance()->start(id, it->clip);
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
}

// ---- the end ---------------------------------------------------------------------

void RemoteDesktop::end(const QString &id, const QString &why)
{
    // The line tells the app why and ends the connection; it says bye then.
    // If it doesn't, it's ended here
    auto it = m_conns.find(id);
    if (it == m_conns.end() || it->state == State::Ending) return;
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

void RemoteDesktop::gone(const QString &id)
{
    auto it = m_conns.find(id);
    if (it == m_conns.end()) return;
    const Conn c = *it;
    m_conns.erase(it);
    RemoteDesk::ended(id);
    RemoteSound::instance()->ended(id);
    RemoteClip::instance()->ended(id);
    RemoteFiles::instance()->ended(id);
    RemotePrint::instance()->ended(id);
    if (c.sound >= 0) ::close(c.sound);
    if (c.clip >= 0) ::close(c.clip);
    const bool wasLive = c.state == State::Live;
    if (c.timer) c.timer->deleteLater();
    if (c.check) {
        c.check->disconnect(this);
        c.check->kill();
        c.check->deleteLater();
    }
    if (c.notifier) c.notifier->deleteLater();
    if (c.control >= 0) ::close(c.control);
    if (c.screen) {
        c.screen->disconnect(this);
        if (c.screen->state() != QProcess::NotRunning) {
            // (its line closed: it ends by itself; else in two seconds)
            QProcess *screen = c.screen;
            QTimer::singleShot(2000, screen, [screen] { screen->kill(); });
            connect(screen, &QProcess::finished, screen, &QObject::deleteLater);
        } else {
            c.screen->deleteLater();
        }
    }
    if (wasLive) {
        qInfo("zirah-shell: remote desktop: %s disconnected", qPrintable(c.address));
        log(QStringLiteral("%1 disconnected").arg(c.name.isEmpty() ? c.address : c.name));
        tellSecurity();
        emit changed();
    }
}

void RemoteDesktop::stop(const QString &id) { end(id, QStringLiteral("stopped")); }

void RemoteDesktop::micOff(const QString &id) { RemoteSound::instance()->micOff(id); }

void RemoteDesktop::stopAll()
{
    for (const QString &id : m_conns.keys())
        if (m_conns.value(id).state == State::Live) end(id, QStringLiteral("stopped"));
}

// ---- the security service --------------------------------------------------------

void RemoteDesktop::tellSecurity()
{
    // Control Panel and Security Center show the key's print and who is connected
    // (and which paired app each one is: one unused for 6 months is forgotten)
    QJsonArray sessions;
    for (const Conn &c : std::as_const(m_conns)) {
        if (c.state != State::Live) continue;
        QString ed;
        for (const QJsonValue &v : m_apps)
            if (keyIdOf(v.toObject().value(QLatin1String("ed25519")).toString()) == c.key) ed = v.toObject().value(QLatin1String("ed25519")).toString();
        sessions.append(QJsonObject{{"name", c.name}, {"system", c.system}, {"address", c.address}, {"since", c.since}, {"can", c.can}, {"key", ed}});
    }
    QDBusMessage m = security(QStringLiteral("RemoteDoorState"));
    m << QString::fromUtf8(QJsonDocument(QJsonObject{{"print", m_on ? m_print : QString()}, {"sessions", sessions}}).toJson(QJsonDocument::Compact));
    QDBusConnection::systemBus().asyncCall(m);
}

void RemoteDesktop::log(const QString &text)
{
    // (the same words at most once a minute: someone knocking over and over isn't a page of lines)
    if (m_logged.value(text) > now() - 60) return;
    m_logged.insert(text, now());
    if (m_logged.size() > 64) m_logged.clear();
    QDBusMessage m = security(QStringLiteral("RemoteDoorLog"));
    m << text;
    QDBusConnection::systemBus().asyncCall(m);
}
