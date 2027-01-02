// SPDX-License-Identifier: GPL-3.0-or-later
#include "service.h"
// (Lend it safely's own word on who is lent this computer: header-only)
#include "../lend/service/plan.h"
#include "camerastrict.h"
#include "incominggone.h"
#include "linerules.h"
#include "logfence.h"
#include "localnet.h"
#include "ludodoor.h"
#include "netfilter.h"
#include "onlykeyboard.h"
#include "socketpids.h"
#include "tools.h"
#include "../common/devboard.h"
#include "../common/passwordwait.h"
#include "../common/buscaller.h"
#include "../common/protectedcaller.h"
#include "../keyring/secure.h"
#include "../capture/trust.hpp"

#include <QRegularExpression>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QProcess>
#include <QSaveFile>
#include <QSocketNotifier>
#include <QUuid>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/netfilter/nfnetlink.h>
#include <linux/netlink.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

namespace {

const QString kRules = QStringLiteral("/etc/opensnitchd/rules");
const QString kState = QStringLiteral("/var/lib/zirah-security");
const QString kSocket = QStringLiteral("/run/zirah-security/opensnitch.sock");
const QString kResolved = QStringLiteral("/etc/systemd/resolved.conf.d/60-zirah-security.conf");
const QString kBlocklists = QStringLiteral("/usr/share/zirah/blocklists");
const QString kIdle = QStringLiteral("/etc/xdg/swayidle/config");
constexpr int kAskSeconds = 24;
// Zirah Scan's helper for scanners and phone scanning (src/scan/helper), and
// its names while scanning was part of Zirah PDF, then of Zirah Reader (answers
// given then are moved at start)
const QString kPhoneHelper = QStringLiteral("/usr/bin/zirah-scan-helper");
const QStringList kOldPhoneHelpers{QStringLiteral("/usr/bin/zirah-pdf-scanhelper"), QStringLiteral("/usr/bin/zirah-reader-scanhelper")};
const QString kPhoneKey = QStringLiteral("phone-scanning:");   // + uid, its row in Security Center
// Nearby Share (src/nearby): its background service's door, LocalSend's port
const QString kNearbyProgram = QStringLiteral("/usr/bin/zirah-nearby");
// Cast (src/cast): the TV fetches the picture from it, a Miracast display calls its RTSP server
const QString kCastProgram = QStringLiteral("/usr/bin/zirah-cast");
constexpr quint16 kNearbyPort = 53317;
// Help from a friend (src/friend/CONTRACT.md): the line between the two computers
const QString kFriendLine = QStringLiteral("/usr/libexec/zirah/zirah-friend-line");
// Zirah Remote (src/remote/CONTRACT.md): the line the shell starts while remote desktop is on
const QString kRemoteLine = QStringLiteral("/usr/libexec/zirah/zirah-remote-line");
constexpr quint16 kFriendPort = 53319;
// Ludo (src/ludo): its door while it hosts a game, and its Games nearby (ludodoor.h)
const QString kLudoProgram = QStringLiteral("/usr/bin/zirah-ludo");
// Zirah Phone (src/phone): the engine that listens for phones (KDE Connect), and
// the bridge that may open its door elsewhere; the phones' own hotspots said yes to
const QString kPhoneEngine = QStringLiteral("/usr/libexec/zirah-phone-engine");
const QString kPhoneBridge = QStringLiteral("/usr/libexec/zirah-phone-bridge");
const QString kPhoneHotspots = QStringLiteral("/var/lib/zirah-security/phone-hotspots.json");
// Where Zirah Remote's relay is, in a file 0.9.13 never writes (RemoteAccess::whereSaved)
const QString kRelayWhere = QStringLiteral("/var/lib/zirah-security/relay-where.json");

qint64 now() { return QDateTime::currentSecsSinceEpoch(); }
// Seconds that only go by while the computer is awake: a corrected clock or a
// night asleep doesn't count (never below 1000, so 0 stays "not yet")
qint64 awake()
{
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return 1000 + qint64(t.tv_sec);
}

QString compact(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
QString compact(const QJsonArray &a) { return QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)); }

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

// The engine (opensnitchd) reloads a rule only when its .json file is written
// to (fsnotify Write); a file renamed into place goes unnoticed until it
// restarts. So rule files are written in place, in one write.
void writeRuleFile(const QString &path, const QJsonDocument &doc)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(doc.toJson(QJsonDocument::Compact));
    f.close();
}

// False when it couldn't be written (the file as it was stays)
bool writeJson(const QString &path, const QJsonDocument &doc)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const QByteArray bytes = doc.toJson(QJsonDocument::Compact);
    if (f.write(bytes) != bytes.size()) {
        f.cancelWriting();
        return false;
    }
    if (!f.commit()) return false;
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

QString shortHash(const QString &s)
{
    return QString::fromLatin1(QCryptographicHash::hash(s.toUtf8(), QCryptographicHash::Sha256).toHex().left(12));
}

QString fileHash(const QString &path)
{
    // Scripts are the person's files, anywhere: only a plain file is read,
    // never a pipe named like one, which would stop the service waiting
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) return {};
    struct stat st{};
    QFile f;
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || !f.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return {};
    }
    QCryptographicHash h(QCryptographicHash::Sha256);
    h.addData(&f);
    return QString::fromLatin1(h.result().toHex());
}

QJsonObject simple(const QString &operand, const QString &data)
{
    return QJsonObject{{"type", "simple"}, {"operand", operand}, {"sensitive", false}, {"data", data}, {"list", QJsonValue::Null}};
}

// A port in plain words
QString portWords(quint16 port, const QString &proto)
{
    switch (port) {
    case 443: case 8443: return proto == QLatin1String("udp") ? QStringLiteral("secure web (fast)") : QStringLiteral("secure web");
    case 80: case 8080: return QStringLiteral("web");
    case 53: return QStringLiteral("names (DNS)");
    case 853: return QStringLiteral("secure names");
    case 123: return QStringLiteral("time");
    case 993: case 995: case 465: case 587: return QStringLiteral("secure mail");
    case 143: case 110: case 25: return QStringLiteral("mail");
    case 22: return QStringLiteral("remote login");
    case 3478: case 19302: return QStringLiteral("calls");
    default: return QStringLiteral("port %1").arg(port);
    }
}

// The engine's rule name says why a connection was let through or not
QString whyOf(const QString &rule, const QString &action)
{
    if (rule == QLatin1String("zirah-answer") || rule.startsWith(QLatin1String("500-zirah-")) || rule.startsWith(QLatin1String("400-zirah-"))
        || rule.startsWith(QLatin1String("050-zirah-")))
        return QStringLiteral("you");
    if (rule.startsWith(QLatin1String("100-zirah-builtin"))) return QStringLiteral("builtin");
    if (rule.startsWith(QLatin1String("010-zirah-system"))) return QStringLiteral("system");
    if (const QLatin1String pre("000-zirah-list-"); rule.startsWith(pre)) return QStringLiteral("list:") + rule.mid(pre.size());
    // The cloud engine's walls (CloudHosts): its drives' servers, nothing else
    if (rule.contains(QLatin1String("-fxclouds-"))) return QStringLiteral("clouds");
    // A child this computer is lent to: only the sites ticked (src/lend writes these two)
    if (rule.contains(QLatin1String("-zirah-lend-"))) return QStringLiteral("lend");
    if (rule.isEmpty()) return action == QLatin1String("allow") ? QStringLiteral("you") : QStringLiteral("noanswer");
    return QStringLiteral("you");
}

Traffic::Connection toTraffic(const snitch::Connection &c)
{
    return Traffic::Connection{c.proto, c.srcIp, c.dstIp, c.host, c.srcPort, c.dstPort};
}

// Containers' answers are kept by this service, not the engine (decide()):
// each connection of a container asks, so the rules are read at most once
// a second; decide() makes the next ask read them again
qint64 g_keptAt = 0;
QList<QJsonObject> g_kept;

// What the person said about this container for this connection: a block
// wins, as in the engine; "" when they haven't said
QString keptAnswer(const QList<QJsonObject> &rules, const Identity &who, const snitch::Connection &c)
{
    bool allow = false;
    for (const QJsonObject &r : rules) {
        const QJsonObject m = r.value(QLatin1String("meta")).toObject();
        if (m.value(QLatin1String("key")).toString() != who.key || uint(m.value(QLatin1String("uid")).toInteger()) != who.uid) continue;
        if (m.value(QLatin1String("changed")).toBool()) continue;
        const qint64 pid = m.value(QLatin1String("pid")).toInteger();
        if (pid > 0 && pid != qint64(c.pid)) continue;
        const QString host = m.value(QLatin1String("host")).toString();
        if (m.value(QLatin1String("scope")).toString() == QLatin1String("site") && host != c.host && host != c.dstIp) continue;
        const QString verdict = m.value(QLatin1String("verdict")).toString();
        if (verdict == QLatin1String("deny")) return verdict;
        allow |= verdict == QLatin1String("allow");
    }
    return allow ? QStringLiteral("allow") : QString();
}

// Answers this service keeps itself (decide()): written off for the engine,
// which can't tell these apart, and read by handleAsk (keptAnswer). Rules
// from before "kept" was written are known by their kind or key.
bool keptRule(const QJsonObject &m)
{
    const QString kind = m.value(QLatin1String("kind")).toString();
    const QString key = m.value(QLatin1String("key")).toString();
    return m.value(QLatin1String("kept")).toBool() || kind == QLatin1String("container") || kind == QLatin1String("site")
           || kind == QLatin1String("flatpak") || kind == QLatin1String("appimage") || key.startsWith(QLatin1String("script:"))
           || key.startsWith(QLatin1String("tool:")) || Containers::isHelper(m.value(QLatin1String("exe")).toString());
}

// The question's app. Its file is the one it's known by: the single-file
// app, the script ("python3 running backup.py": the shell shows
// "Program: <name> · <file>"), or the program. A Windows app has none to
// show: its program file is the runtime's, the same for every Windows app.
QJsonObject appJson(const Identity &who)
{
    const bool windows = who.key.startsWith(QLatin1String("windows:")) || who.key.startsWith(QLatin1String("windows-once:"));
    const QString file = who.kind == QLatin1String("appimage") ? who.file : !who.script.isEmpty() ? who.script : windows ? QString() : who.exe;
    return QJsonObject{{"key", who.key}, {"name", who.name}, {"icon", who.icon}, {"kind", who.kind},
                       {"from", who.from}, {"origin", who.origin}, {"file", file}, {"script", !who.script.isEmpty()}};
}

struct BlocklistInfo { const char *id; const char *name; };
const BlocklistInfo kLists[] = {{"malware", "Malware and phishing sites"}, {"trackers", "Trackers and ads"}};

}   // namespace

Service::Service(QObject *parent) : QObject(parent)
{
    qDBusRegisterMetaType<QMap<QString, QString>>();
}

Service::~Service() { stop(); }

bool Service::start()
{
    // Zirah Remote's line's table first, before anything slower: taken
    // again (it stayed while this service was stopped, with no owner) and as
    // Zirah has it, or made (linerules.h). No line starts until this service
    // answers, so a line is never out unheld by a table not made yet
    if (!netfilter::makeLineTable()) qWarning("zirah-securityd: Zirah Remote's line's table couldn't be made: it's tried again at each look");
    QDir().mkpath(kState);
    loadState();
    m_traffic.load();
    netfilter::enableAccounting();
    netfilter::setOffline(m_offline);
    netfilter::setOpenPorts({}, {});
    applyBlocklists();
    applyLevel();
    dropEndedRules();
    // Scanning moved from Zirah PDF to Zirah Reader (0.21), then to Zirah Scan
    // (0.9.6): answers given to its helper (a network scanner, say) follow
    // the helper to its new name
    for (const QString &file : QDir(kRules).entryList({QStringLiteral("*-zirah-*.json")}, QDir::Files)) {
        QFile f(kRules + u'/' + file);
        if (!f.open(QIODevice::ReadOnly) || f.size() > (1 << 20)) continue;
        QByteArray text = f.readAll();
        f.close();
        bool old = false;
        for (const QString &helper : kOldPhoneHelpers) old = old || text.contains(helper.toUtf8());
        if (!old) continue;
        for (const QString &helper : kOldPhoneHelpers) text.replace(helper.toUtf8(), kPhoneHelper.toUtf8());
        for (const char *app : {"Zirah PDF", "Zirah Reader"}) text.replace(app, "Zirah Scan");
        for (const char *id : {"org.zirah.PDF", "org.zirah.Reader"}) text.replace(id, "org.zirah.Scan");
        const QJsonDocument moved = QJsonDocument::fromJson(text);
        if (moved.isObject()) writeRuleFile(kRules + u'/' + file, moved);
    }
    // Podman's helpers (pasta, rootlessport) carry every container's traffic:
    // an engine rule for one lets all containers through, so Zirah's own
    // standing permission for them goes, and answers move to handleAsk
    for (const QJsonObject &r : zirahRules()) {
        const QJsonObject m = r.value(QLatin1String("meta")).toObject();
        if (!Containers::isHelper(m.value(QLatin1String("exe")).toString()) && m.value(QLatin1String("kind")).toString() != QLatin1String("container")) continue;
        if (r.value(QLatin1String("name")).toString().startsWith(QLatin1String("100-zirah-builtin"))) QFile::remove(r.value(QLatin1String("file")).toString());
        else if (r.value(QLatin1String("enabled")).toBool())
            writeRule(r.value(QLatin1String("name")).toString(), r.value(QLatin1String("action")).toString(), false, r.value(QLatin1String("ops")).toArray(), m);
    }
    // Interpreters and network tools ask one script at a time now (identity.h):
    // to the engine every Python script is the same python3, so Zirah's
    // standing permission for one, or a person's "allow" for one as a whole,
    // would let every script through. Those go; blocks stay (they only keep
    // things offline). Single-file apps' answers move here too: the engine
    // matched them by a variable any program can set.
    QStringList cleared;
    for (const QJsonObject &r : zirahRules()) {
        QJsonObject m = r.value(QLatin1String("meta")).toObject();
        const QString name = r.value(QLatin1String("name")).toString();
        const QString key = m.value(QLatin1String("key")).toString();
        if (m.value(QLatin1String("kind")).toString() == QLatin1String("appimage")) {
            if (!r.value(QLatin1String("enabled")).toBool()) continue;
            m.insert(QStringLiteral("kept"), true);
            writeRule(name, r.value(QLatin1String("action")).toString(), false, r.value(QLatin1String("ops")).toArray(), m);
            continue;
        }
        if (key.startsWith(QLatin1String("script:")) || key.startsWith(QLatin1String("tool:")) || !Identities::sharedProgram(m.value(QLatin1String("exe")).toString()))
            continue;
        if (name.startsWith(QLatin1String("100-zirah-builtin"))) {
            QFile::remove(r.value(QLatin1String("file")).toString());
        } else if (m.value(QLatin1String("verdict")).toString() == QLatin1String("allow")) {
            QFile::remove(r.value(QLatin1String("file")).toString());
            cleared << m.value(QLatin1String("name")).toString();
        }
    }
    cleared.removeDuplicates();
    if (!cleared.isEmpty())
        log(QStringLiteral("rule"), QStringLiteral("Scripts and network tools now ask one script at a time: what you allowed for %1 as a whole was cleared")
                                        .arg(cleared.join(QStringLiteral(", "))));
    connect(&m_remote, &RemoteAccess::logged, this, [this](const QString &kind, const QString &text, qint64 uid) { log(kind, text, uid); });
    connect(&m_remote, &RemoteAccess::saveOnly, this, [this] { saveState(); });
    connect(&m_remote, &RemoteAccess::changed, this, [this] {
        saveState();
        scanListeners();   // its ports open or close at once
        lineRules();       // and where its line may go
        emit Changed();
    });
    connect(&m_remote, &RemoteAccess::lookUp, this, &Service::lookUpRelay);
    // Zirah Remote's rules: where its log goes, and its lines (remotelog.h)
    connect(&m_remote, &RemoteAccess::rulesChanged, this, &Service::remoteRules);
    connect(&m_remote, &RemoteAccess::workLine, this, [this](const QString &kind, const QString &text, bool warning, bool door) {
        m_remoteLog.add(kind, text, warning ? RemoteLog::kWarning : RemoteLog::kNotice, door ? QStringLiteral("zirah-shell") : QStringLiteral("zirah-securityd"));
    });
    connect(&m_remoteLog, &RemoteLog::logged, this, [this](const QString &kind, const QString &text) { log(kind, text); });
    connect(&m_remoteLog, &RemoteLog::lookUp, this, &Service::lookUpLog);
    connect(&m_remoteLog, &RemoteLog::addressesChanged, this, &Service::logRules);
    connect(&m_remoteLog, &RemoteLog::changed, this, [this] { emit Changed(); });
    m_remote.applyAtStart(m_level == QLatin1String("strict"));
    lineRules();
    remoteRules();

    // The network's extras: VPNs, the hotspot, metered networks
    auto relayLog = [this](const QString &kind, const QString &text) { log(kind, text); };
    connect(&m_vpns, &Vpns::logged, this, relayLog);
    connect(&m_hotspot, &Hotspot::logged, this, relayLog);
    connect(&m_netUse, &NetUse::logged, this, relayLog);
    connect(&m_vpns, &Vpns::changed, this, [this] {
        // A VPN that was on and stopped answering: one note for the shell
        const QJsonObject v = m_vpns.status();
        const QString state = v.value(QLatin1String("state")).toString();
        if (m_vpnShown == QLatin1String("on") && state == QLatin1String("trying")) {
            QString name;
            for (const QJsonValue &p : v.value(QLatin1String("list")).toArray())
                if (p.toObject().value(QLatin1String("id")) == v.value(QLatin1String("active"))) name = p.toObject().value(QLatin1String("name")).toString();
            emit NetNote(QStringLiteral("vpn-dropped"), compact(QJsonObject{{"name", name}, {"blocked", v.value(QLatin1String("blocked")).toBool() && !v.value(QLatin1String("blockedForExit")).toBool()}}));
        }
        m_vpnShown = state;
        emit Changed();
    });
    connect(&m_hotspot, &Hotspot::changed, this, &Service::Changed);
    connect(&m_netUse, &NetUse::changed, this, &Service::Changed);
    connect(&m_hotspot, &Hotspot::saveMe, this, &Service::saveState);
    connect(&m_vpns, &Vpns::ask, this, [this](const QString &id, const QJsonObject &q) { emit VpnAsk(id, compact(q)); });
    connect(&m_vpns, &Vpns::askDone, this, &Service::VpnAskDone);
    connect(&m_hotspot, &Hotspot::note, this, [this](const QString &kind, const QJsonObject &o) { emit NetNote(QStringLiteral("hotspot-") + kind, compact(o)); });
    connect(&m_netUse, &NetUse::note, this, [this](const QString &kind, const QJsonObject &o) { emit NetNote(kind, compact(o)); });
    connect(&m_vpns, &Vpns::note, this, [this](const QString &kind, const QJsonObject &o) { emit NetNote(kind, compact(o)); });
    // Tailscale: its exit node and a VPN that carries everything take turns;
    // the kill switch covers the exit node; the tailnet's door is the firewall's
    connect(&m_tailscale, &Tailscale::logged, this, relayLog);
    connect(&m_tailscale, &Tailscale::changed, this, [this] { m_vpns.setExitUp(m_tailscale.exitUp()); });
    connect(&m_tailscale, &Tailscale::changed, this, &Service::Changed);
    connect(&m_tailscale, &Tailscale::note, this, [this](const QString &kind, const QJsonObject &o) { emit NetNote(kind, compact(o)); });
    connect(&m_tailscale, &Tailscale::exitNodeChanged, &m_vpns, &Vpns::setExitNode);
    connect(&m_tailscale, &Tailscale::reachChanged, this, [this] { m_tailSet = false; scanListeners(); });
    connect(&m_tailscale, &Tailscale::exitNodeTakesOver, this, [this](const QString &exitNode) {
        if (!m_vpns.fullTunnelOn()) return;
        const QString vpn = m_vpns.activeName();
        m_vpns.disconnect(true);
        m_tailscale.setConflict(vpn);
        emit NetNote(QStringLiteral("ts-exit-vpn-off"), compact(QJsonObject{{"vpn", vpn}, {"exitNode", exitNode}}));
    });
    connect(&m_vpns, &Vpns::fullTunnelStarting, &m_tailscale, &Tailscale::giveWay);
    m_netUse.load();
    m_vpns.load();
    m_tailscale.load();
    m_hotspot.start();
    m_vpns.start();
    m_tailscale.start();

    QDBusConnection bus = QDBusConnection::systemBus();
    // Another copy running: its engine socket stays as it is
    if (bus.interface() && bus.interface()->isServiceRegistered(QStringLiteral("org.zirah.Security"))) {
        qCritical("zirah-securityd: org.zirah.Security is taken already");
        return false;
    }
    // The engine's socket listens before the bus name is taken: systemd calls
    // this service started (Type=dbus) when the name is there, and starts
    // opensnitch.service (After= this) then, which dials at once; a dial
    // that finds no socket can leave it idle for good (see nudgeEngine())
    m_startedAt = awake();
    QDir().mkpath(QFileInfo(kSocket).path());
    if (!m_server.start(kSocket.toStdString())) {
        qCritical("zirah-securityd: can't listen on %s", qPrintable(kSocket));
        return false;
    }
    if (!bus.registerObject(QStringLiteral("/org/zirah/Security"), this, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals)
        || !bus.registerService(QStringLiteral("org.zirah.Security"))) {
        qCritical("zirah-securityd: can't take org.zirah.Security on the system bus: %s", qPrintable(bus.lastError().message()));
        return false;
    }
    // USB control's own service tells what it blocked and allowed (the shell asks)
    bus.connect(QStringLiteral("org.usbguard1"), QStringLiteral("/org/usbguard1/Devices"), QStringLiteral("org.usbguard.Devices1"),
                QStringLiteral("DevicePresenceChanged"), this, SLOT(usbPresence(uint,uint,uint,QString,QMap<QString,QString>)));
    bus.connect(QStringLiteral("org.usbguard1"), QStringLiteral("/org/usbguard1/Devices"), QStringLiteral("org.usbguard.Devices1"),
                QStringLiteral("DevicePolicyChanged"), this, SLOT(usbPolicy(uint,uint,uint,QString,uint,QMap<QString,QString>)));

    m_blockedIn = netfilter::blockedIn();
    m_firewallOn = m_blockedIn >= 0;   // the firewall's table is there
    // The firewall as it is now, and the line held as it was (this service
    // may have stopped while the firewall was loaded again: then at once,
    // not in a minute); its changes heard from now on
    m_firewallTable = netfilter::firewallTable();
    checkFence();
    watchFirewall();
    connect(&m_tick, &QTimer::timeout, this, [this] {
        ++m_ticks;
        m_traffic.poll();
        m_remote.tick();
        m_remoteLog.tick();
        if (!m_logFenceSet && m_ticks % 30 == 0) logRules();
        {
            const auto net = currentNetwork();
            m_remote.relayTick(net.first);
            m_netUse.tick(net.first, net.second, m_traffic);
            m_vpns.setOpenFirst(m_travel.anyone(QStringLiteral("vpn")), net.first != QLatin1String("none") && m_wifiOpen && m_wifiId == net.first);
            m_vpns.tick(net.first);
            m_tailscale.tick(net.first != QLatin1String("none") && m_remote.trusted(net.first));
            m_hotspot.tick(m_netUse.metered());
        }
        scanListeners();
        // (the line's own sockets come and go with it: its rule follows)
        if (const QList<quint16> self = lineSelfPorts(); self != m_lineSelfPorts) {
            m_lineSelfPorts = self;
            lineRules();
        }
        if (m_ticks % 5 == 0) dropEndedRules();
        nudgeEngine();
        if (m_quietUntil > 0 && now() >= m_quietUntil) {
            m_quietUntil = 0;
            saveState();
            log(QStringLiteral("quiet"), QStringLiteral("Quiet mode ended"));
            emit Changed();
        }
        if (m_ticks % 30 == 0) {   // every minute
            checkChangedApps();
            checkFirewall();
            const qint64 blocked = netfilter::blockedIn();
            if (m_blockedIn >= 0 && blocked > m_blockedIn)
                log(QStringLiteral("blocked"), blocked - m_blockedIn == 1 ? QStringLiteral("A connection from outside")
                                                                          : QStringLiteral("%1 connections from outside").arg(blocked - m_blockedIn));
            if (blocked >= 0) m_blockedIn = blocked;
            if (m_firewallOn != (blocked >= 0)) { m_firewallOn = blocked >= 0; emit Changed(); }
        }
        if (m_ticks % 150 == 0) m_traffic.save();   // every 5 minutes
    });
    m_tick.start(2000);
    return true;
}

