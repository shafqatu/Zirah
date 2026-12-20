// SPDX-License-Identifier: GPL-3.0-or-later
#include "tailscale.h"
#include "tools.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <memory>

namespace {
const QString kState = QStringLiteral("/var/lib/ferrix-security/tailscale.json");
const QString kGo = QStringLiteral("/run/ferrix-security/tailscaled.go");          // tailscaled may run (its drop-in's condition)
const QString kAuthKey = QStringLiteral("/run/ferrix-security/tailscale-authkey");
const QString kCli = QStringLiteral("/usr/bin/tailscale");
const QString kDaemon = QStringLiteral("/usr/sbin/tailscaled");
const QString kSock = QStringLiteral("/run/tailscale/tailscaled.sock");
const QString kUnit = QStringLiteral("tailscaled.service");
const QString kDefaultControl = QStringLiteral("https://controlplane.tailscale.com");
const QString kMagicDns = QStringLiteral("100.100.100.100");

tools::Ran ts(const QStringList &args, int ms = 8000) { return tools::run(kCli, args, {}, ms); }

QString systemdUnit(const QString &method, const QString &unit)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                    QStringLiteral("org.freedesktop.systemd1.Manager"), method);
    m << unit << QStringLiteral("replace");
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 15000);
    return r.type() == QDBusMessage::ErrorMessage ? r.errorMessage() : QString();
}

qint64 secs(const QString &iso)
{
    const QDateTime t = QDateTime::fromString(iso, Qt::ISODate);
    return t.isValid() && t.date().year() > 2000 ? t.toSecsSinceEpoch() : 0;
}

QJsonArray strings(const QJsonValue &v)
{
    QJsonArray out;
    for (const QJsonValue &x : v.toArray()) out << x.toString();
    return out;
}

// "home-server.tail1234.ts.net." → "home-server"
QString shortName(const QJsonObject &n)
{
    const QString dns = n.value(QLatin1String("DNSName")).toString().section(u'.', 0, 0);
    return dns.isEmpty() ? n.value(QLatin1String("HostName")).toString() : dns;
}

// Tailscale's own words, made plainer where it's known
QString plain(QByteArray err)
{
    err = err.trimmed();
    const QString last = QString::fromUtf8(err).section(u'\n', -1).trimmed();
    if (last.contains(QLatin1String("invalid key")) || last.contains(QLatin1String("authkey"))) return QObject::tr("That auth key wasn’t accepted (it may have expired or been used).");
    if (last.contains(QLatin1String("no such host")) || last.contains(QLatin1String("dial tcp"))) return QObject::tr("Couldn’t reach the control server. Is this computer online?");
    return last.left(200);
}

const QRegularExpression kAuthUrl(QStringLiteral("\"AuthURL\"\\s*:\\s*\"(https?://[^\"\\s]+)\""));
}   // namespace

Tailscale::Tailscale(QObject *parent) : QObject(parent) {}

// ---- The person's choices -----------------------------------------------------------

void Tailscale::load()
{
    const QJsonObject o = tools::readJson(kState);
    m_magicDns = o.value(QLatin1String("magicDns")).toBool(true);
    m_allowLan = o.value(QLatin1String("allowLan")).toBool(true);
    m_acceptRoutes = o.value(QLatin1String("acceptRoutes")).toBool(false);
    m_startAtBoot = o.value(QLatin1String("startAtBoot")).toBool(true);
    m_reach = o.value(QLatin1String("reach")).toBool(false);
    m_untrustedOnly = o.value(QLatin1String("untrustedOnly")).toBool(false);
    m_killSwitch = o.value(QLatin1String("killSwitch")).toBool(true);
    m_signedIn = o.value(QLatin1String("signedIn")).toBool(false);
    m_exitChoice = o.value(QLatin1String("exitChoice")).toString();
}

void Tailscale::save() const
{
    tools::writeFile(kState, QJsonDocument(QJsonObject{{"magicDns", m_magicDns}, {"allowLan", m_allowLan}, {"acceptRoutes", m_acceptRoutes},
                                                       {"startAtBoot", m_startAtBoot}, {"reach", m_reach}, {"untrustedOnly", m_untrustedOnly},
                                                       {"killSwitch", m_killSwitch}, {"signedIn", m_signedIn}, {"exitChoice", m_exitChoice}})
                                 .toJson(QJsonDocument::Compact));
}

void Tailscale::start()
{
    m_present = QFileInfo(kCli).isExecutable() && QFileInfo(kDaemon).isExecutable();
    // "Join when Ferrix starts": before anyone signs in to Ferrix, like Wi-Fi
    if (m_present && m_signedIn && m_startAtBoot) startDaemon();
}

// ---- tailscaled -----------------------------------------------------------------------

bool Tailscale::startDaemon()
{
    tools::writeFile(kGo, "1\n", 0600);
    const QString why = systemdUnit(QStringLiteral("StartUnit"), kUnit);
    if (!why.isEmpty()) {
        m_error = tr("Tailscale didn’t start: %1").arg(why);
        emit changed();
        return false;
    }
    return true;
}

void Tailscale::stopDaemon()
{
    QFile::remove(kGo);
    systemdUnit(QStringLiteral("StopUnit"), kUnit);
}

QString Tailscale::up(const QJsonObject &how)
{
    if (!m_present) return tr("Tailscale isn’t on this computer: get it first (Add a VPN › Tailscale).");
    const QString server = how.value(QLatin1String("server")).toString().trimmed();
    const QByteArray key = how.value(QLatin1String("authKey")).toString().trimmed().toUtf8();
    static const QRegularExpression url(QStringLiteral("^https?://[A-Za-z0-9.-]+(:[0-9]{1,5})?(/[A-Za-z0-9._~/%-]*)?$"));
    static const QRegularExpression keyRe(QStringLiteral("^[A-Za-z0-9_:-]{8,200}$"));
    if (!server.isEmpty() && server != kDefaultControl && !url.match(server).hasMatch()) return tr("That isn’t a control server’s address (https://…).");
    if (!key.isEmpty() && !keyRe.match(QString::fromLatin1(key)).hasMatch()) return tr("That doesn’t look like an auth key.");
    if (m_up) { m_up->kill(); m_up->deleteLater(); m_up = nullptr; }
    m_error.clear();
    m_authUrl.clear();
    m_conflict.clear();
    if (!startDaemon()) return m_error;
    // Connecting again is "up" and nothing else: with any option, even --json,
    // Tailscale wants every setting named that isn't its own default (Ferrix
    // always has one: --accept-dns=false) and refuses otherwise, so Connect
    // after Disconnect did nothing (found on 20 Dec 2026). A sign-in that ran
    // out meanwhile comes with its page in the status.
    QStringList args{QStringLiteral("up")};
    const bool again = m_signedIn && server.isEmpty() && key.isEmpty();
    if (!again) {
        // A first sign-in: Ferrix's own choices, nothing kept from before
        args << QStringLiteral("--json") << QStringLiteral("--reset") << QStringLiteral("--accept-dns=false")
             << QStringLiteral("--accept-routes=%1").arg(m_acceptRoutes ? QStringLiteral("true") : QStringLiteral("false"));
        if (!server.isEmpty() && server != kDefaultControl) args << QStringLiteral("--login-server=") + server;
        if (!key.isEmpty()) args << QStringLiteral("--auth-key=file:") + kAuthKey;
    }
    // tailscaled needs a moment for its socket after starting
    auto *wait = new QTimer(this);
    auto tries = std::make_shared<int>(0);
    connect(wait, &QTimer::timeout, this, [this, wait, tries, args, key] {
        if (!QFileInfo::exists(kSock) && ++*tries < 40) return;
        wait->stop();
        wait->deleteLater();
        runUp(args, key);
    });
    wait->start(250);
    emit logged(QStringLiteral("vpn"), again ? tr("Tailscale connecting") : tr("Tailscale: signing in"));
    emit changed();
    return {};
}