void Service::stop()
{
    m_server.stop();
    m_hotspot.stop();
    m_vpns.stop();
    m_netUse.save();
    for (const QString &id : m_questions.keys()) finish(id, QStringLiteral("deny"));
    m_traffic.save();
    saveState();
}

// ---- Asking -------------------------------------------------------------

std::future<snitch::Verdict> Service::ask(const snitch::Connection &c)
{
    auto p = std::make_shared<std::promise<snitch::Verdict>>();
    std::future<snitch::Verdict> f = p->get_future();
    QMetaObject::invokeMethod(this, [this, c, p] { handleAsk(c, p); }, Qt::QueuedConnection);
    return f;
}

void Service::handleAsk(const snitch::Connection &c, const Promise &p)
{
    const QHostAddress dst(c.dstIp);
    if (dst.isLoopback()) { p->set_value({QStringLiteral("allow")}); return; }
    const Identity who = m_ids.identify(c.pid, c.uid, c.path, c.env, c.args, c.cwd);
    if (who.kind == QLatin1String("system")) { p->set_value({QStringLiteral("allow")}); return; }   // 010-zirah-system covers these

    // Containers (Lockers): Podman's helpers carry every container's traffic,
    // so the engine has no rule for them and asks about each connection. The
    // answers given for a container are kept here; at Standard containers go
    // online like Zirah's own programs (making one was the person's say-so),
    // at Strict they ask. A helper not matched to a container is never let
    // through as a whole.
    // Web apps (Firefox in a profile of its own) are kept the same way: every
    // Firefox has the same program file, so an engine rule can't tell them apart.
    // So are store apps (Flatpak): the engine sees programs inside the sandbox
    // (/app/bin/…), the same paths in many apps; at Standard they go online
    // (Security's table: "Store apps allowed") unless blocked, at Strict they ask.
    // So is what was opened just this once (src/once): "Let it go online" on its
    // window was the person's say-so, for that once only.
    // Scripts (python3 running backup.py), network tools and single-file apps
    // are kept the same way (identity.h, Identity::kept), but they ask at
    // Standard too, unless they came with Zirah (below).
    const bool walled = who.kind == QLatin1String("container") || who.kind == QLatin1String("site") || who.kind == QLatin1String("flatpak") || who.kind == QLatin1String("once") || who.helper;
    if (walled || who.kept) {
        const qint64 ms = QDateTime::currentMSecsSinceEpoch();
        if (ms - g_keptAt > 1000) {
            g_kept = zirahRules();
            g_keptAt = ms;
        }
        // A script (or single-file app) edited since it was allowed doesn't
        // ride on that answer until the minute's look (checkChangedApps):
        // its answer's file is looked at now (size and time; the content
        // only when they differ)
        if (!who.file.isEmpty()) {
            for (const QJsonObject &r : std::as_const(g_kept)) {
                const QJsonObject m = r.value(QLatin1String("meta")).toObject();
                if (m.value(QLatin1String("key")).toString() != who.key || uint(m.value(QLatin1String("uid")).toInteger()) != who.uid
                    || m.value(QLatin1String("changed")).toBool() || m.value(QLatin1String("file")).toString().isEmpty())
                    continue;
                const QFileInfo fi(m.value(QLatin1String("file")).toString());
                if (fi.isFile() && (fi.size() != m.value(QLatin1String("size")).toInteger()
                                    || fi.lastModified().toSecsSinceEpoch() != m.value(QLatin1String("mtime")).toInteger())) {
                    checkChangedApps();
                    g_kept = zirahRules();
                    g_keptAt = ms;
                    break;
                }
            }
        }
        const QString kept = keptAnswer(g_kept, who, c);
        if (!kept.isEmpty()) { p->set_value({kept}); return; }
        if (walled && m_level == QLatin1String("standard")) { p->set_value({QStringLiteral("allow")}); return; }
    }

    // Programs that came with Zirah go online without a question at the
    // Standard level, and are remembered so the engine doesn't ask again;
    // a script of Zirah's isn't: a rule would let its interpreter's every
    // script through, so each of its connections is let through here
    if (who.builtin && who.kept && m_level == QLatin1String("standard")) { p->set_value({QStringLiteral("allow")}); return; }
    if (who.builtin && m_level == QLatin1String("standard")) {
        const QJsonObject meta{{"zirah", 1}, {"key", who.key}, {"uid", qint64(who.uid)}, {"name", who.name}, {"icon", who.icon},
                               {"kind", who.kind}, {"exe", who.exe}, {"scope", "any"}, {"verdict", "allow"}, {"why", "builtin"}, {"since", now()}};
        writeRule(QStringLiteral("100-zirah-builtin-%1-%2").arg(who.uid).arg(shortHash(who.exe)), QStringLiteral("allow"), true, matcher(who), meta);
        p->set_value({QStringLiteral("allow")});
        return;
    }

    Question q;
    q.who = who;
    q.c = c;
    q.kind = QStringLiteral("out");
    // An app whose file changed since it was allowed asks again
    QJsonObject changed;
    for (const QJsonObject &r : zirahRules()) {
        const QJsonObject m = r.value(QLatin1String("meta")).toObject();
        if (m.value(QLatin1String("key")).toString() == who.key && uint(m.value(QLatin1String("uid")).toInteger()) == who.uid
            && m.value(QLatin1String("changed")).toBool()) { changed = m; break; }
    }
    if (!changed.isEmpty()) {
        q.kind = QStringLiteral("changed");
    } else if (quietOn()) {
        // Quiet mode: blocked without a question, waiting in Decide later
        const QString site = c.host.isEmpty() ? c.dstIp : c.host;
        bool merged = false;
        for (LaterItem &l : m_later)
            if (l.who.key == who.key && l.who.uid == who.uid && (l.c.host.isEmpty() ? l.c.dstIp : l.c.host) == site) { ++l.tries; merged = true; break; }
        if (!merged) {
            LaterItem l{QUuid::createUuid().toString(QUuid::WithoutBraces), QString(), who, c, 1, now()};
            for (const QJsonObject &r : zirahRules()) {   // allowed elsewhere already: say so
                const QJsonObject m = r.value(QLatin1String("meta")).toObject();
                if (m.value(QLatin1String("key")).toString() == who.key && m.value(QLatin1String("scope")).toString() == QLatin1String("site")
                    && m.value(QLatin1String("verdict")).toString() == QLatin1String("allow")) {
                    l.note = QStringLiteral("A new site for %1, which you allowed only for %2").arg(who.name, m.value(QLatin1String("host")).toString());
                    break;
                }
            }
            m_later.append(l);
        }
        m_traffic.tried(who, toTraffic(c), QStringLiteral("quiet"), now());
        p->set_value({QStringLiteral("deny")});
        emit Changed();
        return;
    }

    const QString site = c.host.isEmpty() ? c.dstIp : c.host;
    q.json = QJsonObject{{"uid", qint64(who.uid)}, {"kind", q.kind}, {"app", appJson(who)}, {"host", c.host}, {"ip", c.dstIp},
                         {"port", c.dstPort}, {"proto", c.proto}, {"what", portWords(c.dstPort, c.proto)}, {"site", site}};
    if (!changed.isEmpty()) {
        q.json.insert(QStringLiteral("changed"), QJsonObject{
            {"when", changed.value(QLatin1String("changedAt"))}, {"oldSize", changed.value(QLatin1String("size"))},
            {"newSize", changed.value(QLatin1String("newSize"))}, {"since", changed.value(QLatin1String("since"))},
            {"scope", changed.value(QLatin1String("scope"))}, {"host", changed.value(QLatin1String("host"))}});
    }
    openQuestion(q, p);
}

void Service::openQuestion(Question q, const Promise &p)
{
    const QString key = q.who.key + u'|' + (q.port ? q.proto + QString::number(q.port) : (q.c.host.isEmpty() ? q.c.dstIp : q.c.host))
                        + u'|' + QString::number(q.who.uid) + u'|' + q.kind;
    if (auto it = m_openFor.constFind(key); it != m_openFor.constEnd() && m_questions.contains(*it)) {
        if (p) m_questions[*it].waiters.push_back(p);
        return;
    }
    q.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    q.json.insert(QStringLiteral("id"), q.id);
    q.json.insert(QStringLiteral("deadline"), now() + kAskSeconds);
    if (p) q.waiters.push_back(p);
    q.timer = new QTimer(this);
    q.timer->setSingleShot(true);
    const QString id = q.id;
    connect(q.timer, &QTimer::timeout, this, [this, id] {
        auto it = m_questions.find(id);
        if (it == m_questions.end()) return;
        if (it->kind != QLatin1String("in")) m_traffic.tried(it->who, toTraffic(it->c), QStringLiteral("noanswer"), now());
        finish(id, QStringLiteral("deny"));
    });
    // Incoming questions wait longer: nothing is held up meanwhile
    q.timer->start((q.kind == QLatin1String("in") ? 120 : kAskSeconds) * 1000);
    qInfo("asking uid %u about %s (%s): %s %s", q.who.uid, qPrintable(q.who.key), qPrintable(q.kind),
          qPrintable(q.port ? q.proto + QString::number(q.port) : (q.c.host.isEmpty() ? q.c.dstIp : q.c.host)), q.port ? "" : qPrintable(QString::number(q.c.dstPort)));
    m_openFor.insert(key, q.id);
    const QJsonObject json = q.json;
    m_questions.insert(id, std::move(q));
    emit Ask(id, compact(json));
}

void Service::finish(const QString &id, const QString &action)
{
    auto it = m_questions.find(id);
    if (it == m_questions.end()) return;
    qInfo("question %s: %s", qPrintable(id), qPrintable(action));
    for (const Promise &p : it->waiters) p->set_value({action});
    if (it->timer) it->timer->deleteLater();
    for (auto o = m_openFor.begin(); o != m_openFor.end();) o = (*o == id) ? m_openFor.erase(o) : std::next(o);
    m_questions.erase(it);
    emit AskDone(id);
}

void Service::Hold(const QString &id)
{
    if (!fromShell()) return;
    const uint caller = callerUid();
    auto it = m_questions.find(id);
    if (it == m_questions.end()) return;
    if ((caller != 0 && caller != it->who.uid) || it->kind == QLatin1String("in") || !it->timer) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Not this question."));
        return;
    }
    const qint64 askedAt = qint64(it->json.value(QLatin1String("deadline")).toDouble()) - kAskSeconds;
    const qint64 left = qMax<qint64>(1, askedAt + 40 - now());
    it->timer->start(int(left * 1000));
    it->json.insert(QStringLiteral("held"), true);
    qInfo("question %s held for an explanation (%llds left)", qPrintable(id), static_cast<long long>(left));
}

void Service::Answer(const QString &id, const QString &json)
{
    if (!fromShell()) return;
    const uint caller = callerUid();
    auto it = m_questions.constFind(id);
    if (it == m_questions.constEnd()) return;   // already answered or timed out
    if (caller != 0 && caller != it->who.uid) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("This question is for someone else."));
        return;
    }
    // (an app that stops listening meanwhile keeps its question until this lands: incominggone.h)
    m_questions[id].answering = true;
    authorize(QStringLiteral("org.zirah.security.answer"), [this, id, json] {
        auto it = m_questions.find(id);
        if (it == m_questions.end()) return;
        const QJsonObject a = QJsonDocument::fromJson(json.toUtf8()).object();
        const QString verdict = a.value(QLatin1String("verdict")).toString() == QLatin1String("allow") ? QStringLiteral("allow") : QStringLiteral("deny");
        const Question q = *it;
        const QString site = q.c.host.isEmpty() ? q.c.dstIp : q.c.host;
        if (q.kind == QLatin1String("in")) {
            const bool anywhere = a.value(QLatin1String("network")).toString() == QLatin1String("any");
            const auto net = currentNetwork();
            m_incoming.append(QJsonObject{{"key", q.who.key}, {"uid", qint64(q.who.uid)}, {"name", q.who.name}, {"proto", q.proto},
                                          {"port", q.port}, {"verdict", verdict},
                                          {"networks", anywhere ? QJsonArray{"*"} : QJsonArray{net.first}},
                                          {"networkNames", anywhere ? QJsonArray{} : QJsonArray{net.second}}, {"since", now()}});
            saveState();
            log(QStringLiteral("asked"), verdict == QLatin1String("allow")
                    ? QStringLiteral("%1 may accept connections %2").arg(q.who.name, anywhere ? QStringLiteral("on any network") : QStringLiteral("on ") + net.second)
                    : QStringLiteral("%1 may not accept connections").arg(q.who.name));
            finish(id, verdict);
            scanListeners();
            emit Changed();
            return;
        }
        if (q.kind == QLatin1String("changed")) {
            // Allow the new version, or keep it offline (its answers become blocks)
            for (QJsonObject r : zirahRules()) {
                QJsonObject m = r.value(QLatin1String("meta")).toObject();
                if (m.value(QLatin1String("key")).toString() != q.who.key || uint(m.value(QLatin1String("uid")).toInteger()) != q.who.uid) continue;
                const QString file = m.value(QLatin1String("file")).toString();
                m.remove(QStringLiteral("changed"));
                m.remove(QStringLiteral("newSize"));
                m.remove(QStringLiteral("changedAt"));
                if (verdict == QLatin1String("allow")) {
                    m.insert(QStringLiteral("sha256"), fileHash(file));
                    m.insert(QStringLiteral("size"), QFileInfo(file).size());
                    m.insert(QStringLiteral("mtime"), QFileInfo(file).lastModified().toSecsSinceEpoch());
                } else {
                    m.insert(QStringLiteral("verdict"), QStringLiteral("deny"));
                }
                // (answers kept here stay written off for the engine)
                writeRule(r.value(QLatin1String("name")).toString(), verdict == QLatin1String("allow") ? r.value(QLatin1String("action")).toString() : QStringLiteral("deny"),
                          !keptRule(m), r.value(QLatin1String("ops")).toArray(), m);
            }
            log(QStringLiteral("asked"), verdict == QLatin1String("allow") ? QStringLiteral("%1 changed: you allowed the new version").arg(q.who.name)
                                                                           : QStringLiteral("%1 changed: you kept it offline").arg(q.who.name));
            finish(id, verdict);
            emit Changed();
            return;
        }
        const QString scope = a.value(QLatin1String("scope")).toString() == QLatin1String("any") ? QStringLiteral("any") : QStringLiteral("site");
        QString duration = a.value(QLatin1String("duration")).toString();
        if (duration != QLatin1String("once") && duration != QLatin1String("quit")) duration = QStringLiteral("always");
        if (duration != QLatin1String("once")) decide(q.who, q.c, verdict, scope, duration);
        const QString when = duration == QLatin1String("once") ? QStringLiteral("this time")
                           : duration == QLatin1String("quit") ? QStringLiteral("until it quits") : QStringLiteral("always");
        log(QStringLiteral("asked"), QStringLiteral("%1, to %2: you %3 it %4").arg(q.who.name, scope == QLatin1String("any") ? QStringLiteral("any site") : site,
                                                                                    verdict == QLatin1String("allow") ? QStringLiteral("allowed") : QStringLiteral("blocked"), when));
        finish(id, verdict);
        emit Changed();
    }, false, [this, id] {
        // Not let through: no answer on its way any more
        auto it = m_questions.find(id);
        if (it != m_questions.end()) it->answering = false;
    });
}

QString Service::Questions()
{
    const uint caller = callerUid();
    QJsonArray out;
    for (const Question &q : std::as_const(m_questions))
        if (caller == 0 || q.who.uid == caller) out.append(q.json);
    return compact(out);
}

// ---- Rules --------------------------------------------------------------

QJsonArray Service::matcher(const Identity &who) const
{
    // (A single-file app's answers are kept here, never matched by its
    // APPIMAGE variable, which any program can set: decide())
    QJsonArray ops{simple(QStringLiteral("user.id"), QString::number(who.uid))};
    ops.append(simple(QStringLiteral("process.path"), who.exe));
    // Firefox's answers are for the browser, not for the web apps, which run
    // the same program with ZIRAH_SITE set (zirah-site) and answer for themselves
    if (who.exe == QLatin1String("/usr/lib/firefox-esr/firefox-esr")) ops.append(simple(QStringLiteral("process.env.ZIRAH_SITE"), QString()));
    return ops;
}

void Service::writeRule(const QString &name, const QString &action, bool enabled, const QJsonArray &ops, const QJsonObject &meta, bool precedence)
{
    QJsonObject op;
    if (ops.size() == 1) {
        op = ops.first().toObject();
    } else {
        op = QJsonObject{{"type", "list"}, {"operand", "list"}, {"sensitive", false},
                         {"data", QString::fromUtf8(QJsonDocument(ops).toJson(QJsonDocument::Compact))}, {"list", ops}};
    }
    const QString stamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    // A block refuses the connection at once (reject), so the app doesn't wait for a timeout
    const QString engineAction = action == QLatin1String("allow") ? action : QStringLiteral("reject");
    QJsonObject rule{{"created", stamp}, {"updated", stamp}, {"name", name}, {"description", compact(meta)}, {"enabled", enabled},
                     {"precedence", precedence}, {"nolog", false}, {"action", engineAction}, {"duration", "always"}, {"operator", op}};
    QDir().mkpath(kRules);
    writeRuleFile(kRules + u'/' + name + QStringLiteral(".json"), QJsonDocument(rule));
}

// Zirah's answers in the rules folder, each with its meta (the rule's description)
QList<QJsonObject> Service::zirahRules() const
{
    QList<QJsonObject> out;
    const QDir dir(kRules);
    for (const QString &file : dir.entryList({QStringLiteral("*-zirah-*.json")}, QDir::Files, QDir::Name)) {
        const QJsonObject r = readJson(dir.filePath(file));
        const QJsonObject meta = QJsonDocument::fromJson(r.value(QLatin1String("description")).toString().toUtf8()).object();
        if (meta.value(QLatin1String("zirah")).toInt() != 1) continue;
        const QJsonObject op = r.value(QLatin1String("operator")).toObject();
        out.append(QJsonObject{{"name", r.value(QLatin1String("name"))}, {"file", dir.filePath(file)}, {"action", r.value(QLatin1String("action"))},
                               {"enabled", r.value(QLatin1String("enabled"))}, {"meta", meta},
                               {"ops", op.value(QLatin1String("type")).toString() == QLatin1String("list") ? op.value(QLatin1String("list")).toArray() : QJsonArray{op}}});
    }
    return out;
}

void Service::decide(const Identity &who, const snitch::Connection &c, const QString &verdict, const QString &scope, const QString &duration)
{
    const QString site = c.host.isEmpty() ? c.dstIp : c.host;
    QJsonArray ops = matcher(who);
    if (scope == QLatin1String("site")) ops.append(simple(c.host.isEmpty() ? QStringLiteral("dest.ip") : QStringLiteral("dest.host"), site));
    QJsonObject meta{{"zirah", 1}, {"key", who.key}, {"uid", qint64(who.uid)}, {"name", who.name}, {"icon", who.icon}, {"kind", who.kind},
                     {"exe", who.exe}, {"scope", scope}, {"host", scope == QLatin1String("site") ? site : QString()}, {"verdict", verdict},
                     {"why", "you"}, {"since", now()}};
    if (who.kind == QLatin1String("appimage")) meta.insert(QStringLiteral("appimage"), who.file);
    if (!who.script.isEmpty()) meta.insert(QStringLiteral("script"), who.script);
    // Remember the file, to notice when it's replaced
    if (!who.builtin && QFileInfo(who.file).isFile()) {
        const QFileInfo fi(who.file);
        meta.insert(QStringLiteral("file"), who.file);
        meta.insert(QStringLiteral("size"), fi.size());
        meta.insert(QStringLiteral("mtime"), fi.lastModified().toSecsSinceEpoch());
        meta.insert(QStringLiteral("sha256"), fileHash(who.file));
    }
    QString prefix = QStringLiteral("500");
    if (duration == QLatin1String("quit")) {
        ops.append(simple(QStringLiteral("process.id"), QString::number(c.pid)));
        meta.insert(QStringLiteral("pid"), qint64(c.pid));
        prefix = QStringLiteral("400");
    }
    // "Any site" replaces this app's answers for single sites
    if (scope == QLatin1String("any") && duration == QLatin1String("always")) {
        for (const QJsonObject &r : zirahRules()) {
            const QJsonObject m = r.value(QLatin1String("meta")).toObject();
            if (m.value(QLatin1String("key")).toString() == who.key && uint(m.value(QLatin1String("uid")).toInteger()) == who.uid
                && r.value(QLatin1String("name")).toString().startsWith(QLatin1String("500-")))
                QFile::remove(r.value(QLatin1String("file")).toString());
        }
    }
    // A container's rule would match Podman's helper, and so every container;
    // a script's, its interpreter, and so every script: these are written off
    // for the engine, and handleAsk answers from them (keptRule())
    const bool engine = !who.kept && !keptRule(meta);
    if (!engine) meta.insert(QStringLiteral("kept"), true);
    g_keptAt = 0;
    writeRule(QStringLiteral("%1-zirah-%2-%3").arg(prefix).arg(who.uid).arg(shortHash(who.key + u'|' + scope + u'|' + site)), verdict, engine, ops, meta);
}

void Service::checkChangedApps()
{
    QSet<QString> told;
    for (const QJsonObject &r : zirahRules()) {
        QJsonObject m = r.value(QLatin1String("meta")).toObject();
        const QString file = m.value(QLatin1String("file")).toString();
        const bool kept = keptRule(m);   // written off for the engine, so "enabled" says nothing
        if (file.isEmpty() || m.value(QLatin1String("changed")).toBool() || (!kept && !r.value(QLatin1String("enabled")).toBool())) continue;
        if (m.value(QLatin1String("verdict")).toString() != QLatin1String("allow")) continue;
        const QFileInfo fi(file);
        if (!fi.isFile()) continue;   // uninstalled: nothing can run it
        if (fi.size() == m.value(QLatin1String("size")).toInteger() && fi.lastModified().toSecsSinceEpoch() == m.value(QLatin1String("mtime")).toInteger())
            continue;
        if (fileHash(file) == m.value(QLatin1String("sha256")).toString()) {   // touched, not changed
            m.insert(QStringLiteral("mtime"), fi.lastModified().toSecsSinceEpoch());
            writeRule(r.value(QLatin1String("name")).toString(), r.value(QLatin1String("action")).toString(), !kept, r.value(QLatin1String("ops")).toArray(), m);
            continue;
        }
        // Until someone answers, the old answer doesn't count
        m.insert(QStringLiteral("changed"), true);
        m.insert(QStringLiteral("changedAt"), fi.lastModified().toSecsSinceEpoch());
        m.insert(QStringLiteral("newSize"), fi.size());
        writeRule(r.value(QLatin1String("name")).toString(), r.value(QLatin1String("action")).toString(), false, r.value(QLatin1String("ops")).toArray(), m);
        const QString key = m.value(QLatin1String("key")).toString() + u'#' + QString::number(m.value(QLatin1String("uid")).toInteger());
        if (!told.contains(key)) {
            told.insert(key);
            log(QStringLiteral("changed"), QStringLiteral("%1 changed since you allowed it. It stays offline until you answer.").arg(m.value(QLatin1String("name")).toString()));
        }
    }
    if (!told.isEmpty()) emit Changed();
}

// "Until it quits" answers end with the app
void Service::dropEndedRules()
{
    for (const QJsonObject &r : zirahRules()) {
        const qint64 pid = r.value(QLatin1String("meta")).toObject().value(QLatin1String("pid")).toInteger();
        if (pid > 0 && !QFileInfo::exists(QStringLiteral("/proc/%1").arg(pid))) QFile::remove(r.value(QLatin1String("file")).toString());
    }
}