void Tailscale::runUp(const QStringList &args, const QByteArray &authKey)
{
    if (!authKey.isEmpty()) tools::writeFile(kAuthKey, authKey + '\n', 0600);
    m_up = new QProcess(this);
    m_upOut.clear();
    QProcess *proc = m_up;
    connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc] {
        m_upOut += proc->readAllStandardOutput();
        const auto m = kAuthUrl.match(QString::fromUtf8(m_upOut));
        if (m.hasMatch() && m.captured(1) != m_authUrl) {
            m_authUrl = m.captured(1);
            emit changed();
        }
    });
    connect(proc, &QProcess::finished, this, [this, proc](int code, QProcess::ExitStatus st) {
        QFile::remove(kAuthKey);
        if (st == QProcess::NormalExit && code != 0) m_error = plain(proc->readAllStandardError());
        if (m_up == proc) m_up = nullptr;
        proc->deleteLater();
        readStatus();
        emit changed();
    });
    // Signing in may take a while; not forever
    QTimer::singleShot(15 * 60 * 1000, proc, [proc] { proc->kill(); });
    proc->start(kCli, args);
}

QString Tailscale::down()
{
    if (!m_present) return {};
    if (m_up) m_up->kill();
    m_error.clear();
    if (m_running) {
        const tools::Ran r = ts({QStringLiteral("down")}, 10000);
        if (!r.ok) return plain(r.err);
    }
    m_since = 0;
    m_exitNow.clear();
    emit exitNodeChanged(false, m_allowLan, m_killSwitch);
    emit logged(QStringLiteral("vpn"), tr("Tailscale disconnected"));
    readStatus();
    emit changed();
    return {};
}

QString Tailscale::logout()
{
    if (!m_present) return {};
    if (m_up) m_up->kill();
    if (m_running) ts({QStringLiteral("logout")}, 15000);
    stopDaemon();
    m_signedIn = false;
    m_exitChoice.clear();
    m_exitNow.clear();
    m_running = false;
    m_since = 0;
    m_authUrl.clear();
    m_user.clear();
    m_tailnet.clear();
    m_self = QJsonObject();
    m_peers = m_turnedAway = QJsonArray();
    save();
    emit exitNodeChanged(false, m_allowLan, m_killSwitch);
    emit reachChanged();
    emit logged(QStringLiteral("vpn"), tr("Signed out of Tailscale"));
    emit changed();
    return {};
}

QString Tailscale::setPrefs(const QStringList &args)
{
    if (!m_running) return {};
    const tools::Ran r = ts(QStringList{QStringLiteral("set")} + args, 10000);
    return r.ok ? QString() : plain(r.err);
}

QString Tailscale::set(const QJsonObject &o)
{
    auto flag = [&o](const char *k, bool &v) {
        if (!o.contains(QLatin1String(k))) return false;
        v = o.value(QLatin1String(k)).toBool();
        return true;
    };
    if (o.contains(QLatin1String("exitNode"))) {
        const QString id = o.value(QLatin1String("exitNode")).toString();
        if (!id.isEmpty()) {
            bool offers = false;
            for (const QJsonValue &v : std::as_const(m_peers)) {
                const QJsonObject p = v.toObject();
                if (p.value(QLatin1String("id")).toString() == id) offers = p.value(QLatin1String("exitNodeOption")).toBool();
            }
            if (!offers) return tr("That device doesn’t offer to be an exit node.");
        }
        m_exitChoice = id;
        m_conflict.clear();
    }
    flag("magicDns", m_magicDns);
    if (flag("allowLan", m_allowLan)) {
        const QString why = setPrefs({QStringLiteral("--exit-node-allow-lan-access=%1").arg(m_allowLan ? QStringLiteral("true") : QStringLiteral("false"))});
        if (!why.isEmpty()) return why;
    }
    if (flag("acceptRoutes", m_acceptRoutes)) {
        const QString why = setPrefs({QStringLiteral("--accept-routes=%1").arg(m_acceptRoutes ? QStringLiteral("true") : QStringLiteral("false"))});
        if (!why.isEmpty()) return why;
    }
    flag("startAtBoot", m_startAtBoot);
    flag("untrustedOnly", m_untrustedOnly);
    flag("killSwitch", m_killSwitch);
    const bool reachWas = m_reach;
    flag("reach", m_reach);
    save();
    if (m_reach != reachWas) {
        emit logged(QStringLiteral("firewall"), m_reach ? tr("Your tailnet may reach what you share on this computer")
                                                        : tr("Your tailnet may no longer reach this computer"));
        emit reachChanged();
    }
    m_namesShape.clear();
    applyExit(true);
    applyNames();
    emit changed();
    return {};
}

// ---- Exit node and names ----------------------------------------------------------------