void Service::applyLevel()
{
    const bool strict = m_level == QLatin1String("strict"), soon = strict || m_travel.anyone(QStringLiteral("idle"));
    // The camera: at Strict only PipeWire may open it, so every use is asked about (camerastrict.h)
    if (!camerastrict::apply(strict)) qWarning("zirah-securityd: the group zirah-camera is missing, so cameras stay open at Strict");
    // Strict: Zirah's own apps ask too, so their standing permissions go
    if (strict) {
        for (const QJsonObject &r : zirahRules())
            if (r.value(QLatin1String("name")).toString().startsWith(QLatin1String("100-zirah-builtin"))) QFile::remove(r.value(QLatin1String("file")).toString());
    }
    // The screen locks after 5 minutes idle (Standard) or 2 (Strict, and while
    // travelling); the shell restarts swayidle when that changes
    const QByteArray idle = QByteArrayLiteral("# Written by Zirah's security service: the screen locks after 5 minutes\n"
                                              "# idle at the Standard level, 2 at Strict (Control Panel > Security Center)\n"
                                              "# and while travelling (Control Panel > Travel).\n"
                                              "# \"loginctl lock-session\" (Super+L, the shell's Lock button) locks it at once;\n"
                                              "# zirah-shell --repaint makes Wayfire show the lock screen straight away.\n"
                                              "timeout ") + (soon ? "120" : "300")
                            + " 'zirah-lock -f && zirah-shell --repaint'\n"
                              "before-sleep 'zirah-lock -f && zirah-shell --repaint'\n"
                              "lock 'zirah-lock -f && zirah-shell --repaint'\n";
    QFile oldIdle(kIdle);
    if (!oldIdle.open(QIODevice::ReadOnly) || oldIdle.readAll() != idle) {
        oldIdle.close();
        QSaveFile f(kIdle);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(idle);
            f.commit();
            QFile::setPermissions(kIdle, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
        }
    }
    // Names looked up encrypted: when the network allows (Standard), or always (Strict).
    // systemd-resolved reads the file as its own user, and this service's umask is 0077, so
    // the folder is made 0755 and the file 0644. 0.9.6 left them 0700/0600, which resolved
    // skipped without a word (encrypted DNS stayed off), so modes are mended here too.
    const QByteArray conf = QByteArrayLiteral("# Written by Zirah's security service (Security Center's level)\n[Resolve]\nDNSOverTLS=")
                            + (strict ? "yes" : "opportunistic") + "\n";
    const QByteArray dir = QFileInfo(kResolved).path().toLocal8Bit(), file = kResolved.toLocal8Bit();
    QFile old(kResolved);
    const QByteArray before = old.open(QIODevice::ReadOnly) ? old.readAll() : QByteArray();
    old.close();
    bool changed = false;
    if (before != conf) {
        QDir().mkpath(QString::fromLocal8Bit(dir));
        QSaveFile f(kResolved);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(conf);
            changed = f.commit();
        }
    }
    const auto readable = [&changed](const QByteArray &path, mode_t mode) {
        struct stat st;
        if (::stat(path.constData(), &st) == 0 && (st.st_mode & 07777) != mode && ::chmod(path.constData(), mode) == 0) changed = true;
    };
    readable(dir, 0755);
    readable(file, 0644);
    if (changed) QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("try-reload-or-restart"), QStringLiteral("systemd-resolved.service")});
}

void Service::applyBlocklists()
{
    for (const BlocklistInfo &l : kLists) {
        const QString id = QString::fromLatin1(l.id);
        const QString dir = kBlocklists + u'/' + id;
        const QString file = kRules + QStringLiteral("/000-zirah-list-") + id + QStringLiteral(".json");
        const bool installed = !QDir(dir).entryList(QDir::Files).isEmpty();
        if (!installed) { QFile::remove(file); continue; }
        const QJsonObject op{{"type", "lists"}, {"operand", "lists.domains"}, {"sensitive", false}, {"data", dir}, {"list", QJsonValue::Null}};
        const QString stamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        const QJsonObject rule{{"created", stamp}, {"updated", stamp}, {"name", QStringLiteral("000-zirah-list-") + id},
                               {"description", QStringLiteral("Zirah blocklist: %1").arg(QString::fromLatin1(l.name))},
                               {"enabled", m_blocklists.value(id).toBool()}, {"precedence", true}, {"nolog", false},
                               {"action", "reject"}, {"duration", "always"}, {"operator", op}};
        writeRuleFile(file, QJsonDocument(rule));
    }
}

// ---- Accepting connections ---------------------------------------------

namespace {
struct Socket { QString proto; quint16 port; uint uid; quint64 inode; };

QList<Socket> listening()
{
    QList<Socket> out;
    quint16 ephemeral = 32768;
    {
        QFile f(QStringLiteral("/proc/sys/net/ipv4/ip_local_port_range"));
        if (f.open(QIODevice::ReadOnly)) ephemeral = quint16(QString::fromLatin1(f.readAll()).simplified().section(u' ', 0, 0).toUInt());
    }
    for (const char *name : {"tcp", "tcp6", "udp", "udp6"}) {
        QFile f(QStringLiteral("/proc/net/") + QString::fromLatin1(name));
        if (!f.open(QIODevice::ReadOnly)) continue;
        const bool tcp = name[0] == 't';
        // readAll, not atEnd(): /proc files report size 0, so atEnd() is only right while the
        // first read's 16 KB buffer lasts (a long socket list was cut off)
        for (const QByteArray &row : f.readAll().split('\n').mid(1)) {
            const QList<QByteArray> w = row.simplified().split(' ');
            if (w.size() < 10) continue;
            const QByteArray state = w[3];
            if (tcp ? state != "0A" : state != "07") continue;   // listening; UDP: bound, not connected
            const QByteArray local = w[1].split(':').value(0), rem = w[2];
            const quint16 port = quint16(w[1].split(':').value(1).toUInt(nullptr, 16));
            // Loopback-only listeners can't be reached from outside
            if (local == "0100007F" || local == "00000000000000000000000001000000") continue;
            if (local.size() == 8 && local.endsWith("7F")) continue;   // 127.x.x.x
            // (UDP in the ephemeral range is a client's socket, except Nearby Share's
            // own: LocalSend's 53317 is in that range, and 53319, help from a friend)
            if (!tcp && (!rem.startsWith("00000000") || (port >= ephemeral && port != kNearbyPort && port != kFriendPort) || port == 0)) continue;
            const uint uid = w[7].toUInt();
            if (uid < 1000 || uid >= 60000) continue;   // the system's own services stay closed
            out.append({QString::fromLatin1(tcp ? "tcp" : "udp"), port, uid, w[9].toULongLong()});
        }
    }
    return out;
}

}   // namespace

QPair<QString, QString> Service::currentNetwork() const
{
    QString iface, gw;
    QFile route(QStringLiteral("/proc/net/route"));
    if (route.open(QIODevice::ReadOnly)) {
        for (const QByteArray &row : route.readAll().split('\n').mid(1)) {   // readAll: /proc, size 0
            const QList<QByteArray> w = row.simplified().split(' ');
            if (w.size() > 2 && w[1] == "00000000") {
                iface = QString::fromLatin1(w[0]);
                const quint32 g = w[2].toUInt(nullptr, 16);
                gw = QStringLiteral("%1.%2.%3.%4").arg(g & 0xff).arg((g >> 8) & 0xff).arg((g >> 16) & 0xff).arg((g >> 24) & 0xff);
                break;
            }
        }
    }
    if (iface.isEmpty()) return {QStringLiteral("none"), QStringLiteral("no network")};
    QString mac;
    QFile arp(QStringLiteral("/proc/net/arp"));
    if (arp.open(QIODevice::ReadOnly)) {
        for (const QByteArray &row : arp.readAll().split('\n').mid(1)) {   // readAll: /proc, size 0
            const QList<QByteArray> w = row.simplified().split(' ');
            if (w.size() > 3 && QString::fromLatin1(w[0]) == gw) { mac = QString::fromLatin1(w[3]); break; }
        }
    }
    const QString id = iface + u'/' + (mac.isEmpty() ? gw : mac);
    return {id, networkName(iface, id)};
}