void Tailscale::applyExit(bool force)
{
    const bool connected = m_running && m_backend == QLatin1String("Running");
    const QString want = !connected || (m_untrustedOnly && m_trusted) ? QString() : m_exitChoice;
    if (connected && (want != m_exitNow || force)) {
        QString ip;
        for (const QJsonValue &v : std::as_const(m_peers)) {
            const QJsonObject p = v.toObject();
            if (p.value(QLatin1String("id")).toString() != want) continue;
            for (const QJsonValue &a : p.value(QLatin1String("ips")).toArray())
                if (!a.toString().contains(u':')) { ip = a.toString(); break; }
        }
        if (want.isEmpty() || !ip.isEmpty()) {
            const tools::Ran r = ts({QStringLiteral("set"), QStringLiteral("--exit-node=") + ip,
                                     QStringLiteral("--exit-node-allow-lan-access=%1").arg(m_allowLan ? QStringLiteral("true") : QStringLiteral("false"))}, 10000);
            if (!r.ok) {
                m_error = plain(r.err);
            } else {
                if (!want.isEmpty() && want != m_exitNow) {
                    const QString name = peerName(ip);
                    emit logged(QStringLiteral("vpn"), tr("Exit node: %1").arg(name));
                    emit exitNodeTakesOver(name);
                } else if (want.isEmpty() && !m_exitNow.isEmpty()) {
                    emit logged(QStringLiteral("vpn"), tr("Exit node off"));
                }
                m_exitNow = want;
                m_namesShape.clear();
            }
        }
    }
    // (started again after a fall, it's on its way back: the exit node still counts, and its kill switch holds)
    const bool comingBack = m_running && (m_backend.isEmpty() || m_backend == QLatin1String("NoState") || m_backend == QLatin1String("Starting"));
    if (!connected && !comingBack) m_exitNow.clear();
    emit exitNodeChanged(!m_exitNow.isEmpty(), m_allowLan, m_killSwitch);
}

void Tailscale::giveWay(const QString &vpnName)
{
    if (m_exitChoice.isEmpty() && m_exitNow.isEmpty()) return;
    QString name;
    for (const QJsonValue &v : std::as_const(m_peers))
        if (v.toObject().value(QLatin1String("id")).toString() == (m_exitNow.isEmpty() ? m_exitChoice : m_exitNow))
            name = v.toObject().value(QLatin1String("name")).toString();
    m_exitChoice.clear();
    save();
    applyExit(true);
    emit note(QStringLiteral("ts-vpn-exit-off"), QJsonObject{{"vpn", vpnName}, {"exitNode", name}});
    emit changed();
}

void Tailscale::setConflict(const QString &vpnName)
{
    m_conflict = vpnName;
    emit changed();
}

void Tailscale::applyNames()
{
    const bool connected = m_running && m_backend == QLatin1String("Running") && QFileInfo::exists(QStringLiteral("/sys/class/net/") + iface());
    QStringList domains;
    if (connected && m_magicDns) {
        if (!m_exitNow.isEmpty()) domains << QStringLiteral("~.");
        else if (!m_tailnet.isEmpty()) domains << u'~' + m_tailnet;
    }
    const QString shape = connected ? domains.join(u' ') : QStringLiteral("-");
    // What systemd-resolved has for it now (the link is made again when tailscaled restarts)
    if (connected) {
        const QString have = QString::fromUtf8(tools::run(QStringLiteral("/usr/bin/resolvectl"), {QStringLiteral("domain"), iface()}, {}, 2000).out).section(QStringLiteral("): "), 1).trimmed();
        if (shape == m_namesShape && have == domains.join(u' ')) return;
    } else if (shape == m_namesShape) {
        return;
    }
    m_namesShape = shape;
    if (!connected) return;
    if (domains.isEmpty()) {
        tools::run(QStringLiteral("/usr/bin/resolvectl"), {QStringLiteral("revert"), iface()}, {}, 3000);
        return;
    }
    tools::run(QStringLiteral("/usr/bin/resolvectl"), {QStringLiteral("dns"), iface(), kMagicDns}, {}, 3000);
    tools::run(QStringLiteral("/usr/bin/resolvectl"), QStringList{QStringLiteral("domain"), iface()} + domains, {}, 3000);
    tools::run(QStringLiteral("/usr/bin/resolvectl"), {QStringLiteral("default-route"), iface(), m_exitNow.isEmpty() ? QStringLiteral("no") : QStringLiteral("yes")}, {}, 3000);
}

// ---- Watching it ---------------------------------------------------------------------------

void Tailscale::tick(bool trusted)
{
    ++m_ticks;
    if (m_ticks % 5 == 1) {
        // The add-on joins the running system when it's fetched (no restart)
        const bool present = QFileInfo(kCli).isExecutable() && QFileInfo(kDaemon).isExecutable();
        if (present != m_present) {
            m_present = present;
            if (present) emit logged(QStringLiteral("vpn"), tr("Tailscale is on this computer"));
            emit changed();
        }
    }
    if (!m_present) {
        if (m_running) { m_running = false; emit reachChanged(); emit changed(); }
        return;
    }
    if (m_ticks % 2 == 0) {
        // (a tailscaled that fell over is started again at once: still running,
        // or its exit node's kill switch would let go just then)
        const QByteArray unit = tools::run(QStringLiteral("/usr/bin/systemctl"), {QStringLiteral("is-active"), kUnit}, {}, 3000).out.trimmed();
        const bool running = (unit == "active" && (m_running || QFileInfo::exists(kSock)))
                             || (m_running && (unit == "activating" || unit == "deactivating"));
        if (running != m_running) {
            m_running = running;
            if (!running) { m_backend.clear(); m_since = 0; m_exitNow.clear(); emit exitNodeChanged(false, m_allowLan, m_killSwitch); }
            emit reachChanged();
            emit changed();
        }
        if (running) readStatus();
    }
    if (trusted != m_trusted) {
        m_trusted = trusted;
        if (m_untrustedOnly) applyExit();
    }
    if (!m_running) return;
    if (m_ticks % 5 == 2) applyNames();
    if (m_ticks % 10 == 4) readPrefs();
    if (m_ticks % 15 == 3) readTurnedAway();
}