// Wi-Fi networks by name (iwd), wired ones as "this wired network"
QString Service::networkName(const QString &iface, const QString &id) const
{
    QString name;
    if (QFileInfo::exists(QStringLiteral("/sys/class/net/%1/wireless").arg(iface))) {
        // Asked several times every 2 s (the tick, the listeners, Nearby Share):
        // the name of the network behind this router stays known for 30 s (a
        // failed look, 4 s) instead of starting busctl each time. Another Wi-Fi
        // network is another router, so another id, and is looked up at once.
        const qint64 at = QDateTime::currentMSecsSinceEpoch();
        if (id == m_wifiId && at - m_wifiAt < (m_wifiFound ? 30000 : 4000))
            return m_wifiName;
        QProcess p;
        p.start(QStringLiteral("busctl"), {QStringLiteral("--json=short"), QStringLiteral("call"), QStringLiteral("net.connman.iwd"), QStringLiteral("/"),
                                           QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects")});
        if (p.waitForFinished(2000)) {
            const QJsonObject objects = QJsonDocument::fromJson(p.readAllStandardOutput()).object().value(QLatin1String("data")).toArray().first().toObject();
            for (const QJsonValue &obj : objects) {
                const QJsonObject net = obj.toObject().value(QLatin1String("net.connman.iwd.Network")).toObject();
                if (net.value(QLatin1String("Connected")).toObject().value(QLatin1String("data")).toBool()) {
                    name = net.value(QLatin1String("Name")).toObject().value(QLatin1String("data")).toString();
                    m_wifiOpen = net.value(QLatin1String("Type")).toObject().value(QLatin1String("data")).toString() == QLatin1String("open");
                }
            }
        }
        m_wifiFound = !name.isEmpty();
        if (name.isEmpty()) name = QStringLiteral("this Wi-Fi network");
        m_wifiId = id;
        m_wifiName = name;
        m_wifiAt = at;
    } else {
        name = QStringLiteral("this wired network");
    }
    return name;
}

QPair<QString, QString> Service::localNetwork(const QPair<QString, QString> &net) const
{
    if (net.first != QLatin1String("none")) return net;
    QList<zirah::localnet::Link> links;
    for (const QNetworkInterface &i : QNetworkInterface::allInterfaces()) {
        zirah::localnet::Link l;
        l.name = i.name();
        const auto f = i.flags();
        l.up = (f & QNetworkInterface::IsUp) && (f & QNetworkInterface::IsRunning) && !(f & QNetworkInterface::IsLoopBack)
               && !(f & QNetworkInterface::IsPointToPoint);
        const QString sys = QStringLiteral("/sys/class/net/") + i.name();
        QFile type(sys + QStringLiteral("/type"));
        l.card = QFileInfo::exists(sys + QStringLiteral("/device")) && type.open(QIODevice::ReadOnly) && type.readAll().trimmed() == "1";
        for (const QNetworkAddressEntry &e : i.addressEntries())
            if (e.ip().protocol() == QAbstractSocket::IPv4Protocol) l.v4.append({e.ip().toIPv4Address(), e.prefixLength()});
        links.append(l);
    }
    const QString id = zirah::localnet::choose(links);
    if (id.isEmpty()) return net;
    return {id, networkName(id.section(u'/', 0, 0), id)};
}

void Service::scanListeners()
{
    const QList<Socket> sockets = listening();
    QSet<QString> present;
    const auto keyOf = [](const Socket &s) { return s.proto + u'|' + QString::number(s.port) + u'|' + QString::number(s.inode); };
    QHash<quint64, const Socket *> fresh;
    for (const Socket &s : sockets) {
        // (by the socket too: a program restarted between two scans has a new
        // socket on the same port, and must be looked at again, not as the old pid)
        const QString k = keyOf(s);
        present.insert(k);
        if (!m_listeners.contains(k)) fresh.insert(s.inode, &s);
    }
    // The new ones' programs, all in one look through /proc, the oldest
    // first and so many at most (the rest next time: socketpids.h)
    QHash<quint64, uint> want;
    for (const quint64 inode : zirah::socketpids::firstOnes(fresh.keys())) want.insert(inode, fresh.value(inode)->uid);
    const QHash<quint64, uint> pids = zirah::socketpids::find(want);
    for (auto it = pids.cbegin(); it != pids.cend(); ++it) {
        const Socket &s = *fresh.value(it.key());
        m_listeners.insert(keyOf(s), Listener{s.proto, s.port, it.value(), m_ids.identifyPid(it.value())});
    }
    for (auto it = m_listeners.begin(); it != m_listeners.end();) it = present.contains(it.key()) ? std::next(it) : m_listeners.erase(it);
    // Questions about accepting connections that nothing listens behind any
    // more (the app quit or closed that port) go, and their cards with them
    // (incominggone.h)
    {
        QHash<QString, zirah::incoming::Door> asked;
        QSet<QString> answering;
        for (auto it = m_questions.cbegin(); it != m_questions.cend(); ++it) {
            if (it->kind != QLatin1String("in")) continue;
            asked.insert(it.key(), {it->who.key, it->who.uid, it->proto, it->port});
            if (it->answering) answering.insert(it.key());
        }
        if (!asked.isEmpty()) {
            QList<zirah::incoming::Door> listening;
            for (const Listener &l : std::as_const(m_listeners)) listening.append({l.who.key, l.who.uid, l.proto, l.port});
            for (const QString &id : zirah::incoming::gone(asked, answering, listening)) {
                const zirah::incoming::Door d = asked.value(id);
                qInfo("%s stopped listening on %s %u before an answer", qPrintable(d.key), qPrintable(d.proto), unsigned(d.port));
                finish(id, QStringLiteral("gone"));
            }
        }
    }

    const auto net = currentNetwork();
    const auto ludoNet = localNetwork(net);   // Ludo's: a network without a way out too (localnet.h)
    QList<quint16> tcp, udp;
    QHash<quint16, PhoneDoor> phone;
    QSet<uint> phonePids;
    QHash<QString, bool> nearby;   // "uid|proto" open now → only for a while, on a network not trusted
    QHash<QString, QString> phoneLink;   // "uid|proto" open now → why (trusted, hotspot, here)
    QSet<QString> castListening;   // "pid|port" Cast listens on now
    bool friendHere = false;       // a friend may come in (src/friend)
    QHash<QString, bool> ludo;     // Ludo's door open now: "uid|proto" → only for this game, on a network not trusted
    QSet<uint> ludoHosts;          // people whose Ludo hosts a game (listens on TCP 8150) now
    for (const Listener &l : std::as_const(m_listeners)) {
        // Zirah Remote's line: its door (UDP 4741) opens by remote desktop's own
        // rules below, only while it's on; the names it gives and hears on this
        // network (mDNS, 5353, which the firewall lets in anyway) aren't asked about
        if (isRemoteLine(l)) continue;
        // Phone scanning: the person started it on purpose in Zirah Scan, and
        // its helper listens only while the one-time code shows, so it isn't
        // asked about. Its port opens on a network they trust, and nowhere
        // else; elsewhere it stays shut (the helper doesn't listen there).
        if (isPhoneDoor(l)) {
            phonePids.insert(l.pid);
            if (net.first != QLatin1String("none") && m_remote.trusted(net.first) && !m_phoneShut.contains(l.pid)) {
                tcp.append(l.port);
                phone.insert(l.port, m_phoneDoors.value(l.port, PhoneDoor{l.port, l.who.uid, l.pid, net.second, now()}));
            }
            continue;
        }
        // Nearby Share: the person chose who may send, and its own card asks
        // before anything is saved, so it isn't asked about either. Port
        // 53317 (TCP for transfers, UDP for devices announcing themselves)
        // opens on networks they trust, and on another one only while they
        // opened it there for a while (NearbyHere); elsewhere it stays shut.
        if (isNearbyDoor(l)) {
            const auto here = m_nearbyHere.value(l.who.uid);
            const bool hereNow = !net.first.isEmpty() && here.first == net.first && here.second > now();
            if (net.first != QLatin1String("none") && (m_remote.trusted(net.first) || hereNow)) {
                QList<quint16> &list = l.proto == QLatin1String("tcp") ? tcp : udp;
                if (!list.contains(l.port)) list.append(l.port);
                nearby.insert(QString::number(l.who.uid) + u'|' + l.proto, hereNow && !m_remote.trusted(net.first));
            }
            continue;
        }
        // Ludo: it listens on TCP 8150 only while it hosts a game (and lets
        // each player in itself), and on UDP 8150 while it hosts or its Games
        // nearby looks. It isn't asked about: the port opens on networks the
        // person trusts, and on another one only after "Open here for this
        // game" there (LudoHere), until that game's door closes. Elsewhere it
        // stays shut, and it never opens to the tailnet (below).
        if (isLudoDoor(l)) {
            if (l.proto == QLatin1String("tcp")) ludoHosts.insert(l.who.uid);
            const bool trusted = ludoNet.first != QLatin1String("none") && m_remote.trusted(ludoNet.first);
            if (zirah::ludodoor::opens(ludoNet.first, trusted, m_ludoHere.value(l.who.uid), now())) {
                QList<quint16> &list = l.proto == QLatin1String("tcp") ? tcp : udp;
                if (!list.contains(l.port)) list.append(l.port);
                ludo.insert(QString::number(l.who.uid) + u'|' + l.proto, !trusted);
            }
            continue;
        }
        // Zirah Phone: phones (KDE Connect) reach its engine on networks the
        // person trusts, on a linked phone's own hotspot they said yes to, and
        // elsewhere only while they opened it for a while; it's never asked about
        if (isPhoneLinkDoor(l)) {
            const QString why = net.first == QLatin1String("none") ? QString() : phoneLinkWhy(l.who.uid, net.first);
            if (!why.isEmpty()) {
                QList<quint16> &list = l.proto == QLatin1String("tcp") ? tcp : udp;
                if (!list.contains(l.port)) list.append(l.port);
                phoneLink.insert(QString::number(l.who.uid) + u'|' + l.proto, why);
            }
            continue;
        }
        // Help from a friend: it listens only while a code the person asked for lives
        // (ten minutes) and while that friend is there, and lets in nobody without it.
        // Its own port opens for as long; what else it has (names on this network) isn't asked about
        if (isFriendLine(l)) {
            if (l.port == kFriendPort && net.first != QLatin1String("none")) {
                QList<quint16> &list = l.proto == QLatin1String("tcp") ? tcp : udp;
                if (!list.contains(l.port)) list.append(l.port);
                friendHere = true;
            }
            continue;
        }
        // Cast: it listens only while something is cast, on a port of its own
        // for the TV (or 7236 for a Miracast display). It isn't asked about
        // and never opens to everyone: only the screen Cast named
        // (CastDoor) may reach it, through cast_peers, below.
        if (isCastDoor(l)) {
            castListening.insert(QString::number(l.pid) + u'|' + QString::number(l.port));
            continue;
        }
        QJsonObject decision;
        for (const QJsonValue &v : std::as_const(m_incoming)) {
            const QJsonObject d = v.toObject();
            if (d.value(QLatin1String("key")).toString() == l.who.key && uint(d.value(QLatin1String("uid")).toInteger()) == l.who.uid
                && d.value(QLatin1String("proto")).toString() == l.proto && d.value(QLatin1String("port")).toInt() == l.port)
                decision = d;
        }
        if (decision.isEmpty()) {
            const QString asked = l.who.key + u'|' + l.proto + QString::number(l.port) + u'|' + QString::number(l.pid);
            if (m_askedListeners.contains(asked) || !l.who.valid()) continue;
            m_askedListeners.insert(asked);
            Question q;
            q.kind = QStringLiteral("in");
            q.who = l.who;
            q.proto = l.proto;
            q.port = l.port;
            q.json = QJsonObject{{"uid", qint64(l.who.uid)}, {"kind", "in"}, {"app", appJson(l.who)}, {"port", l.port}, {"proto", l.proto},
                                 {"network", QJsonObject{{"id", net.first}, {"name", net.second}}}};
            openQuestion(q, nullptr);
            continue;
        }
        if (decision.value(QLatin1String("verdict")).toString() != QLatin1String("allow")) continue;
        const QJsonArray nets = decision.value(QLatin1String("networks")).toArray();
        if (!nets.contains(QStringLiteral("*")) && !nets.contains(net.first)) continue;
        (l.proto == QLatin1String("tcp") ? tcp : udp).append(l.port);
    }
    for (quint16 port : m_remote.ports(net.first)) if (!tcp.contains(port)) tcp.append(port);
    for (quint16 port : m_remote.portsUdp(net.first)) if (!udp.contains(port)) udp.append(port);
    // Zirah Remote for networks without UDP: TCP 443 goes to its line's TCP
    // port (4741), while remote desktop may be reached here, and only while
    // the line itself listens there; never where another program (a web
    // server, a box's) takes 443 itself. 4741 is never opened as it is: the
    // firewall lets in on it only what it sent there from 443.
    {
        bool web = false;
        QString takenBy;
        if (m_remote.webDoor(net.first)) {
            bool lineTcp = false, otherOn4741 = false;
            for (const Listener &l : std::as_const(m_listeners)) {
                if (l.proto != QLatin1String("tcp")) continue;
                if (l.port == 4741) (isRemoteLine(l) ? lineTcp : otherOn4741) = true;
                else if (l.port == 443) takenBy = l.who.name.isEmpty() ? l.who.key : l.who.name;
            }
            web = lineTcp && !otherOn4741 && takenBy.isEmpty();
        }
        if (takenBy != m_webTakenBy) {
            if (!takenBy.isEmpty())
                log(QStringLiteral("rule"), QStringLiteral("Zirah Remote isn’t reached over TCP 443 here: %1 listens on that port itself").arg(takenBy));
            m_webTakenBy = takenBy;
        }
        if (!m_remoteWebSet || web != m_remoteWeb) {
            // (a firewall from before 0.9.13 has no remote_web set: tried once, not
            // every tick. nft failing otherwise: not marked done, so the next look
            // tries again, and a 443 that should be shut doesn't stay open)
            bool missing = false;
            const bool set = netfilter::setRemoteWeb(web, &missing);
            if (set) {
                if (m_remoteWebSet || web)
                    log(web ? QStringLiteral("allowed") : QStringLiteral("rule"),
                        web ? QStringLiteral("Zirah Remote may be reached over TCP 443 on %1").arg(net.second)
                            : QStringLiteral("Zirah Remote is no longer reached over TCP 443"));
                m_remoteWebSet = true;
                m_remoteWeb = web;
            } else if (missing) {
                if (!m_remoteWebSet) qWarning("zirah-securityd: the firewall has no remote_web set (one from before 0.9.13)");
                m_remoteWebSet = true;
                m_remoteWeb = web;
            } else {
                qWarning("zirah-securityd: the firewall's remote_web couldn't be changed; tried again at the next look");
            }
        }
    }
    // The tailnet, when the person lets it reach this computer: what they
    // share on a network they trust (remote login and desktop, Nearby Share,
    // apps allowed on every network), nothing else
    {
        QList<quint16> ttcp, tudp;
        const bool reach = m_tailscale.reach();
        if (reach) {
            for (const Listener &l : std::as_const(m_listeners)) {
                if (isRemoteLine(l) || isPhoneDoor(l) || isCastDoor(l) || isFriendLine(l) || isLudoDoor(l)) continue;
                QList<quint16> &list = l.proto == QLatin1String("tcp") ? ttcp : tudp;
                if (isNearbyDoor(l)) { if (!list.contains(l.port)) list.append(l.port); continue; }
                for (const QJsonValue &v : std::as_const(m_incoming)) {
                    const QJsonObject d = v.toObject();
                    if (d.value(QLatin1String("key")).toString() == l.who.key && uint(d.value(QLatin1String("uid")).toInteger()) == l.who.uid
                        && d.value(QLatin1String("proto")).toString() == l.proto && d.value(QLatin1String("port")).toInt() == l.port
                        && d.value(QLatin1String("verdict")).toString() == QLatin1String("allow")
                        && d.value(QLatin1String("networks")).toArray().contains(QStringLiteral("*")) && !list.contains(l.port))
                        list.append(l.port);
                }
            }
            for (quint16 port : m_remote.portsTrusted()) if (!ttcp.contains(port)) ttcp.append(port);
            for (quint16 port : m_remote.portsTrustedUdp()) if (!tudp.contains(port)) tudp.append(port);
        }
        std::sort(ttcp.begin(), ttcp.end());
        std::sort(tudp.begin(), tudp.end());
        if (!m_tailSet || reach != m_tailReach || ttcp != m_tailTcp || tudp != m_tailUdp) {
            // (a firewall from before 4 Dec has no tailnet sets: tried once, not every tick)
            if (!netfilter::setTailnet(reach, ttcp, tudp) && !m_tailSet) qWarning("zirah-securityd: the firewall has no tailnet sets");
            m_tailSet = true;
            m_tailReach = reach;
            m_tailTcp = ttcp;
            m_tailUdp = tudp;
        }
    }
    std::sort(tcp.begin(), tcp.end());
    std::sort(udp.begin(), udp.end());
    // (a port can have two sockets, IPv4 and IPv6: once each in the firewall)
    tcp.erase(std::unique(tcp.begin(), tcp.end()), tcp.end());
    udp.erase(std::unique(udp.begin(), udp.end()), udp.end());
    if (tcp != m_openTcp || udp != m_openUdp) {
        m_openTcp = tcp;
        m_openUdp = udp;
        netfilter::setOpenPorts(tcp, udp);
    }
    m_phoneShut.intersect(phonePids);
    bool phoneChanged = false;
    for (const PhoneDoor &d : std::as_const(phone)) {
        if (m_phoneDoors.contains(d.port)) continue;
        log(QStringLiteral("allowed"), QStringLiteral("Phone scanning opened port %1 on %2").arg(d.port).arg(d.network));
        phoneChanged = true;
    }
    for (const PhoneDoor &d : std::as_const(m_phoneDoors)) {
        if (phone.contains(d.port)) continue;
        log(QStringLiteral("rule"), QStringLiteral("Phone scanning closed port %1").arg(d.port));
        phoneChanged = true;
    }
    if (phoneChanged) {
        m_phoneDoors = phone;
        emit Changed();   // Security Center and the top bar show it while it's open
    }
    // Cast's doors: each screen Cast named, to a port it still listens on
    QSet<QString> castOpen;
    QList<QPair<QString, quint16>> castPeers;
    for (auto it = m_castDoors.begin(); it != m_castDoors.end();) {
        if (!castListening.contains(QString::number(it->pid) + u'|' + QString::number(it->port))) {
            it = m_castDoors.erase(it);   // Cast stopped listening (or quit): the door goes
            continue;
        }
        if (net.first != QLatin1String("none")) {
            castOpen.insert(it.key());
            castPeers.append({it->peer, it->port});
        }
        ++it;
    }
    if (castOpen != m_castOpen) {
        for (const QString &k : castOpen)
            if (!m_castOpen.contains(k)) log(QStringLiteral("allowed"), QStringLiteral("Cast let %1 reach port %2").arg(k.section(u'|', 0, 0), k.section(u'|', 1)));
        for (const QString &k : std::as_const(m_castOpen))
            if (!castOpen.contains(k)) log(QStringLiteral("rule"), QStringLiteral("Cast closed port %2 to %1").arg(k.section(u'|', 0, 0), k.section(u'|', 1)));
        m_castOpen = castOpen;
        netfilter::setCastPeers(castPeers);
    }
    if (phoneLink != m_phoneLinkOpen) {
        const bool was = !m_phoneLinkOpen.isEmpty(), is = !phoneLink.isEmpty();
        if (is && !was) log(QStringLiteral("allowed"), QStringLiteral("Zirah Phone may be reached on %1 (%2)").arg(net.second, phoneLink.cbegin().value()));
        if (was && !is) log(QStringLiteral("rule"), QStringLiteral("Zirah Phone's door closed"));
        m_phoneLinkOpen = phoneLink;
        emit Changed();
    }
    if (friendHere != m_friendOpen) {
        if (friendHere) log(QStringLiteral("allowed"), QStringLiteral("Help from a friend opened port %1 on %2").arg(kFriendPort).arg(net.second));
        else log(QStringLiteral("rule"), QStringLiteral("Help from a friend closed port %1").arg(kFriendPort));
        m_friendOpen = friendHere;
    }
    if (nearby != m_nearbyOpen) {
        const bool was = !m_nearbyOpen.isEmpty(), is = !nearby.isEmpty();
        if (is && !was) log(QStringLiteral("allowed"), QStringLiteral("Nearby Share opened port %1 on %2").arg(kNearbyPort).arg(net.second));
        if (was && !is) log(QStringLiteral("rule"), QStringLiteral("Nearby Share closed port %1").arg(kNearbyPort));
        m_nearbyOpen = nearby;
        emit Changed();
    }
    // "Open here for this game" lasts as long as that game's door: once Ludo
    // stops hosting (or the time runs out), the next game asks again
    for (auto it = m_ludoHere.begin(); it != m_ludoHere.end();)
        it = zirah::ludodoor::keep(it.value(), ludoHosts.contains(it.key()), now()) ? std::next(it) : m_ludoHere.erase(it);
    if (ludo != m_ludoOpen) {
        const bool was = !m_ludoOpen.isEmpty(), is = !ludo.isEmpty();
        if (is && !was) log(QStringLiteral("allowed"), QStringLiteral("Ludo opened port %1 on %2").arg(zirah::ludodoor::kPort).arg(ludoNet.second));
        if (was && !is) log(QStringLiteral("rule"), QStringLiteral("Ludo closed port %1").arg(zirah::ludodoor::kPort));
        m_ludoOpen = ludo;
        emit Changed();
    }
}

// Ludo, as installed, run by a person, on its own port, and not steered (as
// isPhoneDoor checks): anything else on 8150 is asked about like any program
bool Service::isLudoDoor(const Listener &l) const
{
    return zirah::ludodoor::isLudoPort(l.proto, l.port) && l.who.valid() && l.who.uid >= 1000 && isProgram(l.pid, kLudoProgram);
}

// The line to a friend who helps, as installed, run by a person, and not
// steered (as isPhoneDoor checks)
bool Service::isFriendLine(const Listener &l) const { return l.who.valid() && l.who.uid >= 1000 && isProgram(l.pid, kFriendLine); }
bool Service::isRemoteLine(const Listener &l) const { return l.who.valid() && l.who.uid >= 1000 && isProgram(l.pid, kRemoteLine); }

// Cast's service, as installed, run by a person, and not steered (as
// isPhoneDoor checks); TCP only, never a system port
bool Service::isCastDoor(const Listener &l) const
{
    if (l.proto != QLatin1String("tcp") || l.port < 1024 || !l.who.valid() || l.who.uid < 1000) return false;
    return isCastProgram(l.pid);
}

// /usr/bin/zirah-cast itself, not traced, and started without LD_ variables
bool Service::isCastProgram(uint pid) const { return isProgram(pid, kCastProgram); }

bool Service::isProgram(uint pid, const QString &program) const
{
    if (QFileInfo(QStringLiteral("/proc/%1/exe").arg(pid)).symLinkTarget() != program) return false;
    QFile status(QStringLiteral("/proc/%1/status").arg(pid));
    if (!status.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &line : status.readAll().split('\n'))
        if (line.startsWith("TracerPid:") && line.mid(10).trimmed() != "0") return false;
    QFile environ(QStringLiteral("/proc/%1/environ").arg(pid));
    if (!environ.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &kv : environ.read(1 << 20).split('\0'))
        if (kv.startsWith("LD_")) return false;
    return true;
}

// ---- Zirah Remote's line in the app firewall (linerules.h) -------------------------

QList<quint16> Service::lineSelfPorts()
{
    QList<quint16> out;
    const uint owner = m_remote.desktopOwner();
    if (!m_remote.desktopOn() || owner < 1000) {
        m_lineSelf.clear();
        return out;
    }
    QFile f(QStringLiteral("/proc/net/udp"));
    if (!f.open(QIODevice::ReadOnly)) return out;
    QSet<quint64> present;
    QHash<quint64, quint16> fresh;   // socket inode → its port, not looked at yet
    for (const QByteArray &row : f.readAll().split('\n').mid(1)) {   // readAll: /proc, size 0
        const QList<QByteArray> w = row.simplified().split(' ');
        if (w.size() < 10) continue;
        // (bound to 127.0.0.1, not connected, the owner's)
        const QList<QByteArray> local = w[1].split(':');
        if (local.value(0) != "0100007F" || w[2] != "00000000:0000" || w[3] != "07" || w[7].toUInt() != owner) continue;
        const quint16 port = quint16(local.value(1).toUInt(nullptr, 16));
        const quint64 inode = w[9].toULongLong();
        if (port < 1024 || inode == 0) continue;
        present.insert(inode);
        const auto it = m_lineSelf.constFind(inode);
        if (it == m_lineSelf.cend()) fresh.insert(inode, port);
        else if (*it && !out.contains(*it)) out << *it;
    }
    // The new ones, all in one look through /proc, the oldest first and so
    // many at most (the rest next time), each program looked at once
    // (socketpids.h): the owner's programs can open as many as they like
    QHash<quint64, uint> want;
    for (const quint64 inode : zirah::socketpids::firstOnes(fresh.keys())) want.insert(inode, owner);
    const QHash<quint64, uint> pids = zirah::socketpids::find(want);
    QHash<uint, bool> isLine;
    for (auto w = want.cbegin(); w != want.cend(); ++w) {
        const uint pid = pids.value(w.key());
        if (pid && !isLine.contains(pid)) isLine.insert(pid, isProgram(pid, kRemoteLine));
        const quint16 port = pid && isLine.value(pid) ? fresh.value(w.key()) : quint16(0);
        m_lineSelf.insert(w.key(), port);
        if (port && !out.contains(port)) out << port;
    }
    for (auto it = m_lineSelf.begin(); it != m_lineSelf.end();) it = present.contains(it.key()) ? std::next(it) : m_lineSelf.erase(it);
    std::sort(out.begin(), out.end());
    return out;
}

linerules::Want Service::lineWant() const
{
    const uint owner = m_remote.desktopOwner();
    bool blocked = false;
    for (const QJsonObject &r : zirahRules()) {
        const QJsonObject m = r.value(QLatin1String("meta")).toObject();
        if (m.value(QLatin1String("key")).toString() == QLatin1String("zirah:remote") && uint(m.value(QLatin1String("uid")).toInteger()) == owner
            && m.value(QLatin1String("verdict")).toString() == QLatin1String("deny") && m.value(QLatin1String("scope")).toString() == QLatin1String("any")
            && r.value(QLatin1String("enabled")).toBool())
            blocked = true;
    }
    linerules::Want w;
    w.program = kRemoteLine;
    w.owner = owner;
    w.may = owner >= 1000 && !blocked;
    w.selfPorts = m_lineSelfPorts;
    if (m_remote.relayActive(currentNetwork().first)) {
        w.relayIps = m_remote.relayIps();
        w.relayPort = m_remote.relay().port;
        w.relayHost = m_remote.relay().host;
    }
    return w;
}

void Service::lineRules()
{
    const linerules::Want w = lineWant();
    QDir().mkpath(kRules);
    for (const auto &[name, want] : linerules::rules(w)) {
        // (written only when what it says changed: the engine reloads a file each time it's written to)
        const QString file = kRules + u'/' + name + QStringLiteral(".json");
        if (want.isEmpty()) {
            QFile::remove(file);
            continue;
        }
        QJsonObject old = readJson(file);
        old.remove(QStringLiteral("created"));
        old.remove(QStringLiteral("updated"));
        if (old == want) continue;
        QJsonObject rule = want;
        const QString stamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        rule.insert(QStringLiteral("created"), stamp);
        rule.insert(QStringLiteral("updated"), stamp);
        writeRuleFile(file, QJsonDocument(rule));
    }
    // The same in the kernel's firewall: the line is held there by its scope
    // (FenceRemoteLine), whether the engine runs or not, with a relay or
    // without (then mDNS and its own sockets only)
    const linerules::Fence fence = linerules::fence(w);
    if (const QByteArray script = linerules::fenceScript(fence); script != m_lineFence && netfilter::setRemoteLineFence(fence)) m_lineFence = script;
}

QString Service::FenceRemoteLine(uint pid)
{
    if (!fromShell()) return QStringLiteral("no");
    const uint uid = callerUid();
    if (!calledFromDBus() || uid < 1000 || uid != m_remote.desktopOwner() || pid < 2)
        return QStringLiteral("not the line of the person who turned remote desktop on");
    const QDBusReply<uint> shell = connection().interface()->servicePid(message().service());
    if (!shell.isValid()) return QStringLiteral("no");
    // (systemd-run moves itself to the scope before it starts the seal, so
    // the shell asks as soon as it has started it, and the answer waits)
    setDelayedReply(true);
    const QDBusMessage call = message();
    const qint64 until = QDateTime::currentMSecsSinceEpoch() + 3000;
    auto *wait = new QTimer(this);
    connect(wait, &QTimer::timeout, this, [this, wait, call, bus = connection(), pid, uid, shell = shell.value(), until]() mutable {
        QString why = fenceLine(pid, uid, shell);
        if (why == QLatin1String("wait")) {
            if (QDateTime::currentMSecsSinceEpoch() < until) return;
            why = QStringLiteral("its scope wasn't there in 3 seconds");
        }
        wait->stop();
        wait->deleteLater();
        bus.send(call.createReply(why));
    });
    wait->start(20);
    return {};
}

QString Service::fenceLine(uint pid, uint uid, uint shell)
{
    // The shell's own child, running as its person
    QFile status(QStringLiteral("/proc/%1/status").arg(pid));
    if (!status.open(QIODevice::ReadOnly)) return QStringLiteral("the line isn't running");
    uint parent = 0;
    bool theirs = false;
    for (const QByteArray &l : status.readAll().split('\n')) {
        if (l.startsWith("PPid:")) parent = l.mid(5).trimmed().toUInt();
        if (l.startsWith("Uid:")) {
            const QList<QByteArray> ids = l.mid(4).simplified().split(' ');
            theirs = ids.size() == 4 && ids.at(0).toUInt() == uid && ids.at(1).toUInt() == uid;
        }
    }
    if (parent != shell || !theirs) return QStringLiteral("that isn't the shell's own line");
    QFile cgroup(QStringLiteral("/proc/%1/cgroup").arg(pid));
    if (!cgroup.open(QIODevice::ReadOnly)) return QStringLiteral("the line isn't running");
    const QString scope = linerules::scopeOf(cgroup.readAll(), uid);
    if (scope.isEmpty()) return QStringLiteral("wait");
    // (the rules that hold it by its scope there, as Zirah has them: a set
    // alone holds nothing)
    // (the library that writes them not loaded: a reason of its own)
    if (const QString why = lineTableWhy(); !why.isEmpty())
        return why.startsWith(QLatin1String("the firewall's library")) ? why : QStringLiteral("the firewall isn't as Zirah has it: ") + why;
    // Added to the ones in remote_line (never emptied: another line's scope,
    // one stopping while this one starts, stays held)
    if (!netfilter::addRemoteLineScopes({scope})) return QStringLiteral("the firewall didn't take its scope");
    QStringList kept{scope};
    for (const QString &s : std::as_const(m_lineScopes))
        if (s != scope && QFileInfo(QStringLiteral("/sys/fs/cgroup/") + s).isDir()) kept << s;
    m_lineScopes = kept;
    // And where it may go, loaded again (the sets may have been emptied)
    m_lineFence.clear();
    lineRules();
    if (m_lineFence.isEmpty()) return QStringLiteral("the firewall didn't take where it may go");
    qInfo("zirah-securityd: Zirah Remote's line (%u) is held in the firewall%s: %s", pid, m_lineFence.contains(" . tcp . 443") ? " to its relay" : "",
          qPrintable(scope));
    return {};
}

QStringList Service::lineScopesThere()
{
    // The ones it put there, still there; and the person's line scopes that
    // hold the line itself now (fenced before this service started again,
    // which it didn't keep). An empty folder, or one of the person's other
    // programs, has nothing of the line to hold: such ones are left out, so
    // they never push a real line past the 16
    QStringList there;
    for (const QString &s : std::as_const(m_lineScopes))
        if (!there.contains(s) && QFileInfo(QStringLiteral("/sys/fs/cgroup/") + s).isDir()) there << s;
    const uint uid = m_remote.desktopOwner();
    if (uid < 1000) return there;
    const QString slice = QStringLiteral("user.slice/user-%1.slice/user@%1.service/app.slice").arg(uid);
    int found = 0;
    for (const QString &d : QDir(QStringLiteral("/sys/fs/cgroup/") + slice).entryList({QStringLiteral("zirah-remote-line-*.scope")}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (found >= 16) break;
        const QString s = slice + u'/' + d;
        if (there.contains(s) || linerules::scopeOf("0::/" + s.toUtf8(), uid).isEmpty() || !holdsLine(s)) continue;
        there << s;
        ++found;
    }
    return there;
}

bool Service::holdsLine(const QString &scope) const
{
    // (the line is its scope's first process: its first few looked at, whole
    // lines only)
    QFile procs(QStringLiteral("/sys/fs/cgroup/") + scope + QStringLiteral("/cgroup.procs"));
    if (!procs.open(QIODevice::ReadOnly)) return false;
    const QList<QByteArray> pids = procs.read(4096).split('\n');
    for (qsizetype i = 0; i < std::min<qsizetype>(8, pids.size() - 1); ++i)
        if (const uint pid = pids.at(i).toUInt(); pid > 1 && isProgram(pid, kRemoteLine)) return true;
    return false;
}

QStringList Service::holdScopes(const QStringList &scopes)
{
    // In one go, else one by one (one gone meanwhile, and nft takes none of
    // a go): those it couldn't hold that are still there
    if (netfilter::addRemoteLineScopes(scopes)) return {};
    QStringList missed;
    for (const QString &s : scopes)
        if (!netfilter::addRemoteLineScopes({s}) && QFileInfo(QStringLiteral("/sys/fs/cgroup/") + s).isDir()) missed << s;
    return missed;
}

QStringList Service::refence()
{
    // Added to what's in remote_line, never emptied first (only those still
    // there: nft takes no cgroup that isn't, and a gone one has nothing left
    // to hold), and where the line may go loaded again. What it couldn't
    // hold: all of them when where it may go wasn't taken
    const QStringList there = lineScopesThere();
    m_lineScopes = there;
    const QStringList missed = holdScopes(there);
    m_lineFence.clear();
    lineRules();
    if (!there.isEmpty() && m_lineFence.isEmpty()) return there;
    return missed;
}

QString Service::lineTableWhy()
{
    // The line's table: this service's (taken again if it was left without
    // an owner; refused when another program owns it), and its rules as
    // Zirah has them, else made so again (in one go; from nothing, with the
    // line's scopes and where it may go, when a set there has another type).
    // Only while it had no owner could anyone else have changed it
    if (!netfilter::lineLibraryLoaded()) return QStringLiteral("the firewall's library couldn't be loaded");
    if (!netfilter::takeLineTable() && !netfilter::makeLineTable()) return QStringLiteral("another program has the line's table");
    QString why = linerules::chainsWhy(netfilter::listLineChain(QStringLiteral("output")), netfilter::listLineChain(QStringLiteral("remote_line_out")));
    if (why.isEmpty()) return {};
    // (at most once a minute: till then no line is held, and it's said once)
    const qint64 now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (!linerules::remakeDue(m_lineRemadeAt, now)) {
        if (!m_lineRemakeWaits) qWarning("zirah-securityd: Zirah Remote's line's table isn't as Zirah has it (%s), and was made so again %lld s ago: "
                                         "it's made so again once a minute at most, and no line is held till then",
                                         qPrintable(why), static_cast<long long>((now - m_lineRemadeAt) / 1000));
        m_lineRemakeWaits = true;
        return why;
    }
    m_lineRemakeWaits = false;
    qWarning("zirah-securityd: Zirah Remote's line's table isn't as Zirah has it (%s): made so again", qPrintable(why));
    if (!netfilter::makeLineTable()) {
        // (the scopes that are there now: nft takes none that isn't)
        m_lineFence.clear();
        const linerules::Fence fence = linerules::fence(lineWant());
        if (netfilter::remakeLineTable(lineScopesThere(), fence)) m_lineFence = linerules::fenceScript(fence);
    }
    return linerules::chainsWhy(netfilter::listLineChain(QStringLiteral("output")), netfilter::listLineChain(QStringLiteral("remote_line_out")));
}

void Service::checkFence()
{
    // A look (the firewall loaded again or changed, or the minute's): the
    // line's table as Zirah has it, and each of its scopes in remote_line?
    const QStringList there = lineScopesThere();
    m_lineScopes = there;
    const QString why = lineTableWhy();
    if (why.isEmpty()) dropGoneScopes(there);
    if (there.isEmpty()) return;
    if (!why.isEmpty()) {
        qWarning("zirah-securityd: the firewall isn't as Zirah has it (%s), so it can't hold Zirah Remote's line", qPrintable(why));
        stopUnheld(there);
        return;
    }
    // Where it may go: just what its rules say (an element put in by hand
    // while the table had no owner, say, isn't noticed otherwise: the
    // kernel's messages of elements put in aren't looked at), else written
    // again, in one go
    if (!linerules::fenceIs(linerules::fence(lineWant()), netfilter::listLineSet(QStringLiteral("remote_line4")),
                            netfilter::listLineSet(QStringLiteral("remote_line6")))) {
        qWarning("zirah-securityd: where Zirah Remote's line may go wasn't as Zirah has it: written again");
        m_lineFence.clear();
        lineRules();
        if (m_lineFence.isEmpty()) {
            stopUnheld(there);
            return;
        }
    }
    bool all = true;
    for (const QString &s : there) all = all && netfilter::remoteLineHas(s);
    if (all) return;
    qWarning("zirah-securityd: Zirah Remote's line wasn't held in the firewall any more: held again");
    stopUnheld(refence());
}

void Service::dropGoneScopes(const QStringList &there)
{
    // remote_line without its gone scopes (nft gives a gone one's number: it
    // can't name it, or take it out by it), else they'd stay till the
    // computer starts again: emptied and put back in one go, with the ones
    // still there as it lists them, and THERE, the lines' scopes now. (One
    // gone meanwhile: nft takes none of it, so all stay till the next look)
    QStringList keep;
    if (!linerules::goneListed(netfilter::listLineSet(QStringLiteral("remote_line")), &keep)) return;
    for (const QString &s : there)
        if (!keep.contains(s)) keep << s;
    if (netfilter::setRemoteLineScopes(keep))
        qInfo("zirah-securityd: gone scopes of Zirah Remote's lines were taken out of the firewall (%lld there now)", static_cast<long long>(keep.size()));
}

void Service::stopUnheld(const QStringList &scopes)
{
    // Never out without its hold: the line stops (all of its scope; the
    // shell starts it again, and it starts only once it's held)
    if (scopes.isEmpty()) return;
    for (const QString &s : scopes) {
        QFile kill(QStringLiteral("/sys/fs/cgroup/") + s + QStringLiteral("/cgroup.kill"));
        if (kill.open(QIODevice::WriteOnly | QIODevice::Unbuffered)) kill.write("1");
        m_lineScopes.removeAll(s);
    }
    qWarning("zirah-securityd: Zirah Remote's line couldn't be held in the firewall again: it was stopped");
}

void Service::refillSets()
{
    // What this service keeps in the firewall's sets besides the line's
    // (an empty one when it's loaded again), as it is now
    netfilter::setOpenPorts(m_openTcp, m_openUdp);
    if (m_remoteWebSet) netfilter::setRemoteWeb(m_remoteWeb);
    if (m_tailSet) netfilter::setTailnet(m_tailReach, m_tailTcp, m_tailUdp);
    QList<QPair<QString, quint16>> cast;
    for (const QString &k : std::as_const(m_castOpen)) cast.append({k.section(u'|', 0, 0), quint16(k.section(u'|', 1).toUInt())});
    netfilter::setCastPeers(cast);
}

void Service::refillFirewall()
{
    // (the line's table isn't the firewall's: a load leaves it as it is;
    // looked at all the same)
    m_firewallTable = netfilter::firewallTable();
    netfilter::setOffline(m_offline);
    refillSets();
    checkFence();
}

void Service::checkFirewall()
{
    // Loaded again without saying so (nft -f by hand: nftables.service says
    // so itself, FirewallLoaded): a new table, with empty sets
    const qint64 table = netfilter::firewallTable();
    if (table >= 0 && table != m_firewallTable) {
        qInfo("zirah-securityd: the firewall was loaded again: its sets are filled again");
        refillFirewall();
    }
    checkFence();
}

void Service::watchFirewall()
{
    // The kernel says each change to the firewall (nfnetlink's nftables
    // group): a load by hand, a rule taken out or a scope taken out of
    // remote_line is looked at within a moment, not at the next minute
    // (linerules::worthALook: not this service's own writes, nor its other
    // ones to its sets)
    const int fd = ::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_NETFILTER);
    sockaddr_nl a{};
    a.nl_family = AF_NETLINK;
    a.nl_groups = 1u << (NFNLGRP_NFTABLES - 1);
    if (fd < 0 || ::bind(fd, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0) {
        qWarning("zirah-securityd: can't hear the firewall's changes (%s): they're looked for each minute", strerror(errno));
        if (fd >= 0) ::close(fd);
        return;
    }
    m_firewallLook.setSingleShot(true);
    m_firewallLook.setInterval(50);   // (one load is many messages: looked at once)
    connect(&m_firewallLook, &QTimer::timeout, this, &Service::checkFirewall);
    auto *heard = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(heard, &QSocketNotifier::activated, this, [this, fd] {
        alignas(nlmsghdr) static char buf[32768];
        bool changed = false;
        // (this service's own writes aren't looked at: they're as it has them)
        const QList<quint32> own = linerules::ownNetfilterPorts();
        for (;;) {
            const ssize_t got = ::recv(fd, buf, sizeof buf, MSG_DONTWAIT);
            if (got < 0 && errno == EINTR) continue;
            // (more than it could keep: something changed, whatever it was)
            if (got < 0 && errno == ENOBUFS) {
                changed = true;
                continue;
            }
            if (got <= 0) break;
            changed = changed || linerules::worthALook(buf, int(got), own);
        }
        if (changed && !m_firewallLook.isActive()) m_firewallLook.start();
    });
}

void Service::FirewallLoaded()
{
    if (calledFromDBus() && callerUid() != 0) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the firewall's own service can say this."));
        return;
    }
    qInfo("zirah-securityd: the firewall was loaded again: its sets are filled again");
    refillFirewall();
}

// Cast asks for its door: this screen to this port. The caller must be
// Cast's own program, unsteered, and listening on that port itself (looked at
// afresh here); the door closes when it stops listening, or when it says so.
void Service::CastDoor(uint port, const QString &peer, bool open)
{
    if (!calledFromDBus()) return;
    // Its user and its process in one answer (kNoCaller and pid 0 when the bus can't say)
    const zirah::BusCaller who = zirah::busCaller(connection(), message());
    const uint uid = who.uid, pid = who.pid;
    const QHostAddress address(peer);
    if (!who.known() || uid < 1000 || uid == kNoCaller || !isCastProgram(pid)) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only Zirah's Cast opens Cast's doors."));
        return;
    }
    if (port < 1024 || port > 65535 || address.protocol() != QAbstractSocket::IPv4Protocol || address.isLoopback() || address.isMulticast()
        || address.isBroadcast()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("That isn't a screen's address and a port."));
        return;
    }
    const QString key = address.toString() + u'|' + QString::number(port);
    if (open) {
        scanListeners();   // see Cast's new listener now, not in two seconds
        bool listening = false;
        for (const Listener &l : std::as_const(m_listeners))
            listening = listening || (l.pid == pid && l.port == port && l.proto == QLatin1String("tcp"));
        if (!listening) {
            sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Cast isn't listening on port %1.").arg(port));
            return;
        }
        m_castDoors.insert(key, CastDoorEntry{address.toString(), quint16(port), pid, now()});
    } else {
        m_castDoors.remove(key);
    }
    scanListeners();
}

// Nearby Share's background service, as installed, run by a person, on its
// own port, and not steered (as isPhoneDoor checks)
bool Service::isNearbyDoor(const Listener &l) const
{
    // 53317: LocalSend (TCP and UDP); 53318: share by link, the phone's page (TCP)
    const bool port = (l.port == kNearbyPort && (l.proto == QLatin1String("tcp") || l.proto == QLatin1String("udp")))
                      || (l.port == kNearbyPort + 1 && l.proto == QLatin1String("tcp"));
    if (!port || !l.who.valid() || l.who.uid < 1000) return false;
    if (QFileInfo(QStringLiteral("/proc/%1/exe").arg(l.pid)).symLinkTarget() != kNearbyProgram) return false;
    QFile status(QStringLiteral("/proc/%1/status").arg(l.pid));
    if (!status.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &line : status.readAll().split('\n'))
        if (line.startsWith("TracerPid:") && line.mid(10).trimmed() != "0") return false;
    QFile environ(QStringLiteral("/proc/%1/environ").arg(l.pid));
    if (!environ.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &kv : environ.read(1 << 20).split('\0'))
        if (kv.startsWith("LD_")) return false;
    return true;
}

// Zirah Phone's engine, as installed, run by a person, on KDE Connect's
// ports, and not steered (as isPhoneDoor checks). It runs behind
// zirah-seal's walls; root still reads its /proc entries.
bool Service::isPhoneLinkDoor(const Listener &l) const
{
    const bool port = (l.proto == QLatin1String("tcp") && l.port >= 1716 && l.port <= 1764) || (l.proto == QLatin1String("udp") && l.port == 1716);
    if (!port || !l.who.valid() || l.who.uid < 1000) return false;
    if (QFileInfo(QStringLiteral("/proc/%1/exe").arg(l.pid)).symLinkTarget() != kPhoneEngine) return false;
    QFile status(QStringLiteral("/proc/%1/status").arg(l.pid));
    if (!status.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &line : status.readAll().split('\n'))
        if (line.startsWith("TracerPid:") && line.mid(10).trimmed() != "0") return false;
    QFile environ(QStringLiteral("/proc/%1/environ").arg(l.pid));
    if (!environ.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &kv : environ.read(1 << 20).split('\0'))
        if (kv.startsWith("LD_")) return false;
    return true;
}

// ---- Cloud drives' hosts ---------------------------------------------------

namespace {
const QString kCloudService = QStringLiteral("/usr/libexec/zirah-clouds");
const QString kCloudEngine = QStringLiteral("/usr/libexec/zirah/zirah-rclone");
const QString kCloudHosts = QStringLiteral("/usr/share/zirah/cloud-hosts.json");

// "www.example.com" or "*.example.com" (the domain and every name under it)
// as part of a regular expression; "" for anything else
QString hostPattern(QString h)
{
    h = h.trimmed().toLower();
    bool any = false;
    if (h.startsWith(QLatin1String("*."))) { any = true; h = h.mid(2); }
    static const QRegularExpression name(QStringLiteral("^[a-z0-9]([a-z0-9-]{0,62}[a-z0-9])?(\\.[a-z0-9]([a-z0-9-]{0,62}[a-z0-9])?)+$"));
    if (h.size() > 253 || !name.match(h).hasMatch()) return QString();
    const QString exact = QRegularExpression::escape(h);
    return any ? QStringLiteral("([a-z0-9-]+\\.)*") + exact : exact;
}
}

// The caller is zirah-clouds, as installed and unsteered
bool Service::fromCloudService()
{
    if (!calledFromDBus()) return true;
    // Its user and its process in one answer (kNoCaller and pid 0 when the bus can't say)
    const zirah::BusCaller who = zirah::busCaller(connection(), message());
    const uint uid = who.uid, pid = who.pid;
    bool ok = who.known() && uid >= 1000 && uid != kNoCaller && QFileInfo(QStringLiteral("/proc/%1/exe").arg(pid)).symLinkTarget() == kCloudService;
    if (ok) {
        QFile status(QStringLiteral("/proc/%1/status").arg(pid));
        ok = status.open(QIODevice::ReadOnly);
        for (const QByteArray &line : status.readAll().split('\n'))
            if (line.startsWith("TracerPid:") && line.mid(10).trimmed() != "0") ok = false;
        QFile environ(QStringLiteral("/proc/%1/environ").arg(pid));
        ok = ok && environ.open(QIODevice::ReadOnly);
        for (const QByteArray &kv : environ.read(1 << 20).split('\0'))
            if (kv.startsWith("LD_")) ok = false;
    }
    if (!ok) sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only Zirah's cloud drives service sets its hosts."));
    return ok;
}

// The cloud engine's walls in the app firewall (OpenSnitch rules, in the
// engine's own files, not the person's answers): for this person, the engine
// may reach its drives' hosts (allow, first: "precedence"), and is refused
// everywhere else (reject; a refusal beats the allow Zirah's own programs
// get at Standard). Nothing set: the three rules go.
void Service::CloudHosts(const QString &json)
{
    if (!fromCloudService()) return;
    const uint uid = callerUid();
    const QJsonObject in = QJsonDocument::fromJson(json.toUtf8()).object();
    const QJsonObject known = readJson(kCloudHosts).value(QLatin1String("services")).toObject();
    QStringList patterns, ips, shown;
    for (const QJsonValue &k : in.value(QLatin1String("kinds")).toArray()) {
        const QJsonObject service = known.value(k.toString()).toObject();
        for (const QJsonValue &h : service.value(QLatin1String("hosts")).toArray()) {
            const QString p = hostPattern(h.toString());
            if (!p.isEmpty() && !patterns.contains(p)) { patterns << p; shown << h.toString(); }
        }
    }
    for (const QJsonValue &h : in.value(QLatin1String("hosts")).toArray()) {
        const QString host = h.toString().trimmed();
        if (host.startsWith(u'*')) continue;   // (servers by name only, never "everything under")
        const QHostAddress address(host);
        if (!address.isNull()) {
            if (!ips.contains(address.toString())) { ips << address.toString(); shown << address.toString(); }
            continue;
        }
        const QString p = hostPattern(host);
        if (!p.isEmpty() && !patterns.contains(p)) { patterns << p; shown << host.toLower(); }
        if (patterns.size() + ips.size() > 200) break;
    }
    const QString base = kRules + QStringLiteral("/%1-fxclouds-%2-%3.json");
    const QString allowHosts = base.arg(QStringLiteral("040")).arg(uid).arg(QStringLiteral("hosts"));
    const QString allowIps = base.arg(QStringLiteral("041")).arg(uid).arg(QStringLiteral("addresses"));
    const QString others = base.arg(QStringLiteral("060")).arg(uid).arg(QStringLiteral("others"));
    if (patterns.isEmpty() && ips.isEmpty()) {
        for (const QString &f : {allowHosts, allowIps, others}) QFile::remove(f);
        g_keptAt = 0;
        return;
    }
    // The person blocked Cloud drives altogether (Network Monitor, the app
    // firewall): that stays; nothing is let through here
    bool blocked = false;
    for (const QJsonObject &r : zirahRules()) {
        const QJsonObject m = r.value(QLatin1String("meta")).toObject();
        if (m.value(QLatin1String("key")).toString() == QLatin1String("zirah:clouds") && uint(m.value(QLatin1String("uid")).toInteger()) == uid
            && m.value(QLatin1String("verdict")).toString() == QLatin1String("deny") && m.value(QLatin1String("scope")).toString() == QLatin1String("any")
            && r.value(QLatin1String("enabled")).toBool())
            blocked = true;
    }
    const QJsonObject who{{"type", "regexp"}, {"operand", "process.path"}, {"sensitive", false},
                          {"data", QStringLiteral("^(%1|%2)$").arg(QRegularExpression::escape(kCloudEngine), QRegularExpression::escape(kCloudService))},
                          {"list", QJsonValue::Null}};
    const QJsonObject user = simple(QStringLiteral("user.id"), QString::number(uid));
    const QJsonObject meta{{"clouds", 1}, {"uid", qint64(uid)}, {"name", "Cloud drives"}, {"hosts", QJsonArray::fromStringList(shown)}, {"since", now()}};
    const QString name = QStringLiteral("%1-fxclouds-%2-%3");
    if (!blocked && !patterns.isEmpty()) {
        const QJsonObject dest{{"type", "regexp"}, {"operand", "dest.host"}, {"sensitive", false},
                               {"data", QStringLiteral("^(%1)$").arg(patterns.join(u'|'))}, {"list", QJsonValue::Null}};
        writeRule(name.arg(QStringLiteral("040")).arg(uid).arg(QStringLiteral("hosts")), QStringLiteral("allow"), true, {user, who, dest}, meta, true);
    } else QFile::remove(allowHosts);
    if (!blocked && !ips.isEmpty()) {
        QStringList escaped;
        for (const QString &ip : ips) escaped << QRegularExpression::escape(ip);
        const QJsonObject dest{{"type", "regexp"}, {"operand", "dest.ip"}, {"sensitive", false},
                               {"data", QStringLiteral("^(%1)$").arg(escaped.join(u'|'))}, {"list", QJsonValue::Null}};
        writeRule(name.arg(QStringLiteral("041")).arg(uid).arg(QStringLiteral("addresses")), QStringLiteral("allow"), true, {user, who, dest}, meta, true);
    } else QFile::remove(allowIps);
    writeRule(name.arg(QStringLiteral("060")).arg(uid).arg(QStringLiteral("others")), QStringLiteral("deny"), true, {user, who}, meta);
    g_keptAt = 0;
    log(QStringLiteral("rules"), QStringLiteral("Cloud drives may reach only %1.").arg(shown.join(QStringLiteral(", "))));
}

// The caller is Zirah Phone's bridge, as installed and unsteered
bool Service::fromPhoneBridge()
{
    if (!calledFromDBus()) return true;
    // Its user and its process in one answer (kNoCaller and pid 0 when the bus can't say)
    const zirah::BusCaller who = zirah::busCaller(connection(), message());
    const uint uid = who.uid, pid = who.pid;
    bool ok = who.known() && uid >= 1000 && uid != kNoCaller && QFileInfo(QStringLiteral("/proc/%1/exe").arg(pid)).symLinkTarget() == kPhoneBridge;
    if (ok) {
        QFile status(QStringLiteral("/proc/%1/status").arg(pid));
        ok = status.open(QIODevice::ReadOnly);
        for (const QByteArray &line : status.readAll().split('\n'))
            if (line.startsWith("TracerPid:") && line.mid(10).trimmed() != "0") ok = false;
        QFile environ(QStringLiteral("/proc/%1/environ").arg(pid));
        ok = ok && environ.open(QIODevice::ReadOnly);
        for (const QByteArray &kv : environ.read(1 << 20).split('\0'))
            if (kv.startsWith("LD_")) ok = false;
    }
    if (!ok) sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only Zirah Phone opens its door."));
    return ok;
}

QJsonObject Service::phoneHotspots() const { return readJson(kPhoneHotspots); }

QString Service::phoneLinkWhy(uint uid, const QString &network) const
{
    if (network.isEmpty() || network == QLatin1String("none")) return {};
    if (m_remote.trusted(network)) return QStringLiteral("trusted");
    if (phoneHotspots().value(QString::number(uid)).toArray().contains(network)) return QStringLiteral("hotspot");
    const auto here = m_phoneHere.value(uid);
    if (here.first == network && here.second > now()) return QStringLiteral("here");
    return {};
}

// "Yes, it's my phone's hotspot": the network the computer is on now, for
// this person's phone link only (its engine checked the phone at the router
// by its certificate before asking). Kept until they forget it.
void Service::PhoneHotspot(const QString &network, bool on)
{
    if (!fromPhoneBridge()) return;
    const uint uid = callerUid();
    const auto net = currentNetwork();
    if (on && network != net.first) { sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("That isn't the network this computer is on.")); return; }
    QJsonObject all = phoneHotspots();
    QJsonArray mine = all.value(QString::number(uid)).toArray();
    for (qsizetype i = mine.size() - 1; i >= 0; --i)
        if (mine.at(i).toString() == network) mine.removeAt(i);
    if (on) mine.append(network);
    while (mine.size() > 20) mine.removeFirst();
    all.insert(QString::number(uid), mine);
    writeJson(kPhoneHotspots, QJsonDocument(all));
    log(on ? QStringLiteral("allowed") : QStringLiteral("rule"),
        on ? QStringLiteral("Zirah Phone may be reached on %1 (a linked phone's hotspot)").arg(net.second) : QStringLiteral("Zirah Phone forgot a phone's hotspot"));
    scanListeners();
}

// "Use here for an hour" (Control Panel › Phones › Where it works)
void Service::PhoneHere(int seconds)
{
    if (!fromPhoneBridge()) return;
    const uint uid = callerUid();
    const auto net = currentNetwork();
    if (net.first.isEmpty() || net.first == QLatin1String("none")) return;
    m_phoneHere.insert(uid, {net.first, now() + qBound(60, seconds, 3600)});
    log(QStringLiteral("allowed"), QStringLiteral("Zirah Phone may be reached on %1 for %2 minutes").arg(net.second).arg(qBound(60, seconds, 3600) / 60));
    scanListeners();
}

// "Use here for 10 minutes" in Nearby Share, on a network the person doesn't
// trust: its door opens on this network for that long, for them. No password,
// like phone scanning: the person chose it at the computer, and Nearby Share
// then always asks senders for its code.
void Service::NearbyHere(int seconds)
{
    const uint uid = callerUid();
    if (calledFromDBus() && (uid < 1000 || uid == kNoCaller)) return;
    const auto net = currentNetwork();
    if (net.first.isEmpty() || net.first == QLatin1String("none")) return;
    m_nearbyHere.insert(uid, {net.first, now() + qBound(60, seconds, 3600)});
    log(QStringLiteral("allowed"), QStringLiteral("Nearby Share may be reached on %1 for %2 minutes").arg(net.second).arg(qBound(60, seconds, 3600) / 60));
    scanListeners();
}

// "Open here for this game" in Ludo's waiting room, on a network the person
// doesn't trust: Ludo's door opens on this network, for them, until that
// game's door closes (at most four hours). Only Ludo itself may ask, unsteered,
// and only while it hosts (listens on its TCP port; looked at afresh here).
// No password, like Nearby Share's: the person chose it at the computer, and
// Ludo lets nobody play before they say so, phones only with the code word.
void Service::LudoHere(int seconds)
{
    if (!calledFromDBus()) return;
    // Its user and its process in one answer (kNoCaller and pid 0 when the bus can't say)
    const zirah::BusCaller who = zirah::busCaller(connection(), message());
    const uint uid = who.uid, pid = who.pid;
    if (!who.known() || uid < 1000 || uid == kNoCaller || !isProgram(pid, kLudoProgram)) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only Zirah's Ludo opens Ludo's door."));
        return;
    }
    const auto net = localNetwork(currentNetwork());   // (a network without a way out too: localnet.h)
    if (net.first.isEmpty() || net.first == QLatin1String("none")) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("This computer isn't on a network."));
        return;
    }
    scanListeners();   // see Ludo's listener now, not in two seconds
    bool hosting = false;
    for (const Listener &l : std::as_const(m_listeners))
        hosting = hosting || (l.pid == pid && l.who.uid == uid && l.proto == QLatin1String("tcp") && isLudoDoor(l));
    if (!hosting) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Ludo isn't hosting a game."));
        return;
    }
    const int s = zirah::ludodoor::hereSeconds(seconds);
    m_ludoHere.insert(uid, {net.first, now() + s});
    log(QStringLiteral("allowed"), QStringLiteral("Ludo may be reached on %1 for this game").arg(net.second));
    scanListeners();
}

// The helper Zirah Scan starts for phone scanning, as installed, run by a
// person, and not steered by something else (being traced, or with libraries
// slipped in): a copy elsewhere, or a steered one, is asked about like any
// other program.
bool Service::isPhoneDoor(const Listener &l) const
{
    if (l.proto != QLatin1String("tcp") || l.port < 1024 || !l.who.valid() || l.who.uid < 1000) return false;
    if (QFileInfo(QStringLiteral("/proc/%1/exe").arg(l.pid)).symLinkTarget() != kPhoneHelper) return false;
    QFile status(QStringLiteral("/proc/%1/status").arg(l.pid));
    if (!status.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &line : status.readAll().split('\n'))
        if (line.startsWith("TracerPid:") && line.mid(10).trimmed() != "0") return false;
    QFile environ(QStringLiteral("/proc/%1/environ").arg(l.pid));
    if (!environ.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &kv : environ.read(1 << 20).split('\0'))
        if (kv.startsWith("LD_")) return false;
    return true;
}

// ---- The engine's reports ------------------------------------------------

void Service::events(std::vector<snitch::Event> evs)
{
    QMetaObject::invokeMethod(this, [this, evs = std::move(evs)] {
        for (const snitch::Event &e : evs) {
            if (QHostAddress(e.c.dstIp).isLoopback()) continue;
            const Identity who = m_ids.identify(e.c.pid, e.c.uid, e.c.path, e.c.env, e.c.args, e.c.cwd);
            const QString action = e.action == QLatin1String("allow") ? QStringLiteral("allow") : QStringLiteral("deny");
            QString why = whyOf(e.rule, action);
            // A script of Zirah's let through by handleAsk (no rule of its own) wasn't the person's say-so
            if (why == QLatin1String("you") && who.kept && who.builtin && action == QLatin1String("allow") && m_level == QLatin1String("standard"))
                why = QStringLiteral("builtin");
            m_traffic.seen(who, toTraffic(e.c), action, why, e.nano / 1000000000);
        }
    }, Qt::QueuedConnection);
}

void Service::engineSeen(const QString &version)
{
    QMetaObject::invokeMethod(this, [this, version] {
        if (!version.isEmpty()) m_engineVersion = version;
        m_engineSeen = awake();
    }, Qt::QueuedConnection);
}

// The engine (opensnitchd 1.6.9) pings this service every second over its
// socket. If it dials while this service is restarting (a crash, an update,
// or the two starting together), its gRPC connection can stay idle for good:
// no pings, no questions, and new apps get its default answer (deny) without
// a word. It drops a connection and dials afresh when the socket address in
// its settings changes, so the two spellings of the same address take turns;
// nothing else reloads (the same rules, the same process monitor). Checked
// every 2 s: after 6 s without a ping, at most every 20 s, only while the
// engine runs (seen in QEMU: back within about 8 s of a crash).
void Service::nudgeEngine()
{
    const qint64 t = awake();
    if (t - m_engineSeen < 6 || t - m_startedAt < 6 || t - m_nudgedAt < 20) return;
    bool running = false;
    for (const QString &pid : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!pid.front().isDigit()) continue;
        QFile comm(QStringLiteral("/proc/%1/comm").arg(pid));
        if (comm.open(QIODevice::ReadOnly) && comm.readAll().trimmed() == "opensnitchd") { running = true; break; }
    }
    if (!running) return;
    m_nudgedAt = t;
    const QString path = QStringLiteral("/etc/opensnitchd/default-config.json");
    QFile f(path);
    if (!f.open(QIODevice::ReadWrite)) return;
    const QByteArray before = f.readAll();
    QJsonObject config = QJsonDocument::fromJson(before).object();
    QJsonObject server = config.value(QLatin1String("Server")).toObject();
    const QString address = server.value(QLatin1String("Address")).toString();
    const QString longForm = QStringLiteral("unix://") + kSocket, shortForm = QStringLiteral("unix:") + kSocket;
    if (config.isEmpty() || (address != longForm && address != shortForm)) return;   // (someone else's setting)
    server.insert(QStringLiteral("Address"), address == longForm ? shortForm : longForm);
    config.insert(QStringLiteral("Server"), server);
    // Written in place, since the engine watches this file, and in one go: it
    // loads its settings anew at every change, and twice at once has left it
    // stuck with no new connection getting through (seen in QEMU, 12 December).
    // So no emptying first; spaces at the end keep the length.
    QByteArray after = QJsonDocument(config).toJson(QJsonDocument::Indented);
    while (after.size() < before.size()) after += ' ';
    f.seek(0);
    f.write(after);
    f.close();
    log(QStringLiteral("engine"), QStringLiteral("The firewall engine hadn't reported for %1 s; it was asked to connect again.").arg(m_engineSeen ? t - m_engineSeen : t - m_startedAt));
}