void Tailscale::readStatus()
{
    const tools::Ran r = ts({QStringLiteral("status"), QStringLiteral("--json")}, 6000);
    const QJsonObject s = QJsonDocument::fromJson(r.out).object();
    if (s.isEmpty()) return;
    const QJsonObject before = status();
    const QString backend = s.value(QLatin1String("BackendState")).toString();
    m_version = s.value(QLatin1String("Version")).toString().section(u'-', 0, 0);
    if (!s.value(QLatin1String("AuthURL")).toString().isEmpty()) m_authUrl = s.value(QLatin1String("AuthURL")).toString();
    if (backend == QLatin1String("Running")) m_authUrl.clear();
    const QJsonObject self = s.value(QLatin1String("Self")).toObject();
    m_self = QJsonObject{{"name", shortName(self)}, {"dnsName", self.value(QLatin1String("DNSName")).toString().chopped(self.value(QLatin1String("DNSName")).toString().endsWith(u'.') ? 1 : 0)},
                         {"ips", strings(self.value(QLatin1String("TailscaleIPs")))}, {"os", self.value(QLatin1String("OS")).toString()}};
    const QJsonObject tailnet = s.value(QLatin1String("CurrentTailnet")).toObject();
    m_tailnet = tailnet.value(QLatin1String("MagicDNSSuffix")).toString(s.value(QLatin1String("MagicDNSSuffix")).toString());
    m_user = s.value(QLatin1String("User")).toObject().value(QString::number(self.value(QLatin1String("UserID")).toInteger())).toObject()
                 .value(QLatin1String("LoginName")).toString();
    QList<QJsonObject> peers;
    QString exitNow;
    const QJsonObject peerMap = s.value(QLatin1String("Peer")).toObject();
    for (auto it = peerMap.begin(); it != peerMap.end(); ++it) {
        const QJsonObject p = it.value().toObject();
        const QString cur = p.value(QLatin1String("CurAddr")).toString();
        QJsonObject o{{"id", p.value(QLatin1String("ID")).toString()}, {"name", shortName(p)},
                      {"dnsName", p.value(QLatin1String("DNSName")).toString().section(u'.', 0, -2)},
                      {"ips", strings(p.value(QLatin1String("TailscaleIPs")))}, {"os", p.value(QLatin1String("OS")).toString()},
                      {"online", p.value(QLatin1String("Online")).toBool()}, {"active", p.value(QLatin1String("Active")).toBool()},
                      {"direct", !cur.isEmpty()}, {"relay", p.value(QLatin1String("Relay")).toString()},
                      {"lastSeen", secs(p.value(QLatin1String("LastSeen")).toString())},
                      {"exitNodeOption", p.value(QLatin1String("ExitNodeOption")).toBool()}, {"exitNode", p.value(QLatin1String("ExitNode")).toBool()},
                      {"rx", p.value(QLatin1String("RxBytes")).toInteger()}, {"tx", p.value(QLatin1String("TxBytes")).toInteger()},
                      {"routes", strings(p.value(QLatin1String("PrimaryRoutes")))}};
        if (o.value(QLatin1String("exitNode")).toBool()) exitNow = o.value(QLatin1String("id")).toString();
        peers << o;
    }
    std::sort(peers.begin(), peers.end(), [](const QJsonObject &a, const QJsonObject &b) {
        const bool ao = a.value(QLatin1String("online")).toBool(), bo = b.value(QLatin1String("online")).toBool();
        return ao != bo ? ao : a.value(QLatin1String("name")).toString() < b.value(QLatin1String("name")).toString();
    });
    m_peers = QJsonArray();
    for (const QJsonObject &p : peers) m_peers << p;
    bool exitMoved = false;
    if (backend == QLatin1String("Running")) {
        exitMoved = m_exitNow.isEmpty() != exitNow.isEmpty();
        m_exitNow = exitNow;
        if (m_since == 0) m_since = tools::now();
        if (!m_signedIn) {
            // Just signed in: Ferrix's choices on top of Tailscale's defaults
            m_signedIn = true;
            save();
            setPrefs({QStringLiteral("--auto-update=false"), QStringLiteral("--accept-dns=false"),
                      QStringLiteral("--accept-routes=%1").arg(m_acceptRoutes ? QStringLiteral("true") : QStringLiteral("false"))});
            emit logged(QStringLiteral("vpn"), tr("Signed in to Tailscale (%1)").arg(m_tailnet));
        }
    } else {
        m_since = 0;
    }
    const bool wasRunning = m_backend == QLatin1String("Running");
    m_backend = backend;
    if (wasRunning != (backend == QLatin1String("Running"))) { applyExit(true); emit reachChanged(); }
    else if (exitMoved) emit exitNodeChanged(!m_exitNow.isEmpty(), m_allowLan, m_killSwitch);
    // What went through changes all the time: told every 30 seconds, the rest at once
    auto withoutBytes = [](QJsonObject o) {
        QJsonArray peers;
        for (const QJsonValue &v : o.value(QLatin1String("peers")).toArray()) {
            QJsonObject p = v.toObject();
            p.remove(QStringLiteral("rx"));
            p.remove(QStringLiteral("tx"));
            peers << p;
        }
        o[QStringLiteral("peers")] = peers;
        return o;
    };
    const QJsonObject after = status();
    if (withoutBytes(after) != withoutBytes(before) || (after != before && tools::now() - m_bytesTold >= 30)) {
        m_bytesTold = tools::now();
        emit changed();
    }
}

void Tailscale::readPrefs()
{
    const QJsonObject p = QJsonDocument::fromJson(ts({QStringLiteral("debug"), QStringLiteral("prefs")}, 5000).out).object();
    if (p.isEmpty()) return;
    const QString control = p.value(QLatin1String("ControlURL")).toString();
    if (control != m_controlUrl) { m_controlUrl = control; emit changed(); }
    // Tailscale's own updater stays off: Ferrix updates it with its add-on
    if (p.value(QLatin1String("AutoUpdate")).toObject().value(QLatin1String("Apply")).toBool()) setPrefs({QStringLiteral("--auto-update=false")});
}