// ---- D-Bus: what the desktop reads and changes ---------------------------

QString Service::Status()
{
    QJsonArray lists;
    for (const BlocklistInfo &l : kLists) {
        const QString id = QString::fromLatin1(l.id);
        lists.append(QJsonObject{{"id", id}, {"on", m_blocklists.value(id).toBool()}});
    }
    int asking = 0;
    const uint caller = callerUid();
    for (const Question &q : std::as_const(m_questions)) if (caller == 0 || q.who.uid == caller) ++asking;
    const auto net = currentNetwork();
    // Phone scanning's doors open now (the top bar's "Phone scanning" light)
    QJsonArray phone;
    for (const PhoneDoor &d : std::as_const(m_phoneDoors))
        if (caller == 0 || d.uid == caller) phone.append(QJsonObject{{"port", d.port}, {"network", d.network}, {"since", d.since}});
    // Nearby Share's door, open now on this network (only for a while, when not trusted)
    QJsonObject nearby;
    for (auto it = m_nearbyOpen.begin(); it != m_nearbyOpen.end(); ++it) {
        if (caller != 0 && it.key().section(u'|', 0, 0).toUInt() != caller) continue;
        nearby = QJsonObject{{"open", true}, {"port", kNearbyPort}, {"network", net.second}, {"forAWhile", it.value()},
                             {"until", it.value() ? m_nearbyHere.value(it.key().section(u'|', 0, 0).toUInt()).second : 0}};
    }
    // Ludo's door, open now on this network (only for this game, when not trusted)
    QJsonObject ludo;
    for (auto it = m_ludoOpen.begin(); it != m_ludoOpen.end(); ++it) {
        if (caller != 0 && it.key().section(u'|', 0, 0).toUInt() != caller) continue;
        ludo = QJsonObject{{"open", true}, {"port", zirah::ludodoor::kPort}, {"network", net.second}, {"forThisGame", it.value()}};
    }
    // Zirah Phone's door here (for the bridge, and Control Panel › Phones › Where it works)
    const QString phoneWhy = phoneLinkWhy(caller, net.first);
    const auto phoneHere = m_phoneHere.value(caller);
    const QJsonObject phoneLink{{"networkId", net.first}, {"trusted", m_remote.trusted(net.first)}, {"open", !phoneWhy.isEmpty()}, {"why", phoneWhy},
                                {"until", phoneWhy == QLatin1String("here") ? phoneHere.second : 0},
                                {"hotspots", phoneHotspots().value(QString::number(caller)).toArray()},
                                {"listening", m_phoneLinkOpen.contains(QString::number(caller) + QStringLiteral("|tcp"))}};
    return compact(QJsonObject{
        {"phone", phone}, {"nearby", nearby}, {"ludo", ludo}, {"phoneLink", phoneLink},
        {"level", m_level}, {"offline", m_offline}, {"travel", m_travel.toJson(caller)},
        {"quiet", QJsonObject{{"on", quietOn()}, {"until", m_quietUntil < 0 ? qint64(0) : m_quietUntil}, {"forever", m_quietUntil < 0}}},
        {"engine", QJsonObject{{"connected", awake() - m_engineSeen < 10}, {"version", m_engineVersion}}},
        {"blockedIn", m_blockedIn}, {"blocklists", lists}, {"asking", asking}, {"later", m_later.size()},
        {"network", net.second}, {"firewall", m_firewallOn}, {"remote", remoteStatus(caller, net.first, net.second)},
        {"usb", QDBusConnection::systemBus().interface()->isServiceRegistered(QStringLiteral("org.usbguard1")).value()}});
}

void Service::SetLevel(const QString &level)
{
    if (level != QLatin1String("standard") && level != QLatin1String("strict")) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("The level is standard or strict."));
        return;
    }
    authorize(QStringLiteral("org.zirah.security.level"), [this, level] {
        if (level == m_level) return;
        m_level = level;
        applyLevel();
        // Strict keeps remote access off: whatever is on goes off now
        if (level == QLatin1String("strict")) {
            m_remote.allOff(QStringLiteral("by choosing Strict"));
            // and nobody logs in by itself (Control Panel › Users)
            QProcess::execute(QStringLiteral("/usr/libexec/zirah/zirah-users-helper"), {QStringLiteral("autologin-clear")});
        }
        saveState();
        // Fingers: everyone's password comes first again
        if (onLevelChanged) onLevelChanged();
        log(QStringLiteral("level"), level == QLatin1String("strict") ? QStringLiteral("Security level set to Strict") : QStringLiteral("Security level set to Standard"));
        emit Changed();
    }, true);
}

// ---- Travel mode's locks ----------------------------------------------------

QString Service::Travel()
{
    const auto net = currentNetwork();
    QJsonObject o = m_travel.toJson(callerUid());
    o.insert(QStringLiteral("vpns"), m_vpns.wholeOnes());
    o.insert(QStringLiteral("openWifi"), net.first != QLatin1String("none") && m_wifiOpen && m_wifiId == net.first);
    o.insert(QStringLiteral("level"), m_level);
    return compact(o);
}

void Service::applyTravel()
{
    saveState();
    applyLevel();                                                  // (the idle time)
    m_remote.hold(m_travel.anyone(QStringLiteral("hidden")), m_level == QLatin1String("strict"));
    saveState();
    const auto net = currentNetwork();
    m_vpns.setOpenFirst(m_travel.anyone(QStringLiteral("vpn")), net.first != QLatin1String("none") && m_wifiOpen && m_wifiId == net.first);
    if (onLevelChanged) onLevelChanged();                          // fingers: forgotten, the password comes first again
    emit Changed();
}

void Service::SetTravel(bool away)
{
    // Whose trip, and whether the travel engine asks, from one answer (kNoCaller
    // and pid 0 when the bus can't say; uid 0 when not asked over the bus, as callerUid())
    const zirah::BusCaller who = calledFromDBus() ? zirah::busCaller(connection(), message()) : zirah::BusCaller();
    const uint uid = calledFromDBus() ? who.uid : 0;
    const auto set = [this, uid, away] {
        if (!m_travel.setAway(uid, away)) return;
        log(QStringLiteral("level"), away ? QStringLiteral("Travelling: the stricter locks are on") : QStringLiteral("Home from a trip: the locks are as they were before"));
        applyTravel();
    };
    const bool engine = who.known() && zirah_trust::runs_plainly(pid_t(who.pid), "/usr/libexec/zirah/zirah-travel-engine");
    if (!away && engine) return set();
    authorize(away ? QStringLiteral("org.zirah.security.answer") : QStringLiteral("org.zirah.security.travel"), set, !away);
}

void Service::SetTravelLock(const QString &lock, bool on)
{
    if (!travel::Locks::names().contains(lock)) { sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Not one of the locks.")); return; }
    const uint uid = callerUid();
    const bool less = m_travel.loosens(uid, lock, on);
    authorize(less ? QStringLiteral("org.zirah.security.travel") : QStringLiteral("org.zirah.security.answer"), [this, uid, lock, on] {
        if (m_travel.setWanted(uid, lock, on)) applyTravel();
    }, less);
}

void Service::AnswerCamera(const QString &node, bool allow)
{
    if (!fromShell()) return;
    const uint caller = callerUid();
    bool numeric = false;
    node.toUInt(&numeric);
    if (!numeric || caller == 0) return;
    authorize(QStringLiteral("org.zirah.security.answer"), [caller, node, allow] {
        camerastrict::answer(caller, node, allow);
    }, false);
}

void Service::SetOffline(bool on)
{
    authorize(QStringLiteral("org.zirah.security.offline"), [this, on] {
        if (!netfilter::setOffline(on)) return;
        m_offline = on;
        saveState();
        log(QStringLiteral("offline"), on ? QStringLiteral("All network blocked") : QStringLiteral("Network on again"));
        emit Changed();
    });
}

void Service::SetQuiet(uint minutes)
{
    authorize(QStringLiteral("org.zirah.security.answer"), [this, minutes] {
        m_quietUntil = minutes == 0 ? 0 : minutes == UINT_MAX ? -1 : now() + qint64(minutes) * 60;
        saveState();
        log(QStringLiteral("quiet"), minutes ? QStringLiteral("Quiet mode on") : QStringLiteral("Quiet mode off"));
        emit Changed();
    });
}

QString Service::Monitor(const QString &range)
{
    const uint caller = callerUid();
    QSet<QString> waiting;
    for (const LaterItem &l : std::as_const(m_later)) if (caller == 0 || l.who.uid == caller) waiting.insert(l.who.key);
    QJsonObject v = m_traffic.view(range.isEmpty() ? QStringLiteral("now") : range, caller, waiting);
    v.insert(QStringLiteral("quiet"), QJsonObject{{"on", quietOn()}, {"until", m_quietUntil < 0 ? qint64(0) : m_quietUntil}});
    // The answers in force now, for every app ("*") and each of the caller's:
    // the traffic says how each connection went, so a site blocked after its
    // last connection would still read "Allowed" there (10 Dec 2026)
    QJsonArray rules;
    for (const QJsonObject &r : zirahRules()) {
        const QJsonObject m = r.value(QLatin1String("meta")).toObject();
        if (m.value(QLatin1String("pid")).toInteger() > 0 || m.value(QLatin1String("changed")).toBool()) continue;
        const QString key = m.value(QLatin1String("key")).toString();
        if (key != QLatin1String("*") && caller != 0 && uint(m.value(QLatin1String("uid")).toInteger()) != caller) continue;
        const QString scope = m.value(QLatin1String("scope")).toString();
        if (scope != QLatin1String("site") && scope != QLatin1String("any")) continue;
        rules.append(QJsonObject{{"key", key}, {"host", scope == QLatin1String("site") ? m.value(QLatin1String("host")).toString() : QString()},
                                 {"verdict", m.value(QLatin1String("verdict")).toString()}, {"why", m.value(QLatin1String("why")).toString()}});
    }
    v.insert(QStringLiteral("rules"), rules);
    return compact(v);
}

QString Service::Day(const QString &date)
{
    const QDate day = QDate::fromString(date, Qt::ISODate);
    if (!day.isValid()) { sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Which day?")); return {}; }
    return compact(m_traffic.day(day, callerUid()));
}

QString Service::DiaryDay(uint uid, const QString &date)
{
    if (callerUid() != 0) { sendErrorReply(QDBusError::AccessDenied, QStringLiteral("The diary asks for this.")); return {}; }
    return QString::fromUtf8(QJsonDocument(m_traffic.diary(QDate::fromString(date, Qt::ISODate), uid)).toJson(QJsonDocument::Compact));
}

QString Service::Later()
{
    const uint caller = callerUid();
    QJsonArray out;
    for (const LaterItem &l : std::as_const(m_later)) {
        if (caller != 0 && l.who.uid != caller) continue;
        out.append(QJsonObject{{"id", l.id}, {"key", l.who.key}, {"name", l.who.name}, {"icon", l.who.icon}, {"host", l.c.host}, {"ip", l.c.dstIp},
                               {"port", l.c.dstPort}, {"proto", l.c.proto}, {"tries", l.tries}, {"first", l.first}, {"note", l.note}});
    }
    return compact(out);
}

void Service::DecideLater(const QString &id, const QString &verdict)
{
    const uint caller = callerUid();
    authorize(QStringLiteral("org.zirah.security.answer"), [this, id, verdict, caller] {
        for (int i = 0; i < m_later.size(); ++i) {
            const LaterItem l = m_later.at(i);
            if (l.id != id || (caller != 0 && l.who.uid != caller)) continue;
            const QString v = verdict == QLatin1String("allow") ? QStringLiteral("allow") : QStringLiteral("deny");
            decide(l.who, l.c, v, QStringLiteral("site"), QStringLiteral("always"));
            m_later.removeAt(i);
            log(QStringLiteral("asked"), QStringLiteral("%1, to %2: you %3 it").arg(l.who.name, l.c.host.isEmpty() ? l.c.dstIp : l.c.host,
                                                                                   v == QLatin1String("allow") ? QStringLiteral("allowed") : QStringLiteral("blocked")));
            emit Changed();
            return;
        }
    });
}

QString Service::Apps()
{
    const uint caller = callerUid();
    QMap<QString, QJsonObject> apps;   // key → app
    for (const QJsonObject &r : zirahRules()) {
        const QJsonObject m = r.value(QLatin1String("meta")).toObject();
        const uint uid = uint(m.value(QLatin1String("uid")).toInteger());
        if (caller != 0 && uid != caller) continue;
        if (m.value(QLatin1String("pid")).toInteger() > 0) continue;   // until-it-quits answers aren't settings
        const QString key = m.value(QLatin1String("key")).toString();
        QJsonObject a = apps.value(key);
        if (a.isEmpty())
            a = QJsonObject{{"key", key}, {"name", m.value(QLatin1String("name"))}, {"icon", m.value(QLatin1String("icon"))}, {"kind", m.value(QLatin1String("kind"))},
                            {"why", m.value(QLatin1String("why"))}, {"since", m.value(QLatin1String("since"))}, {"answer", ""}, {"sites", QJsonArray{}}};
        if (m.value(QLatin1String("changed")).toBool()) a.insert(QStringLiteral("changed"), true);
        const QString verdict = m.value(QLatin1String("verdict")).toString();
        if (m.value(QLatin1String("scope")).toString() == QLatin1String("any")) {
            a.insert(QStringLiteral("answer"), verdict);
            if (m.value(QLatin1String("why")).toString() == QLatin1String("you")) a.insert(QStringLiteral("why"), QStringLiteral("you"));
        } else {
            QJsonArray sites = a.value(QLatin1String("sites")).toArray();
            sites.append(QJsonObject{{"host", m.value(QLatin1String("host"))}, {"answer", verdict}});
            a.insert(QStringLiteral("sites"), sites);
            a.insert(QStringLiteral("why"), QStringLiteral("you"));
        }
        a.insert(QStringLiteral("since"), qMax(a.value(QLatin1String("since")).toInteger(), m.value(QLatin1String("since")).toInteger()));
        apps.insert(key, a);
    }
    for (const QJsonValue &v : std::as_const(m_incoming)) {
        const QJsonObject d = v.toObject();
        if (caller != 0 && uint(d.value(QLatin1String("uid")).toInteger()) != caller) continue;
        const QString key = d.value(QLatin1String("key")).toString();
        QJsonObject a = apps.value(key);
        if (a.isEmpty()) a = QJsonObject{{"key", key}, {"name", d.value(QLatin1String("name"))}, {"answer", ""}, {"sites", QJsonArray{}}, {"why", "you"}};
        QJsonArray accepts = a.value(QLatin1String("accepts")).toArray();
        accepts.append(QJsonObject{{"proto", d.value(QLatin1String("proto"))}, {"port", d.value(QLatin1String("port"))}, {"answer", d.value(QLatin1String("verdict"))},
                                   {"networks", d.value(QLatin1String("networkNames"))}, {"anywhere", d.value(QLatin1String("networks")).toArray().contains(QStringLiteral("*"))}});
        a.insert(QStringLiteral("accepts"), accepts);
        apps.insert(key, a);
    }
    // Phone scanning's door, while it's open. It was never asked about, so
    // there's no answer to change; Block closes it until the code goes away.
    for (const PhoneDoor &d : std::as_const(m_phoneDoors)) {
        if (caller != 0 && d.uid != caller) continue;
        const QString key = kPhoneKey + QString::number(d.uid);
        QJsonObject a = apps.value(key, QJsonObject{{"key", key}, {"name", "Phone scanning (Zirah Scan)"}, {"icon", "org.zirah.Scan"}, {"kind", "app"},
                                                    {"why", "you"}, {"since", d.since}, {"answer", ""}, {"sites", QJsonArray{}}});
        QJsonArray accepts = a.value(QLatin1String("accepts")).toArray();
        accepts.append(QJsonObject{{"proto", "tcp"}, {"port", d.port}, {"answer", "allow"}, {"networks", QJsonArray{d.network}}, {"anywhere", false}});
        a.insert(QStringLiteral("accepts"), accepts);
        apps.insert(key, a);
    }
    QJsonArray out;
    for (const QJsonObject &a : std::as_const(apps)) {
        QJsonObject x = a;
        if (x.value(QLatin1String("answer")).toString().isEmpty()) {
            // Only some sites: "allow" if none is blocked
            bool anyDeny = false;
            for (const QJsonValue &s : x.value(QLatin1String("sites")).toArray()) anyDeny |= s.toObject().value(QLatin1String("answer")).toString() == QLatin1String("deny");
            x.insert(QStringLiteral("answer"), x.value(QLatin1String("sites")).toArray().isEmpty() ? QStringLiteral("ask") : anyDeny ? QStringLiteral("some") : QStringLiteral("sites"));
        }
        out.append(x);
    }
    return compact(out);
}

void Service::SetAppRule(const QString &key, const QString &verdict)
{
    const uint caller = callerUid();
    authorize(QStringLiteral("org.zirah.security.answer"), [this, key, verdict, caller] {
        if (key.startsWith(kPhoneKey)) {
            if (verdict != QLatin1String("deny")) return;
            for (const PhoneDoor &d : std::as_const(m_phoneDoors))
                if (caller == 0 || d.uid == caller) m_phoneShut.insert(d.pid);
            scanListeners();
            return;
        }
        QJsonObject meta;
        for (const QJsonObject &r : zirahRules()) {
            const QJsonObject m = r.value(QLatin1String("meta")).toObject();
            if (m.value(QLatin1String("key")).toString() != key) continue;
            if (caller != 0 && uint(m.value(QLatin1String("uid")).toInteger()) != caller) continue;
            if (meta.isEmpty()) meta = m;
            QFile::remove(r.value(QLatin1String("file")).toString());
        }
        if (meta.isEmpty()) return;
        if (verdict == QLatin1String("allow") || verdict == QLatin1String("deny")) {
            Identity who;
            who.key = key;
            who.uid = uint(meta.value(QLatin1String("uid")).toInteger());
            who.name = meta.value(QLatin1String("name")).toString();
            who.icon = meta.value(QLatin1String("icon")).toString();
            who.kind = meta.value(QLatin1String("kind")).toString();
            who.exe = meta.value(QLatin1String("exe")).toString();
            who.file = meta.value(QLatin1String("appimage")).toString();
            if (who.file.isEmpty()) who.file = meta.value(QLatin1String("file")).toString();
            who.script = meta.value(QLatin1String("script")).toString();
            who.kept = keptRule(meta);
            who.builtin = meta.value(QLatin1String("why")).toString() == QLatin1String("builtin");
            decide(who, snitch::Connection(), verdict, QStringLiteral("any"), QStringLiteral("always"));
        }
        log(QStringLiteral("rule"), QStringLiteral("%1: %2").arg(meta.value(QLatin1String("name")).toString(),
            verdict == QLatin1String("allow") ? QStringLiteral("may go online") : verdict == QLatin1String("deny") ? QStringLiteral("stays offline") : QStringLiteral("asks again")));
        // (Remote desktop blocked or let go again: its line's own rules follow)
        if (key == QLatin1String("zirah:remote")) lineRules();
        emit Changed();
    });
}

void Service::SetSiteRule(const QString &key, const QString &host, const QString &verdict)
{
    const uint caller = callerUid();
    if (host.isEmpty()) { sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Which site?")); return; }
    authorize(QStringLiteral("org.zirah.security.answer"), [this, key, host, verdict, caller] {
        if (key == QLatin1String("*")) {
            // Every app: a block that comes before any app's own answer
            const QString file = kRules + QStringLiteral("/050-zirah-all-") + shortHash(host) + QStringLiteral(".json");
            if (verdict != QLatin1String("deny")) {
                QFile::remove(file);
            } else {
                const QJsonObject meta{{"zirah", 1}, {"key", "*"}, {"uid", qint64(caller)}, {"name", "Every app"}, {"scope", "site"}, {"host", host},
                                       {"verdict", "deny"}, {"why", "you"}, {"since", now()}};
                // A site known only by its address is matched by address (names only match named connections)
                const bool address = !QHostAddress(host).isNull();
                writeRule(QStringLiteral("050-zirah-all-") + shortHash(host), QStringLiteral("deny"), true,
                          {simple(address ? QStringLiteral("dest.ip") : QStringLiteral("dest.host"), address ? QHostAddress(host).toString() : host)}, meta);
            }
            log(QStringLiteral("rule"), QStringLiteral("%1: %2 for every app").arg(host, verdict == QLatin1String("deny") ? QStringLiteral("blocked") : QStringLiteral("unblocked")));
            emit Changed();
            return;
        }
        QJsonObject meta;
        for (const QJsonObject &r : zirahRules()) {
            const QJsonObject m = r.value(QLatin1String("meta")).toObject();
            if (m.value(QLatin1String("key")).toString() == key && (caller == 0 || uint(m.value(QLatin1String("uid")).toInteger()) == caller)) { meta = m; break; }
        }
        // "forget": the site goes back to how the app's other sites are answered
        // (Undo in the weekly report and at the professor's)
        if (verdict == QLatin1String("forget")) {
            for (const QJsonObject &r : zirahRules()) {
                const QJsonObject m = r.value(QLatin1String("meta")).toObject();
                if (m.value(QLatin1String("key")).toString() == key && m.value(QLatin1String("scope")).toString() == QLatin1String("site")
                    && m.value(QLatin1String("host")).toString() == host && m.value(QLatin1String("why")).toString() == QLatin1String("you")
                    && (caller == 0 || uint(m.value(QLatin1String("uid")).toInteger()) == caller))
                    QFile::remove(r.value(QLatin1String("file")).toString());
            }
            g_keptAt = 0;
            log(QStringLiteral("rule"), QStringLiteral("%1, to %2: %3").arg(meta.value(QLatin1String("name")).toString(), host, QStringLiteral("unblocked")));
            emit Changed();
            return;
        }
        // An app that goes online without an answer of its own (a store app, a
        // box or a web app at Standard) has no rule yet: its traffic says who it
        // is, and answers for these kinds are kept here anyway (keptRule())
        if (meta.isEmpty()) {
            const Identity id = m_traffic.known(key, caller);
            if (id.kind == QLatin1String("flatpak") || id.kind == QLatin1String("site") || id.kind == QLatin1String("container"))
                meta = QJsonObject{{"zirah", 1}, {"key", id.key}, {"uid", qint64(id.uid)}, {"name", id.name}, {"icon", id.icon}, {"kind", id.kind}};
        }
        if (meta.isEmpty()) return;
        Identity who;
        who.key = key;
        who.uid = uint(meta.value(QLatin1String("uid")).toInteger());
        who.name = meta.value(QLatin1String("name")).toString();
        who.icon = meta.value(QLatin1String("icon")).toString();
        who.kind = meta.value(QLatin1String("kind")).toString();
        who.exe = meta.value(QLatin1String("exe")).toString();
        who.file = meta.value(QLatin1String("appimage")).toString();
        if (who.file.isEmpty()) who.file = meta.value(QLatin1String("file")).toString();
        who.script = meta.value(QLatin1String("script")).toString();
        who.kept = keptRule(meta);
        who.builtin = meta.value(QLatin1String("why")).toString() == QLatin1String("builtin");
        snitch::Connection c;
        if (QHostAddress(host).isNull()) c.host = host;
        else c.dstIp = QHostAddress(host).toString();
        decide(who, c, verdict == QLatin1String("allow") ? QStringLiteral("allow") : QStringLiteral("deny"), QStringLiteral("site"), QStringLiteral("always"));
        log(QStringLiteral("rule"), QStringLiteral("%1, to %2: %3").arg(who.name, host, verdict == QLatin1String("allow") ? QStringLiteral("allowed") : QStringLiteral("blocked")));
        emit Changed();
    });
}

QString Service::Blocklists()
{
    QJsonArray out;
    for (const BlocklistInfo &l : kLists) {
        const QString id = QString::fromLatin1(l.id);
        const QDir dir(kBlocklists + u'/' + id);
        qint64 sites = 0;
        for (const QString &f : dir.entryList(QDir::Files)) {
            QFile file(dir.filePath(f));
            if (!file.open(QIODevice::ReadOnly)) continue;
            while (!file.atEnd()) {
                const QByteArray line = file.readLine().trimmed();
                if (!line.isEmpty() && !line.startsWith('#')) ++sites;
            }
        }
        out.append(QJsonObject{{"id", id}, {"name", QString::fromLatin1(l.name)}, {"on", m_blocklists.value(id).toBool()},
                               {"sites", sites}, {"installed", sites > 0}});
    }
    return compact(out);
}

void Service::SetBlocklist(const QString &id, bool on)
{
    // Turning protection on is anyone's call; turning it off is the administrator's
    authorize(on ? QStringLiteral("org.zirah.security.answer") : QStringLiteral("org.zirah.security.level"), [this, id, on] {
        m_blocklists.insert(id, on);
        applyBlocklists();
        saveState();
        log(QStringLiteral("rule"), QStringLiteral("Blocklist “%1” turned %2").arg(id, on ? QStringLiteral("on") : QStringLiteral("off")));
        emit Changed();
    }, !on);
}

QString Service::Activity()
{
    const uint caller = callerUid();
    QJsonArray out;
    for (const QJsonValue &v : std::as_const(m_activity)) {
        const QJsonObject e = v.toObject();
        const qint64 uid = e.value(QLatin1String("uid")).toInteger(-1);
        if (caller == 0 || uid < 0 || uint(uid) == caller) out.append(e);
    }
    return compact(out);
}

void Service::ClearHistory()
{
    const uint caller = callerUid();
    authorize(QStringLiteral("org.zirah.security.answer"), [this, caller] {
        m_traffic.clear(caller);
        emit Changed();
    });
}

// ---- USB control's news --------------------------------------------------

namespace {
QString deviceName(const QString &rule, const QMap<QString, QString> &attributes)
{
    QString name = attributes.value(QStringLiteral("name"));
    if (name.isEmpty()) {
        const int at = rule.indexOf(QLatin1String("name \""));
        if (at >= 0) name = rule.mid(at + 6).section(u'"', 0, 0);
    }
    return name.isEmpty() ? QStringLiteral("A USB device") : name;
}
}   // namespace

void Service::usbPresence(uint id, uint event, uint target, const QString &rule, const QMap<QString, QString> &attributes)
{
    // USBGuard's events: 1 plugged in, 3 unplugged; targets: 0 allow, 1 block
    if (event == 3) m_usbWaiting.remove(id);   // gone: nothing to answer any more
    if (event != 1) return;
    if (target == 0) log(QStringLiteral("allowed"), QStringLiteral("%1, a device you allowed before").arg(deviceName(rule, attributes)));
    else log(QStringLiteral("blocked"), QStringLiteral("%1, plugged in: blocked until someone allows it").arg(deviceName(rule, attributes)));
    // Blocked: it waits for an answer. The shell in front asks at once; when
    // none was (the sign-in screen, another person's turn), the next shell
    // in front asks (UsbWaiting)
    if (target != 1) return;
    m_usbWaiting.insert(id, UsbWait{rule, attributes});
    // At the sign-in screen, the only keyboard types the password meanwhile
    // (the lock screen's shell asks for the same: UsbOnlyKeyboard)
    if (zirah::onlykeyboard::signInInFront()) letInOnlyKeyboard(id, QStringLiteral("at the sign-in screen"), QStringLiteral("after signing in"));
}

bool Service::letInOnlyKeyboard(uint id, const QString &where, const QString &then)
{
    auto it = m_usbWaiting.find(id);
    if (it == m_usbWaiting.end()) return false;   // answered, unplugged, or never blocked
    if (it->typing) return true;                   // let in already
    if (!zirah::onlykeyboard::keyboardOnly(zirah::devboard::attribute(it->rule, it->attributes, QStringLiteral("with-interface")))) return false;
    if (const int others = zirah::onlykeyboard::keyboards(); others > 0) {
        log(QStringLiteral("blocked"), QStringLiteral("%1, a keyboard plugged in %2: stays blocked, as %3 other keyboard%4 there")
                                           .arg(deviceName(it->rule, it->attributes), where, QString::number(others),
                                                others == 1 ? QStringLiteral(" is") : QStringLiteral("s are")));
        return false;
    }
    it->typing = it->ownAllow = true;
    log(QStringLiteral("allowed"), QStringLiteral("%1, a keyboard plugged in %2: let in for now, as no other keyboard is there; its card asks %3")
                                       .arg(deviceName(it->rule, it->attributes), where, then));
    // USBGuard's targets: 0 allow; not remembered: its card asks
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.usbguard1"), QStringLiteral("/org/usbguard1/Devices"),
                                                    QStringLiteral("org.usbguard.Devices1"), QStringLiteral("applyDevicePolicy"));
    m << id << uint(0) << false;
    QDBusConnection::systemBus().asyncCall(m);
    return true;
}

// The session in front is locked by Zirah's own lock screen: a zirah-lock
// that the kernel vouches for (setgid zirah-lock, run by the person in front,
// trust.hpp; a copy started against someone else's compositor gives the group
// up) and that belongs to that very session (its audit session, which logind
// names the session by: pam_loginuid in /etc/pam.d/greetd). The shell's own
// "locked" only looks at process names, which any program of the person's
// can take, so the service doesn't go by the shell's word for it.
static bool lockedInFront()
{
    QByteArray session, uid;
    for (const QByteArray &line : tools::readFile(QStringLiteral("/run/systemd/seats/seat0"), 4096).split('\n')) {
        if (line.startsWith("ACTIVE=")) session = line.mid(7).trimmed();
        else if (line.startsWith("ACTIVE_UID=")) uid = line.mid(11).trimmed();
    }
    bool okSession = false, okUid = false;
    session.toUInt(&okSession);
    const uint who = uid.toUInt(&okUid);
    if (!okSession || !okUid || who == 0) return false;
    for (const QString &p : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool num = false;
        const uint pid = p.toUInt(&num);
        if (!num || pid < 2) continue;
        if (tools::readFile(QStringLiteral("/proc/") + p + QStringLiteral("/comm"), 64).trimmed() != "zirah-lock") continue;
        if (tools::readFile(QStringLiteral("/proc/") + p + QStringLiteral("/sessionid"), 64).trimmed() != session) continue;
        if (zirah_trust::is_protected(pid_t(pid), -1, zirah_trust::protected_program::lock, uid_t(who))) return true;
    }
    return false;
}

bool Service::UsbOnlyKeyboard(uint device)
{
    if (!fromShell()) return false;
    if (!callerAtSeat()) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the person at the computer can answer this."));
        return false;
    }
    if (!lockedInFront()) {
        log(QStringLiteral("blocked"), QStringLiteral("A USB keyboard stays blocked: the desktop said the screen was locked, but Zirah's lock screen isn't up in the session in front"));
        return false;
    }
    return letInOnlyKeyboard(device, QStringLiteral("while the screen was locked"), QStringLiteral("after unlocking"));
}

QString Service::UsbWaiting()
{
    if (!fromShell()) return {};
    if (!callerAtSeat()) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the person at the computer can answer this."));
        return {};
    }
    QJsonArray out;
    for (auto it = m_usbWaiting.cbegin(); it != m_usbWaiting.cend(); ++it) {
        QJsonObject attributes;
        for (auto a = it->attributes.cbegin(); a != it->attributes.cend(); ++a) attributes.insert(a.key(), a.value());
        out.append(QJsonObject{{"id", double(it.key())}, {"rule", it->rule}, {"attributes", attributes}, {"typing", it->typing}});
    }
    return compact(out);
}

void Service::usbPolicy(uint id, uint oldTarget, uint newTarget, const QString &rule, uint, const QMap<QString, QString> &attributes)
{
    if (newTarget != 1) {
        // Allowed (or rejected): answered. Not when it's the only keyboard's
        // allow for now (letInOnlyKeyboard): that one's card still asks
        auto it = m_usbWaiting.find(id);
        if (it != m_usbWaiting.end() && it->ownAllow && newTarget == 0) {
            it->ownAllow = false;
            return;
        }
        m_usbWaiting.remove(id);
    }
    if (oldTarget == newTarget) return;
    // A known probe or board let in without the question (Standard, hardware
    // work on: the shell's security.cpp and common/devboard.h decide alike)
    if (newTarget == 0 && m_level != QLatin1String("strict") && zirah::devboard::hardwareOn()
        && zirah::devboard::quietInterfaces(zirah::devboard::attribute(rule, attributes, QStringLiteral("with-interface")))) {
        QString kind;
        if (zirah::devboard::listed(zirah::devboard::attribute(rule, attributes, QStringLiteral("via-port")),
                                     zirah::devboard::attribute(rule, attributes, QStringLiteral("id")), &kind)
            == zirah::devboard::Listed::Yes) {
            log(QStringLiteral("allowed"), QStringLiteral("%1 (%2): allowed without asking, hardware work is on")
                                               .arg(deviceName(rule, attributes), zirah::devboard::kindWords(kind)));
            return;
        }
    }
    log(newTarget == 0 ? QStringLiteral("allowed") : QStringLiteral("blocked"),
        QStringLiteral("%1: %2").arg(deviceName(rule, attributes), newTarget == 0 ? QStringLiteral("allowed") : QStringLiteral("blocked")));
}

// ---- Bits ----------------------------------------------------------------

// ---- Remote access ----------------------------------------------------------

QString Service::Remote()
{
    const auto net = currentNetwork();
    return compact(remoteStatus(callerUid(), net.first, net.second));
}

QJsonObject Service::remoteStatus(uint caller, const QString &networkId, const QString &networkName) const
{
    // (the caller's own second step: whether it's set up and asked for, never its secret)
    QJsonObject r = m_remote.status(networkId, networkName);
    QJsonObject d = r.value(QLatin1String("desktop")).toObject();
    d.insert(QStringLiteral("second"), m_remote.secondStep(caller));
    // This computer's own key for the relay's list (zirah-relay allow), the
    // public key only: while it's on, the line's, so only for the one who
    // turned it on; while it's off, the caller's own (what a line of theirs
    // has: a relay is often set up before it's turned on), once one was made
    const bool on = d.value(QLatin1String("on")).toBool();
    const bool owner = on && caller == m_remote.desktopOwner();
    d.insert(QStringLiteral("ownKey"), owner || !on ? m_remote.ownKey(caller) : QString());
    // Its print, as the app shows it when it pairs: the line's as it says it,
    // else (off, or a line that isn't running) from the keys saved for the
    // one whose line it is, the caller's while it's off; none only while no
    // key was ever made
    if (d.value(QLatin1String("print")).toString().isEmpty())
        d.insert(QStringLiteral("print"), m_remote.ownPrint(on ? m_remote.desktopOwner() : caller));
    // The relay's key knocks on the relay (CONTRACT.md "The link's knock"),
    // and its addresses are where this computer's line goes: both only for
    // the same one; to others, which relay and how its link is
    if (!owner && d.contains(QLatin1String("relay"))) {
        QJsonObject relay = d.value(QLatin1String("relay")).toObject();
        relay.remove(QStringLiteral("key"));
        relay.remove(QStringLiteral("addresses"));
        relay.remove(QStringLiteral("address"));
        d.insert(QStringLiteral("relay"), relay);
    }
    // (where the company's log is, and how it's going: remotelog.h)
    QJsonObject rules = d.value(QLatin1String("rules")).toObject();
    rules.insert(QStringLiteral("log"), m_remoteLog.status());
    d.insert(QStringLiteral("rules"), rules);
    r.insert(QStringLiteral("desktop"), d);
    return r;
}

void Service::SetRemoteLogin(bool on, const QString &choices)
{
    if (on && m_remote.held()) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Remote access stays off while you travel. Control Panel > Travel has the switch."));
        return;
    }
    if (on && m_level == QLatin1String("strict")) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Strict keeps remote access off. Choose Standard in Security Center first."));
        return;
    }
    const uint uid = callerUid();
    const QJsonObject c = QJsonDocument::fromJson(choices.toUtf8()).object();
    // Turning on needs the administrator; turning off, anyone at the computer
    authorizeWhy(on ? QStringLiteral("org.zirah.security.remote") : QStringLiteral("org.zirah.security.remote-off"), [this, on, c, uid] {
        const auto net = currentNetwork();
        return m_remote.setLogin(on, c, uid, net.first, net.second, m_level == QLatin1String("strict"));
    }, true);
}

void Service::SetRemoteDesktop(bool on, const QString &choices)
{
    if (on && m_remote.held()) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Remote access stays off while you travel. Control Panel > Travel has the switch."));
        return;
    }
    if (on && m_level == QLatin1String("strict")) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Strict keeps remote access off. Choose Standard in Security Center first."));
        return;
    }
    const uint uid = callerUid();
    const QJsonObject c = QJsonDocument::fromJson(choices.toUtf8()).object();
    authorizeWhy(on ? QStringLiteral("org.zirah.security.remote") : QStringLiteral("org.zirah.security.remote-off"), [this, on, c, uid] {
        const auto net = currentNetwork();
        return m_remote.setDesktop(on, c, uid, net.first, net.second, m_level == QLatin1String("strict"));
    }, true);
}

QString Service::Network()
{
    const auto net = currentNetwork();
    return compact(QJsonObject{{"id", net.first}, {"name", net.second}, {"trusted", m_remote.trusted(net.first)}});
}

QString Service::LocalNetwork()
{
    const auto route = currentNetwork();
    const auto net = localNetwork(route);
    return compact(QJsonObject{{"id", net.first}, {"name", net.second}, {"trusted", net.first != QLatin1String("none") && m_remote.trusted(net.first)},
                               {"local", route.first == QLatin1String("none") && net.first != QLatin1String("none")}});
}

void Service::SetTrusted(bool on)
{
    authorize(on ? QStringLiteral("org.zirah.security.remote") : QStringLiteral("org.zirah.security.remote-off"), [this, on] {
        const auto net = currentNetwork();
        m_remote.setTrusted(net.first, net.second, on);
    }, true);
}

void Service::KeepRemoteOn(const QString &which)
{
    authorize(QStringLiteral("org.zirah.security.remote"), [this, which] { m_remote.keepOn(which); }, true);
}

void Service::OpenRemotePairing(const QString &may)
{
    if (m_remote.held() || m_level == QLatin1String("strict")) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Remote access is off."));
        return;
    }
    const uint uid = callerUid();
    // Only administrators pair apps (the rules' adminPairs, on unless said):
    // else the person signed in, with their own password (decided again once
    // polkit answers: turned on meanwhile, it's the administrator's again)
    const bool admin = m_remote.rules().adminPairs;
    authorizeWhy(admin ? QStringLiteral("org.zirah.security.remote") : QStringLiteral("org.zirah.security.remote-pair"), [this, uid, may, admin] {
        if (!admin && m_remote.rules().adminPairs) return QStringLiteral("Only administrators may pair an app now.");
        return m_remote.openPairing(uid, may);
    }, true);
}

void Service::CloseRemotePairing()
{
    authorize(QStringLiteral("org.zirah.security.remote-off"), [this] { m_remote.closePairing(QStringLiteral("closed")); }, true);
}

void Service::ForgetRemoteApp(const QString &key)
{
    authorize(QStringLiteral("org.zirah.security.remote-off"), [this, key] { m_remote.forgetApp(key); }, true);
}

void Service::SetRemoteAppMay(const QString &key, const QString &may)
{
    // Only seeing is less: anyone at the computer. Using is more: the administrator
    const bool see = may == QLatin1String("see");
    authorize(see ? QStringLiteral("org.zirah.security.remote-off") : QStringLiteral("org.zirah.security.remote"),
              [this, key, see] { m_remote.setAppMay(key, see ? QStringLiteral("see") : QStringLiteral("use")); }, true);
}

void Service::SetRemoteComeBack(int seconds)
{
    if (m_remote.companySets(QStringLiteral("comeBack"))) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("Your company’s rules set this, so it can’t be changed here."));
        return;
    }
    // Keeping a dropped session for less time is less: anyone at the computer.
    // Longer is more (its one-time key works longer): the administrator
    const int s = std::clamp(seconds, RemoteAccess::kComeBackLeast, RemoteAccess::kComeBackMost);
    const bool longer = s > m_remote.comeBack();
    // (decided again once polkit answers: shortened meanwhile, a "not longer"
    // asked before would now be longer, which only the administrator may)
    authorizeWhy(longer ? QStringLiteral("org.zirah.security.remote-longer") : QStringLiteral("org.zirah.security.remote-off"), [this, s, longer] {
        if (!longer && s > m_remote.comeBack())
            return QStringLiteral("The time was shortened meanwhile; a longer one needs an administrator");
        m_remote.setComeBack(s);
        return QString();
    }, true);
}

void Service::SetRemoteEndAfter(int seconds)
{
    if (m_remote.companySets(QStringLiteral("endAfter"))) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("Your company’s rules set this, so it can’t be changed here."));
        return;
    }
    // Sessions ending sooner is less: anyone at the computer. Later, or never,
    // is more (someone stays in longer without the password): the administrator
    const int s = RemoteAccess::endAfterOf(seconds);
    const bool less = s == m_remote.endAfter() || RemoteAccess::endsSooner(s, m_remote.endAfter());
    // (decided again once polkit answers, as SetRemoteComeBack)
    authorizeWhy(less ? QStringLiteral("org.zirah.security.remote-off") : QStringLiteral("org.zirah.security.remote-longer"), [this, s, less] {
        if (less && s != m_remote.endAfter() && !RemoteAccess::endsSooner(s, m_remote.endAfter()))
            return QStringLiteral("The time was changed meanwhile; a later one needs an administrator");
        m_remote.setEndAfter(s);
        return QString();
    }, true);
}

// ---- Zirah Remote's rules for work (remote.h, remoterules.h) -----------------------

void Service::SetRemoteRules(const QString &json)
{
    // (its size before anything: a change is a few names, never this much)
    if (json.size() > 4096) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("That isn’t a change to the rules."));
        return;
    }
    // Someone this computer is lent to changes none of them (src/lend)
    const uint uid = callerUid();
    if (lend::isLentUid(uid)) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("Someone this computer is lent to can’t change Zirah Remote’s rules."));
        return;
    }
    // (read before polkit only to know which to ask: less, shorter or more)
    const QJsonObject change = QJsonDocument::fromJson(json.toUtf8()).object();
    remoterules::Rules to;
    const QString why = m_remote.checkRules(change, &to);
    if (!why.isEmpty()) {
        sendErrorReply(QDBusError::Failed, why);
        return;
    }
    // A part off: anyone at the computer (remote-off). A shorter come-back
    // time or session limit ends sessions others kept: the person's own
    // password (remote-shorter). Anything more: an administrator's
    // (remote-rules). Decided again once polkit answers: changed meanwhile,
    // what was less may now be more
    const bool less = m_remote.rulesLess(to);
    const bool shorter = less && m_remote.rulesShorter(to);
    const QString action = !less ? QStringLiteral("org.zirah.security.remote-rules") : shorter ? QStringLiteral("org.zirah.security.remote-shorter")
                                                                                              : QStringLiteral("org.zirah.security.remote-off");
    authorizeWhy(action, [this, change, less, shorter, uid] {
        remoterules::Rules now;
        const QString why = m_remote.checkRules(change, &now);
        if (!why.isEmpty()) return why;
        if (less && !m_remote.rulesLess(now)) return QStringLiteral("The rules were changed meanwhile; this needs an administrator.");
        if (less && !shorter && m_remote.rulesShorter(now)) return QStringLiteral("The rules were changed meanwhile; this needs your password.");
        // (an administrator's yes ends "couldn't be read"; nothing is made
        // that couldn't be saved)
        return m_remote.setRules(now, uid, !less);
    }, true);
}

void Service::SetRemoteCompanyKey(const QString &key)
{
    // (its size before anything; what it is, once polkit said yes: setCompanyKey)
    if (key.size() > 1024) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("That isn’t a company’s key."));
        return;
    }
    const uint uid = callerUid();
    if (lend::isLentUid(uid)) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("Someone this computer is lent to can’t change Zirah Remote’s rules."));
        return;
    }
    authorizeWhy(QStringLiteral("org.zirah.security.remote-rules"), [this, key, uid] { return m_remote.setCompanyKey(key, uid); }, true);
}

void Service::remoteRules()
{
    const remoterules::Rules r = m_remote.rules();
    QString host;
    int port = 0;
    if (!r.logTo.isEmpty() && !remoterules::logToWhy(r.logTo, &host, &port).isEmpty()) host.clear();
    m_remoteLog.setTo(host, host.isEmpty() ? 0 : port);
    logRules();
}

void Service::logRules()
{
    linerules::LogWant w;
    w.program = QStringLiteral("/usr/libexec/zirah/zirah-remote-logsend");
    w.ips = m_remoteLog.ips();
    w.port = m_remoteLog.port();
    w.host = m_remoteLog.host();
    QDir().mkpath(kRules);
    for (const auto &[name, want] : linerules::logRules(w)) {
        const QString file = kRules + u'/' + name + QStringLiteral(".json");
        if (want.isEmpty()) {
            QFile::remove(file);
            continue;
        }
        QJsonObject old = readJson(file);
        old.remove(QStringLiteral("created"));
        old.remove(QStringLiteral("updated"));
        if (old == want) continue;
        QJsonObject rule = want;
        const QString stamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        rule.insert(QStringLiteral("created"), stamp);
        rule.insert(QStringLiteral("updated"), stamp);
        writeRuleFile(file, QJsonDocument(rule));
    }
    // (the kernel: set each time it changes; one systemd refused is asked
    // again with the next change, or a minute later)
    const qint64 t = QDateTime::currentSecsSinceEpoch();
    if (w.ips == m_logFence && (m_logFenceSet || t - m_logFenceAt < 60)) return;
    m_logFence = w.ips;
    m_logFenceAt = t;
    // (until systemd says it took it, it's not set: the unit's own
    // IPAddressDeny=any holds the sender meanwhile; only the newest asked counts)
    m_logFenceSet = false;
    const quint64 asked = ++m_logFenceAsked;
    logfence::set(w.ips, this, [this, asked](bool ok) {
        if (asked != m_logFenceAsked) return;
        m_logFenceSet = ok;
        if (!ok) qWarning("zirah-securityd: Zirah Remote's log sender couldn't be held to its addresses (systemd refused IPAddressAllow)");
    });
}

// ---- Zirah Remote's second step (remote.h, secondstep.h) --------------------------

QString Service::BeginRemoteSecondStep()
{
    // A new secret for the person's phone: the administrator's (it decides who
    // may sign in). The reply carries the link for the QR code and the typed
    // key, to Control Panel only: never in the status, never to the shell
    // (one set up already: a new one replaces it, which asks every time,
    // as turning it off does)
    const auto begin = [this](uint uid, const QString &caller, QString *why) {
        QString link, typed;
        *why = m_remote.beginSecondStep(uid, caller, &link, &typed);
        QString json = compact(QJsonObject{{"link", link}, {"key", typed}});
        keyring::wipe(link);
        keyring::wipe(typed);
        return json;
    };
    if (calledFromDBus() && callerUid() != 0) {
        setDelayedReply(true);
        const QDBusMessage msg = message();
        QDBusConnection conn = connection();
        const uint uid = callerUid();
        const QString caller = msg.service();
        const bool replacing = m_remote.secondStep(uid).value(QLatin1String("set")).toBool();
        authorizeWhy(replacing ? QStringLiteral("org.zirah.security.remote-second") : QStringLiteral("org.zirah.security.remote"),
                     [msg, conn, uid, caller, begin]() mutable {
            QString why;
            QString json = begin(uid, caller, &why);
            conn.send(why.isEmpty() ? msg.createReply(json) : msg.createErrorReply(QDBusError::Failed, why));
            keyring::wipe(json);
            return QStringLiteral("\x01");   // replied already
        }, true);
        return {};
    }
    QString why;
    const QString json = begin(callerUid(), calledFromDBus() ? message().service() : QString(), &why);
    if (!why.isEmpty() && calledFromDBus()) sendErrorReply(QDBusError::Failed, why);
    return json;
}