void Tailscale::readTurnedAway()
{
    QJsonArray out;
    const qint64 now = tools::now();
    const qint64 midnight = QDateTime(QDate::currentDate(), QTime(0, 0)).toSecsSinceEpoch();
    for (const char *set : {"tailnet_tries4", "tailnet_tries6"}) {
        const tools::Ran r = tools::run(QStringLiteral("/usr/sbin/nft"), {QStringLiteral("-j"), QStringLiteral("list"), QStringLiteral("set"),
                                                                          QStringLiteral("inet"), QStringLiteral("ferrix"), QString::fromLatin1(set)}, {}, 3000);
        if (!r.ok) continue;
        for (const QJsonValue &item : QJsonDocument::fromJson(r.out).object().value(QLatin1String("nftables")).toArray()) {
            const QJsonObject s = item.toObject().value(QLatin1String("set")).toObject();
            const qint64 timeout = s.value(QLatin1String("timeout")).toInteger(86400);
            for (const QJsonValue &e : s.value(QLatin1String("elem")).toArray()) {
                const QJsonObject el = e.toObject().value(QLatin1String("elem")).toObject();
                const QJsonArray val = el.value(QLatin1String("val")).toObject().value(QLatin1String("concat")).toArray();
                if (val.size() != 3) continue;
                const qint64 first = now - (el.value(QLatin1String("timeout")).toInteger(timeout) - el.value(QLatin1String("expires")).toInteger());
                if (first < midnight) continue;
                const QJsonValue proto = val.at(1);
                const QString ip = val.at(0).toString();
                out << QJsonObject{{"first", first}, {"ip", ip}, {"peer", peerName(ip)},
                                   {"proto", proto.isString() ? proto.toString() : (proto.toInt() == 6 ? QStringLiteral("tcp") : QStringLiteral("udp"))},
                                   {"port", val.at(2).toInt()},
                                   {"count", el.value(QLatin1String("counter")).toObject().value(QLatin1String("packets")).toInteger(1)}};
            }
        }
    }
    QList<QJsonObject> list;
    for (const QJsonValue &v : std::as_const(out)) list << v.toObject();
    std::sort(list.begin(), list.end(), [](const QJsonObject &a, const QJsonObject &b) { return a.value(QLatin1String("first")).toInteger() < b.value(QLatin1String("first")).toInteger(); });
    QJsonArray sorted;
    for (const QJsonObject &o : list) sorted << o;
    if (sorted != m_turnedAway) { m_turnedAway = sorted; emit changed(); }
}

QString Tailscale::peerName(const QString &ip) const
{
    for (const QJsonValue &v : m_peers) {
        const QJsonObject p = v.toObject();
        if (p.value(QLatin1String("ips")).toArray().contains(ip)) return p.value(QLatin1String("name")).toString();
    }
    return {};
}

bool Tailscale::exitUp() const
{
    for (const QJsonValue &v : m_peers)
        if (v.toObject().value(QLatin1String("id")).toString() == m_exitNow) return v.toObject().value(QLatin1String("online")).toBool();
    return true;
}

QJsonObject Tailscale::status() const
{
    QString state;
    if (!m_present) state = QStringLiteral("absent");
    else if (!m_running) state = m_up ? QStringLiteral("starting") : m_signedIn ? QStringLiteral("stopped") : QStringLiteral("off");
    else if (m_backend == QLatin1String("Running")) state = QStringLiteral("on");
    else if (m_backend == QLatin1String("NeedsLogin") || m_backend == QLatin1String("NeedsMachineAuth")) state = m_authUrl.isEmpty() && m_up ? QStringLiteral("starting") : QStringLiteral("login");
    else if (m_backend == QLatin1String("Stopped")) state = m_up ? QStringLiteral("starting") : QStringLiteral("stopped");
    else state = QStringLiteral("starting");
    return QJsonObject{{"present", m_present}, {"running", m_running}, {"state", state}, {"authUrl", m_authUrl}, {"error", m_error},
                       {"version", m_version}, {"user", m_user}, {"tailnet", m_tailnet},
                       {"controlServer", m_controlUrl == kDefaultControl ? QString() : m_controlUrl},
                       {"self", m_self}, {"peers", m_peers}, {"exitNode", m_exitNow}, {"exitChoice", m_exitChoice},
                       {"settings", QJsonObject{{"magicDns", m_magicDns}, {"allowLan", m_allowLan}, {"acceptRoutes", m_acceptRoutes},
                                                {"startAtBoot", m_startAtBoot}, {"reach", m_reach}, {"untrustedOnly", m_untrustedOnly},
                                                {"killSwitch", m_killSwitch}}},
                       {"since", m_since}, {"turnedAway", m_turnedAway}, {"conflict", m_conflict}};
}