void Service::ConfirmRemoteSecondStep(const QString &code)
{
    // (only the secret begun for this person, with the administrator, minutes ago)
    const QString why = m_remote.confirmSecondStep(callerUid(), calledFromDBus() ? message().service() : QString(), code);
    if (!why.isEmpty()) sendErrorReply(why == QLatin1String("wrong") ? QStringLiteral("org.zirah.Security.WrongCode") : QStringLiteral("org.freedesktop.DBus.Error.Failed"), why);
}

void Service::SetRemoteSecondStep(const QString &require)
{
    // Asking more of the apps (every app, or the old ones where it was off)
    // is anyone's at the computer: it only makes the door harder. Asking less
    // (off, or only the old ones) weakens it: the administrator's. (Decided
    // again when polkit answers: raised meanwhile, a pick that needed no
    // password may now be asking less.)
    if (require != QLatin1String("off") && require != QLatin1String("old") && require != QLatin1String("all")) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("That isn’t a choice."));
        return;
    }
    const uint uid = callerUid();
    const QString now = m_remote.secondStep(uid).value(QLatin1String("require")).toString();
    const bool less = RemoteAccess::asksMore(require, now);
    // (less asks for the password every time: its own action, never kept)
    authorizeWhy(less ? QStringLiteral("org.zirah.security.remote-second") : QStringLiteral("org.zirah.security.remote-off"), [this, uid, require, less] {
        if (!less && RemoteAccess::asksMore(require, m_remote.secondStep(uid).value(QLatin1String("require")).toString()))
            return QStringLiteral("The second step was raised meanwhile; asking less needs an administrator");
        return m_remote.setSecondStepRequire(uid, require);
    }, true);
}

void Service::RemoveRemoteSecondStep()
{
    const uint uid = callerUid();
    authorizeWhy(QStringLiteral("org.zirah.security.remote-second"), [this, uid] {
        return m_remote.removeSecondStep(uid) ? QString() : QStringLiteral("The second step couldn’t be removed.");
    }, true);
}

bool Service::RemoteSecondStepAsked(const QString &keyId)
{
    // The shell's door only, after a right password: decided here, by the
    // file and the rule as they are now (unreadable: asked)
    if (!fromShell()) return true;
    return m_remote.secondStepAsked(callerUid(), keyId);
}

QString Service::CheckRemoteCode(const QString &keyId, const QString &code)
{
    // The shell's door only, for its own person: an app's six numbers
    if (!fromShell()) return QStringLiteral("none");
    return m_remote.checkCode(callerUid(), keyId, code);
}

QString Service::RemoteDoor()
{
    if (!fromShell()) return {};
    const uint uid = callerUid();
    QJsonObject door{{"keys", QString::fromUtf8(m_remote.keys(uid))}, {"apps", m_remote.doorApps(uid)}};
    // (the relay as the line's start takes it, CONTRACT.md "Through a relay":
    // only for the line of the one who turned remote desktop on, and only
    // where it's used, as the status's desktop.relay.used says)
    const QJsonObject relay = uid == m_remote.desktopOwner() && m_remote.relayUsed(currentNetwork().first) ? m_remote.relayForLine() : QJsonObject();
    if (!relay.isEmpty()) door.insert(QStringLiteral("relay"), relay);
    return compact(door);
}

bool Service::SaveRemoteKeys(const QString &json)
{
    if (!fromShell()) return false;
    return m_remote.saveKeys(callerUid(), json.toUtf8());
}

QString Service::RemotePaired(const QString &json)
{
    if (!fromShell()) return QStringLiteral("no");
    return m_remote.paired(callerUid(), QJsonDocument::fromJson(json.toUtf8()).object());
}

bool Service::RemoteKnockHeld(const QString &key)
{
    if (!fromShell()) return false;
    return m_remote.knockHeld(callerUid(), key);
}

void Service::RemotePairingClosed(const QString &why)
{
    if (!fromShell()) return;
    m_remote.closePairing(why == QLatin1String("tries") ? why : QStringLiteral("time"));
}

void Service::RemoteDoorState(const QString &json)
{
    if (!fromShell()) return;
    m_remote.doorState(callerUid(), QJsonDocument::fromJson(json.toUtf8()).object());
}

void Service::RemoteDoorLogAs(const QString &kind, const QString &text)
{
    if (!fromShell()) return;
    m_remote.doorLog(callerUid(), text, kind);
}

void Service::RemoteDoorLog(const QString &text)
{
    if (!fromShell()) return;
    m_remote.doorLog(callerUid(), text);
}

void Service::SetRemoteRelay(const QString &json)
{
    // Checked first: nothing is asked for a setting that can't be one
    if (json.size() > 4096) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("That isn’t a relay’s setting."));
        return;
    }
    QJsonParseError e{};
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8(), &e);
    if (e.error != QJsonParseError::NoError || !doc.isObject()) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("That isn’t a relay’s setting."));
        return;
    }
    const QJsonObject in = doc.object();
    if (!in.isEmpty()) {
        const QString why = RemoteAccess::checkRelay(in, nullptr);
        if (!why.isEmpty()) {
            sendErrorReply(QDBusError::Failed, why);
            return;
        }
    }
    // A relay takes the administrator (the line goes out to it); none, anyone
    const uint uid = callerUid();
    authorizeWhy(in.isEmpty() ? QStringLiteral("org.zirah.security.remote-off") : QStringLiteral("org.zirah.security.remote"),
                 [this, in, uid] { return m_remote.setRelay(in, uid); }, true);
}

void Service::lookUpRelay(quint64 ask, const QString &host)
{
    lookUpName(host, [this, ask](const QList<QHostAddress> &found, const QString &error) { m_remote.lookedUp(ask, found, error); });
}

void Service::lookUpLog(quint64 ask, const QString &host)
{
    lookUpName(host, [this, ask](const QList<QHostAddress> &found, const QString &error) { m_remoteLog.lookedUp(ask, found, error); });
}

void Service::lookUpName(const QString &host, const std::function<void(const QList<QHostAddress> &, const QString &)> &answer)
{
    // (this service has no internet sockets of its own: resolved asks, and
    // its answer comes back here as a call's reply, so nothing waits for it).
    // Over DNS alone (SD_RESOLVED_DNS), never LLMNR or mDNS, which anyone on
    // the network may answer; no search domains (NO_SEARCH) and nothing made
    // up on this computer (NO_SYNTHESIZE: its own name, _gateway, /etc/hosts)
    constexpr quint64 dnsOnly = (quint64(1) << 0) | (quint64(1) << 8) | (quint64(1) << 11);
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.resolve1"), QStringLiteral("/org/freedesktop/resolve1"),
                                                    QStringLiteral("org.freedesktop.resolve1.Manager"), QStringLiteral("ResolveHostname"));
    m << 0 << host << 0 /* AF_UNSPEC */ << dnsOnly;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [answer](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) {
            answer({}, r.type() == QDBusMessage::ErrorMessage ? r.errorName() : QStringLiteral("none"));
            return;
        }
        QList<QHostAddress> found;
        const QDBusArgument arg = r.arguments().first().value<QDBusArgument>();
        arg.beginArray();
        while (!arg.atEnd() && found.size() < 64) {
            int ifindex = 0, family = 0;
            QByteArray bytes;
            arg.beginStructure();
            arg >> ifindex >> family >> bytes;
            arg.endStructure();
            if (family == AF_INET && bytes.size() == 4)
                found << QHostAddress(quint32((uchar(bytes[0]) << 24) | (uchar(bytes[1]) << 16) | (uchar(bytes[2]) << 8) | uchar(bytes[3])));
            else if (family == AF_INET6 && bytes.size() == 16)
                found << QHostAddress(reinterpret_cast<const quint8 *>(bytes.constData()));
        }
        arg.endArray();
        answer(found, QString());
    });
}

void Service::DisconnectRemote(const QString &session)
{
    authorizeWhy(QStringLiteral("org.zirah.security.remote-off"), [this, session] {
        return m_remote.disconnect(session) ? QString() : QStringLiteral("That isn't a remote login.");
    }, true);
}

// ---- VPN, hotspot, metered networks -------------------------------------------

// The hotspot's password is for the person at the computer (Quick Settings and
// Control Panel show it): other accounts' programs, here or logged in from
// elsewhere, get the rest of the status without it
bool Service::callerAtSeat() const
{
    if (!calledFromDBus()) return true;
    const uint uid = callerUid();
    if (uid == 0) return true;
    for (const QByteArray &line : tools::readFile(QStringLiteral("/run/systemd/seats/seat0"), 4096).split('\n'))
        if (line.startsWith("ACTIVE_UID=")) return line.mid(11).trimmed().toUInt() == uid;
    return false;
}

QString Service::Net()
{
    QJsonObject hotspot = m_hotspot.status();
    if (!callerAtSeat()) hotspot.remove(QStringLiteral("password"));
    return compact(QJsonObject{{"vpn", m_vpns.status()}, {"hotspot", hotspot}, {"network", m_netUse.status()},
                               {"tailscale", m_tailscale.status()}, {"level", m_level}});
}

QString Service::NetData() { return compact(m_netUse.data()); }

QString Service::VpnRead(const QString &text, const QString &fileName) { return compact(m_vpns.read(text, fileName)); }

// At Strict, adding or removing a VPN needs an administrator; otherwise, like
// joining Wi-Fi, the person at the computer
static QString vpnAddAction(const QString &level)
{
    return level == QLatin1String("strict") ? QStringLiteral("org.zirah.security.vpn-admin") : QStringLiteral("org.zirah.security.network");
}

QString Service::VpnAdd(const QString &text, const QString &fileName, const QString &name)
{
    // The reply carries the id, so this one waits for polkit itself
    const QString action = vpnAddAction(m_level);
    if (calledFromDBus() && callerUid() != 0) {
        setDelayedReply(true);
        const QDBusMessage msg = message();
        QDBusConnection conn = connection();
        authorizeWhy(action, [this, text, fileName, name, msg, conn]() mutable {
            QString id;
            const QString why = m_vpns.add(text, fileName, name, &id);
            conn.send(why.isEmpty() ? msg.createReply(id) : msg.createErrorReply(QDBusError::Failed, why));
            return QStringLiteral("\x01");   // replied already
        }, true);
        return {};
    }
    QString id;
    const QString why = m_vpns.add(text, fileName, name, &id);
    if (!why.isEmpty() && calledFromDBus()) sendErrorReply(QDBusError::Failed, why);
    return id;
}

QString Service::VpnKey() { return compact(m_vpns.newKey()); }

QString Service::VpnCreate(const QString &json)
{
    const QString action = vpnAddAction(m_level);
    if (calledFromDBus() && callerUid() != 0) {
        setDelayedReply(true);
        const QDBusMessage msg = message();
        QDBusConnection conn = connection();
        authorizeWhy(action, [this, json, msg, conn]() mutable {
            QString id;
            const QString why = m_vpns.create(tools::object(json), &id);
            conn.send(why.isEmpty() ? msg.createReply(id) : msg.createErrorReply(QDBusError::Failed, why));
            return QStringLiteral("\x01");
        }, true);
        return {};
    }
    QString id;
    m_vpns.create(tools::object(json), &id);
    return id;
}

QString Service::VpnPlaces(const QString &id) { return QString::fromUtf8(QJsonDocument(m_vpns.places(id)).toJson(QJsonDocument::Compact)); }

void Service::VpnPlace(const QString &id, int index)
{
    authorizeWhy(QStringLiteral("org.zirah.security.network"), [this, id, index] { return m_vpns.place(id, index); });
}

void Service::VpnAskAgain() { m_vpns.askAgain(); }

// (the browser's helper, of the person at this computer: another account's browser has no part in it)
QString Service::VpnWebWatch(const QString &token) { return compact(callerAtSeat() ? m_vpns.webWatch(token) : QJsonObject()); }

void Service::VpnWebResult(const QString &token, const QString &json)
{
    if (json.size() < 128 * 1024 && callerAtSeat()) m_vpns.webResult(token, tools::object(json));
}

void Service::VpnConnect(const QString &id)
{
    authorizeWhy(QStringLiteral("org.zirah.security.network"), [this, id] { return m_vpns.connectTo(id); });
}

void Service::VpnDisconnect()
{
    authorize(QStringLiteral("org.zirah.security.network"), [this] { m_vpns.disconnect(); });
}

void Service::VpnRemove(const QString &id)
{
    authorizeWhy(vpnAddAction(m_level), [this, id] { return m_vpns.remove(id); }, true);
}

void Service::VpnSet(const QString &id, const QString &json)
{
    authorizeWhy(QStringLiteral("org.zirah.security.network"), [this, id, json] { return m_vpns.set(id, tools::object(json)); });
}

void Service::VpnAnswer(const QString &id, const QString &json)
{
    if (!fromShell()) return;
    authorize(QStringLiteral("org.zirah.security.network"), [this, id, json] { m_vpns.answer(id, tools::object(json)); });
}

// ---- Post-quantum keys (Rosenpass) and Tailscale ----------------------------------------

void Service::VpnPqKeys(const QString &id, bool again)
{
    authorizeWhy(QStringLiteral("org.zirah.security.network"), [this, id, again] { return m_vpns.pqKeys(id, again); });
}

QByteArray Service::VpnPqPublic(const QString &id) { return m_vpns.pqPublic(id); }

void Service::VpnPqPeer(const QString &id, const QByteArray &key)
{
    authorizeWhy(QStringLiteral("org.zirah.security.network"), [this, id, key] { return m_vpns.pqPeer(id, key); });
}

void Service::VpnPqRetry()
{
    authorize(QStringLiteral("org.zirah.security.network"), [this] { m_vpns.pqRetry(); });
}

void Service::TsUp(const QString &json)
{
    authorizeWhy(QStringLiteral("org.zirah.security.network"), [this, json] { return m_tailscale.up(tools::object(json)); });
}

void Service::TsDown()
{
    authorizeWhy(QStringLiteral("org.zirah.security.network"), [this] { return m_tailscale.down(); });
}

void Service::TsLogout()
{
    authorizeWhy(QStringLiteral("org.zirah.security.network"), [this] { return m_tailscale.logout(); });
}

void Service::TsSet(const QString &json)
{
    // Letting the tailnet in opens this computer to other devices: at Strict, an administrator
    const QJsonObject o = tools::object(json);
    const bool opens = o.value(QLatin1String("reach")).toBool();
    authorizeWhy(opens && m_level == QLatin1String("strict") ? QStringLiteral("org.zirah.security.vpn-admin") : QStringLiteral("org.zirah.security.network"),
                 [this, o] { return m_tailscale.set(o); }, opens);
}

void Service::HotspotOn()
{
    authorizeWhy(QStringLiteral("org.zirah.security.network"), [this] { return m_hotspot.turnOn(); });
}

void Service::HotspotOff()
{
    authorize(QStringLiteral("org.zirah.security.network"), [this] { m_hotspot.turnOff(); });
}

void Service::HotspotSet(const QString &json)
{
    authorizeWhy(QStringLiteral("org.zirah.security.network"), [this, json] { return m_hotspot.set(tools::object(json)); });
}

QString Service::HotspotPassword() { return m_hotspot.newPassword(); }

void Service::HotspotBlock(const QString &mac, bool on)
{
    authorizeWhy(QStringLiteral("org.zirah.security.network"), [this, mac, on] { return m_hotspot.block(mac, on); });
}

void Service::SetMetered(const QString &network, const QString &choice)
{
    authorizeWhy(QStringLiteral("org.zirah.security.network"), [this, network, choice] { return m_netUse.setChoice(network, choice); });
}

void Service::SetPlan(const QString &network, const QString &json)
{
    authorizeWhy(QStringLiteral("org.zirah.security.network"), [this, network, json] { return m_netUse.setPlan(network, tools::object(json)); });
}

void Service::SetMeteredWaits(const QString &json)
{
    authorizeWhy(QStringLiteral("org.zirah.security.network"), [this, json] { return m_netUse.setWaits(tools::object(json)); });
}

uint Service::callerUid() const
{
    // A caller the bus can't name any more (it sent the call and left at
    // once) is nobody, kNoCaller, never root (src/common/buscaller.h)
    static_assert(kNoCaller == zirah::BusCaller::kNobody);
    if (!calledFromDBus()) return 0;
    return zirah::busCaller(connection(), message()).uid;
}

// Answers are the person's, given in the shell's own cards. Any program of
// theirs can call this service as them (and polkit says yes to them at the
// computer), so the shell is told apart by the kernel: it runs with its own
// group (src/capture/trust.hpp). If that group is missing (a build tree)
// nothing passes. Polkit's and the question's own checks still follow.
bool Service::fromShell()
{
    if (!calledFromDBus() || callerUid() == 0) return true;
    if (zirah::callerIsProtected(connection(), message(), zirah_trust::protected_program::shell)) return true;
    sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the desktop's own cards can answer this."));
    return false;
}

void Service::AnswerUsb(uint device, bool allow, bool remember)
{
    if (!fromShell()) return;
    // The person at the computer: the shell of another session (one logged
    // in from elsewhere) can't let devices in here
    if (!callerAtSeat()) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the person at the computer can answer this."));
        return;
    }
    // Someone this computer is lent to (src/lend: uids 59000–59099) answers
    // for that lending only: never remembered, and blocked again when the
    // owner takes it back
    const uint who = callerUid();
    const bool keep = remember && !(who >= 59000 && who <= 59099);
    authorize(QStringLiteral("org.zirah.security.answer"), [this, device, allow, remember = keep] {
        m_usbWaiting.remove(device);   // answered (a Block changes nothing in USBGuard, so no signal says so)
        // USBGuard's targets: 0 allow, 1 block (as the shell's own call did)
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.usbguard1"), QStringLiteral("/org/usbguard1/Devices"),
                                                        QStringLiteral("org.usbguard.Devices1"), QStringLiteral("applyDevicePolicy"));
        m << device << uint(allow ? 0 : 1) << remember;
        QDBusConnection::systemBus().asyncCall(m);
    });
}

// Ask polkit whether the caller may do this, then do it and reply. The reply
// waits (for the administrator's password, when the action needs one).
void Service::authorize(const QString &action, const std::function<void()> &then, bool interactive, const std::function<void()> &refused)
{
    authorizeWhy(action, [then] { then(); return QString(); }, interactive, refused);
}

void Service::authorizeWhy(const QString &action, const std::function<QString()> &then, bool interactive, const std::function<void()> &refused)
{
    // Root can change all of this anyway (the files are root's)
    if (!calledFromDBus() || callerUid() == 0) {
        const QString why = then();
        if (!why.isEmpty() && calledFromDBus()) sendErrorReply(QDBusError::Failed, why);
        return;
    }
    setDelayedReply(true);
    const QDBusMessage msg = message();
    QDBusConnection conn = connection();
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"), QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                                       QStringLiteral("org.freedesktop.PolicyKit1.Authority"), QStringLiteral("CheckAuthorization"));
    QDBusArgument subject;
    subject.beginStructure();
    subject << QStringLiteral("system-bus-name");
    subject.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QDBusVariant>());
    subject.beginMapEntry();
    subject << QStringLiteral("name") << QDBusVariant(msg.service());
    subject.endMapEntry();
    subject.endMap();
    subject.endStructure();
    QDBusArgument details;
    details.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QString>());
    details.endMap();
    // A prompt nobody answers in time is withdrawn (see passwordwait.h): a
    // password typed after this service gave up would do nothing here
    static uint asked = 0;
    const QString cancelId = QStringLiteral("zirah-securityd-%1").arg(++asked);
    call << QVariant::fromValue(subject) << action << QVariant::fromValue(details) << uint(interactive ? 1 : 0) << cancelId;
    auto *watcher = new QDBusPendingCallWatcher(conn.asyncCall(call, ZirahPassword::kServiceWaitMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [msg, conn, then, refused, cancelId](QDBusPendingCallWatcher *w) mutable {
        w->deleteLater();
        bool authorized = false;
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ErrorMessage
            && (reply.errorName() == QLatin1String("org.freedesktop.DBus.Error.NoReply") || reply.errorName() == QLatin1String("org.freedesktop.DBus.Error.Timeout"))) {
            QDBusMessage cancel = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"), QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                                                 QStringLiteral("org.freedesktop.PolicyKit1.Authority"), QStringLiteral("CancelCheckAuthorization"));
            cancel << cancelId;
            conn.call(cancel, QDBus::NoBlock);
        }
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const QDBusArgument arg = reply.arguments().first().value<QDBusArgument>();
            arg.beginStructure();
            arg >> authorized;
            arg.endStructure();
        }
        if (!authorized) {
            if (refused) refused();
            conn.send(msg.createErrorReply(QDBusError::AccessDenied, QStringLiteral("Not allowed.")));
            return;
        }
        const QString why = then();
        if (why == QLatin1String("\x01")) return;   // then() sent its own reply
        conn.send(why.isEmpty() ? msg.createReply() : msg.createErrorReply(QDBusError::Failed, why));
    });
}

void Service::log(const QString &kind, const QString &text, qint64 uid)
{
    QJsonObject e{{"time", now()}, {"kind", kind}, {"text", text}};
    if (uid >= 0) e.insert(QStringLiteral("uid"), uid);   // (Activity: that person's, and root's)
    m_activity.prepend(e);
    // Remote access has a share of its own (review L8): its lines can't push
    // the rest of what happened out, nor the rest its lines
    constexpr int kMostOther = 200, kMostRemote = 150;
    int remote = 0, other = 0;
    for (qsizetype i = 0; i < m_activity.size();) {
        const bool r = m_activity.at(i).toObject().value(QLatin1String("kind")).toString() == QLatin1String("remote");
        if (++(r ? remote : other) > (r ? kMostRemote : kMostOther)) m_activity.removeAt(i);
        else ++i;
    }
    writeJson(kState + QStringLiteral("/activity.json"), QJsonDocument(m_activity));
}

bool Service::quietOn() const
{
    return m_quietUntil < 0 || m_quietUntil > now();
}

void Service::loadState()
{
    const QJsonObject s = readJson(kState + QStringLiteral("/state.json"));
    m_level = s.value(QLatin1String("level")).toString(QStringLiteral("standard"));
    m_travel.load(s.value(QLatin1String("travel")).toObject());
    m_offline = s.value(QLatin1String("offline")).toBool();
    m_quietUntil = s.value(QLatin1String("quietUntil")).toInteger();
    m_blocklists = s.value(QLatin1String("blocklists")).toObject(QJsonObject{{"malware", true}, {"trackers", false}});
    m_incoming = s.value(QLatin1String("incoming")).toArray();
    // (Zirah Remote's rules for work in a file of their own, remote.h load;
    // a damaged one is moved aside, and the rules all off are written at once)
    m_remote.workFile = kState + QStringLiteral("/remote-work.json");
    m_remote.load(s.value(QLatin1String("remote")).toObject(), readJson(kRelayWhere), m_remote.readWork());
    m_relayWhereWritten = readJson(kRelayWhere);
    if (m_remote.workDamaged()) m_remote.saveWork();
    m_hotspot.load(s.value(QLatin1String("hotspot")).toObject());
    QFile a(kState + QStringLiteral("/activity.json"));
    if (a.open(QIODevice::ReadOnly)) m_activity = QJsonDocument::fromJson(a.readAll()).array();
}

void Service::saveState()
{
    const bool ok = writeJson(kState + QStringLiteral("/state.json"),
              QJsonDocument(QJsonObject{{"level", m_level}, {"travel", m_travel.saved()}, {"offline", m_offline}, {"quietUntil", m_quietUntil},
                                        {"blocklists", m_blocklists}, {"incoming", m_incoming}, {"remote", m_remote.saved()},
                                        {"hotspot", m_hotspot.saved()}}));
    if (!ok) qWarning("zirah-securityd: %s/state.json couldn't be written", qPrintable(kState));
    // (Zirah Remote's relay's where, in its own file: RemoteAccess::whereSaved)
    const QJsonObject where = m_remote.whereSaved();
    if (where != m_relayWhereWritten) {
        if (where.isEmpty()) QFile::remove(kRelayWhere);
        else writeJson(kRelayWhere, QJsonDocument(where));
        m_relayWhereWritten = where;
    }
    // (the rules for work: their changes are written before they're made, remote.h setRules)
    m_remote.saveWork();
}
