// SPDX-License-Identifier: GPL-3.0-or-later
#include "remote.h"

#include <QDateTime>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QProcess>
#include <QSaveFile>

#include <pwd.h>

#include <algorithm>

namespace {
const QString kSshChoices = QStringLiteral("/etc/ssh/sshd_config.d/50-zirah-choices.conf");
constexpr quint16 kSshPort = 22;
constexpr quint16 kVncPort = 5900;

qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

QString userName(uint uid)
{
    const passwd *pw = getpwuid(uid);
    return pw ? QString::fromLocal8Bit(pw->pw_name) : QString::number(uid);
}

// Runs a program and returns what it printed (and whether it worked)
QByteArray run(const QString &program, const QStringList &args, bool *ok = nullptr, int ms = 15000)
{
    QProcess p;
    p.start(program, args);
    const bool done = p.waitForFinished(ms);
    if (ok) *ok = done && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    return p.readAllStandardOutput();
}

QString clock(qint64 t) { return QDateTime::fromSecsSinceEpoch(t).toString(QStringLiteral("HH:mm")); }

// The computer's address on the network it's on now (the interface is the
// first part of the network's id, "iface/gateway")
QString addressOn(const QString &networkId)
{
    const QNetworkInterface nif = QNetworkInterface::interfaceFromName(networkId.section(u'/', 0, 0));
    for (const QNetworkAddressEntry &e : nif.addressEntries())
        if (e.ip().protocol() == QAbstractSocket::IPv4Protocol && !e.ip().isLoopback()) return e.ip().toString();
    for (const QNetworkAddressEntry &e : nif.addressEntries())
        if (!e.ip().isLoopback() && !e.ip().isLinkLocal()) return e.ip().toString();
    return {};
}
}   // namespace

RemoteAccess::RemoteAccess(QObject *parent) : QObject(parent) {}

// ---- saved state ---------------------------------------------------------

static QJsonObject partJson(bool on, uint owner, qint64 until, int hours, const QString &where, const QJsonArray &networks, const QJsonObject &choices)
{
    return QJsonObject{{"on", on}, {"owner", qint64(owner)}, {"until", until}, {"hours", hours}, {"where", where},
                       {"networks", networks}, {"choices", choices}};
}

void RemoteAccess::load(const QJsonObject &saved)
{
    m_held = saved.value(QLatin1String("held")).toObject();
    for (auto [part, key] : {std::pair{&m_login, "login"}, std::pair{&m_desktop, "desktop"}}) {
        const QJsonObject o = saved.value(QLatin1String(key)).toObject();
        part->on = o.value(QLatin1String("on")).toBool();
        part->owner = uint(o.value(QLatin1String("owner")).toInteger());
        part->until = o.value(QLatin1String("until")).toInteger();
        part->hours = o.value(QLatin1String("hours")).toInt(4);
        part->where = o.value(QLatin1String("where")).toString(QStringLiteral("trusted"));
        part->networks = o.value(QLatin1String("networks")).toArray();
        part->choices = o.value(QLatin1String("choices")).toObject();
        // Before the trusted list, each switch kept its own networks
        for (const QJsonValue &n : std::as_const(part->networks))
            if (!m_trusted.contains(n.toString())) m_trusted.insert(n.toString(), QString());
    }
    const QJsonObject trusted = saved.value(QLatin1String("trusted")).toObject();
    for (auto it = trusted.begin(); it != trusted.end(); ++it) m_trusted.insert(it.key(), it.value());
}

QJsonObject RemoteAccess::saved() const
{
    return QJsonObject{
        {"login", partJson(m_login.on, m_login.owner, m_login.until, m_login.hours, m_login.where, m_login.networks, m_login.choices)},
        {"desktop", partJson(m_desktop.on, m_desktop.owner, m_desktop.until, m_desktop.hours, m_desktop.where, m_desktop.networks, m_desktop.choices)},
        {"trusted", m_trusted}, {"held", m_held}};
}

void RemoteAccess::applyAtStart(bool strict)
{
    const bool expired = m_login.until > 0 && now() >= m_login.until;
    if (m_login.on && !strict && !expired) {
        run(QStringLiteral("ssh-keygen"), {QStringLiteral("-A")});
        writeSshChoices();
        run(QStringLiteral("systemctl"), {QStringLiteral("start"), QStringLiteral("ssh.service")});
        refreshSessions();
    } else {
        if (m_login.on) emit logged(QStringLiteral("remote"), strict ? QStringLiteral("Remote login turned off: Strict keeps it off")
                                                                     : QStringLiteral("Remote login turned off by itself"));
        m_login.on = false;
        run(QStringLiteral("systemctl"), {QStringLiteral("stop"), QStringLiteral("ssh.service"), QStringLiteral("ssh.socket")});
    }
    if (m_desktop.on && (strict || (m_desktop.until > 0 && now() >= m_desktop.until))) {
        m_desktop.on = false;
        emit logged(QStringLiteral("remote"), QStringLiteral("Remote desktop turned off by itself"));
    }
}

// ---- what Control Panel and the shell read --------------------------------

bool RemoteAccess::reachable(const Part &p, const QString &networkId) const
{
    if (!p.on || networkId == QLatin1String("none")) return false;
    return p.where == QLatin1String("any") || m_trusted.contains(networkId);
}

QJsonObject RemoteAccess::status(const QString &networkId, const QString &networkName) const
{
    const QString ip = addressOn(networkId);
    QJsonArray sessions;
    for (const Session &s : m_sessions)
        sessions.append(QJsonObject{{"id", s.id}, {"user", s.user}, {"from", s.from}, {"since", s.since}});
    const QJsonObject lc = m_login.choices, dc = m_desktop.choices;
    return QJsonObject{
        {"network", networkName}, {"address", ip}, {"trusted", m_trusted.contains(networkId)},
        {"login", QJsonObject{
            {"on", m_login.on}, {"until", m_login.until}, {"hours", m_login.hours}, {"where", m_login.where},
            {"here", reachable(m_login, networkId)}, {"owner", userName(m_login.owner)}, {"ownerUid", qint64(m_login.owner)},
            {"who", lc.value(QLatin1String("who")).toString(QStringLiteral("me"))}, {"keys", lc.value(QLatin1String("keys")).toBool(true)},
            {"fingerprint", m_login.on ? fingerprint() : QString()}, {"port", kSshPort}, {"sessions", sessions}}},
        {"desktop", QJsonObject{
            {"on", m_desktop.on}, {"until", m_desktop.until}, {"hours", m_desktop.hours}, {"where", m_desktop.where},
            {"here", reachable(m_desktop, networkId)}, {"owner", userName(m_desktop.owner)}, {"ownerUid", qint64(m_desktop.owner)},
            {"ask", dc.value(QLatin1String("ask")).toBool(true)}, {"can", dc.value(QLatin1String("can")).toString(QStringLiteral("use"))},
            {"port", kVncPort}}}};
}

bool RemoteAccess::ownsListener(const QString &proto, quint16 port, uint uid) const
{
    // The shell's door for remote desktop: asked about per connection, not as
    // an app. Also for a moment after it's turned off, until the shell closes
    // it; the firewall opens the port only while remote desktop is on anyway.
    return proto == QLatin1String("tcp") && port == kVncPort && m_desktop.owner != 0 && uid == m_desktop.owner;
}

QList<quint16> RemoteAccess::ports(const QString &networkId) const
{
    QList<quint16> out;
    if (reachable(m_login, networkId)) out << kSshPort;
    if (reachable(m_desktop, networkId)) out << kVncPort;
    return out;
}

QList<quint16> RemoteAccess::portsTrusted() const
{
    QList<quint16> out;
    if (m_login.on) out << kSshPort;
    if (m_desktop.on) out << kVncPort;
    return out;
}

QString RemoteAccess::fingerprint() const
{
    if (m_fingerprint.isEmpty()) {
        // "256 SHA256:abc… root@host (ED25519)"
        const QString line = QString::fromUtf8(run(QStringLiteral("ssh-keygen"), {QStringLiteral("-l"), QStringLiteral("-f"), QStringLiteral("/etc/ssh/ssh_host_ed25519_key.pub")})).trimmed();
        m_fingerprint = line.section(u' ', 1, 1);
    }
    return m_fingerprint;
}

// ---- turning on and off --------------------------------------------------

RemoteAccess::Part RemoteAccess::partFrom(const QJsonObject &choices, uint uid, const QString &networkId)
{
    Part p;
    p.on = true;
    p.owner = uid;
    p.hours = choices.value(QLatin1String("hours")).toInt(4);
    if (p.hours < 0 || p.hours > 24) p.hours = 4;
    p.until = p.hours > 0 ? now() + qint64(p.hours) * 3600 : 0;
    p.where = choices.value(QLatin1String("where")).toString() == QLatin1String("any") ? QStringLiteral("any") : QStringLiteral("trusted");
    if (p.where == QLatin1String("trusted") && networkId != QLatin1String("none")) p.networks = QJsonArray{networkId};
    p.choices = choices;
    return p;
}

QString RemoteAccess::describe(const Part &p, const QString &networkName)
{
    QString s = p.until > 0 ? QStringLiteral(", until %1").arg(clock(p.until)) : QStringLiteral(", with no end time");
    s += p.where == QLatin1String("any") ? QStringLiteral(", on any network") : QStringLiteral(", only on %1").arg(networkName);
    return s;
}

void RemoteAccess::writeSshChoices()
{
    const QJsonObject c = m_login.choices;
    const bool keysOnly = c.value(QLatin1String("keys")).toBool(true);
    const bool admins = c.value(QLatin1String("who")).toString() == QLatin1String("admins");
    QByteArray conf = "# Written by Zirah's security service: the choices made in Control Panel >\n"
                      "# Sharing when remote login was turned on. 40-zirah-base.conf has the rest.\n";
    conf += keysOnly ? "PasswordAuthentication no\n" : "PasswordAuthentication yes\n";
    conf += "PubkeyAuthentication yes\n";
    conf += admins ? QByteArray("AllowGroups sudo\n") : "AllowUsers " + userName(m_login.owner).toLocal8Bit() + '\n';
    QSaveFile f(kSshChoices);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(conf);
        if (f.commit()) QFile::setPermissions(kSshChoices, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    }
}

QString RemoteAccess::setLogin(bool on, const QJsonObject &choices, uint uid, const QString &networkId, const QString &networkName, bool strict)
{
    if (!on) {
        if (m_login.on) stopLogin(QStringLiteral("by %1").arg(userName(uid)));
        return {};
    }
    if (strict) return QStringLiteral("Strict keeps remote access off. Choose Standard in Security Center first.");
    const bool was = m_login.on;
    m_login = partFrom(choices, uid, networkId);
    if (m_login.where == QLatin1String("trusted")) setTrusted(networkId, networkName, true);
    // This computer's own host keys, made the first time (the image has none)
    run(QStringLiteral("ssh-keygen"), {QStringLiteral("-A")});
    m_fingerprint.clear();
    writeSshChoices();
    bool ok = false;
    run(QStringLiteral("systemctl"), {was ? QStringLiteral("reload-or-restart") : QStringLiteral("restart"), QStringLiteral("ssh.service")}, &ok, 30000);
    if (!ok) {
        m_login.on = false;
        run(QStringLiteral("systemctl"), {QStringLiteral("stop"), QStringLiteral("ssh.service")});
        emit changed();
        return QStringLiteral("Remote login couldn't start. Console has the details.");
    }
    emit logged(QStringLiteral("remote"), QStringLiteral("Remote login turned on by %1").arg(userName(uid)) + describe(m_login, networkName));
    refreshSessions();
    emit changed();
    return {};
}

QString RemoteAccess::setDesktop(bool on, const QJsonObject &choices, uint uid, const QString &networkId, const QString &networkName, bool strict)
{
    if (!on) {
        if (m_desktop.on) {
            m_desktop.on = false;
            emit logged(QStringLiteral("remote"), QStringLiteral("Remote desktop turned off by %1").arg(userName(uid)));
            emit changed();
        }
        return {};
    }
    if (strict) return QStringLiteral("Strict keeps remote access off. Choose Standard in Security Center first.");
    m_desktop = partFrom(choices, uid, networkId);
    if (m_desktop.where == QLatin1String("trusted")) setTrusted(networkId, networkName, true);
    const bool ask = choices.value(QLatin1String("ask")).toBool(true);
    emit logged(QStringLiteral("remote"), QStringLiteral("Remote desktop turned on by %1").arg(userName(uid)) + describe(m_desktop, networkName)
                                              + (ask ? QStringLiteral(", asking before each connection") : QStringLiteral(", letting in anyone with the password")));
    emit changed();
    return {};
}

void RemoteAccess::stopLogin(const QString &why)
{
    m_login.on = false;
    run(QStringLiteral("systemctl"), {QStringLiteral("stop"), QStringLiteral("ssh.service"), QStringLiteral("ssh.socket")});
    // Stopping the service leaves logins that already started: end them too
    for (const Session &s : std::as_const(m_sessions)) run(QStringLiteral("loginctl"), {QStringLiteral("terminate-session"), s.id});
    m_sessions.clear();
    m_since.clear();
    emit logged(QStringLiteral("remote"), QStringLiteral("Remote login turned off ") + why);
    emit changed();
}

void RemoteAccess::keepOn(const QString &which)
{
    Part &p = which == QLatin1String("desktop") ? m_desktop : m_login;
    if (!p.on || p.until == 0) return;
    p.until = qMax(p.until, now()) + qint64(p.hours) * 3600;
    emit logged(QStringLiteral("remote"), (which == QLatin1String("desktop") ? QStringLiteral("Remote desktop") : QStringLiteral("Remote login"))
                                              + QStringLiteral(" kept on until %1").arg(clock(p.until)));
    emit changed();
}

void RemoteAccess::allOff(const QString &why)
{
    if (m_login.on) stopLogin(why);
    if (m_desktop.on) {
        m_desktop.on = false;
        emit logged(QStringLiteral("remote"), QStringLiteral("Remote desktop turned off ") + why);
        emit changed();
    }
}

void RemoteAccess::hold(bool on, bool strict)
{
    if (on == held()) return;
    if (on) {
        m_held = QJsonObject{{"login", m_login.on}, {"desktop", m_desktop.on}};
        allOff(QStringLiteral("while you travel"));
        return;
    }
    const QJsonObject was = m_held;
    m_held = {};
    const auto still = [](const Part &p) { return p.until == 0 || now() < p.until; };
    if (strict) return;
    if (was.value(QLatin1String("login")).toBool() && still(m_login)) {
        m_login.on = true;
        applyAtStart(false);
        emit logged(QStringLiteral("remote"), QStringLiteral("Remote login is on again, as before the trip"));
    }
    if (was.value(QLatin1String("desktop")).toBool() && still(m_desktop)) {
        m_desktop.on = true;
        emit logged(QStringLiteral("remote"), QStringLiteral("Remote desktop is on again, as before the trip"));
    }
    emit changed();
}

bool RemoteAccess::disconnect(const QString &session)
{
    for (const Session &s : std::as_const(m_sessions)) {
        if (s.id != session) continue;
        run(QStringLiteral("loginctl"), {QStringLiteral("terminate-session"), s.id});
        emit logged(QStringLiteral("remote"), QStringLiteral("%1's remote login from %2 was ended").arg(s.user, s.from));
        refreshSessions();
        emit changed();
        return true;
    }
    return false;
}

void RemoteAccess::setTrusted(const QString &networkId, const QString &name, bool on)
{
    if (networkId.isEmpty() || networkId == QLatin1String("none") || m_trusted.contains(networkId) == on) return;
    if (on) m_trusted.insert(networkId, name);
    else m_trusted.remove(networkId);
    emit logged(QStringLiteral("network"), on ? QStringLiteral("Trusted %1").arg(name) : QStringLiteral("No longer trusting %1").arg(name));
    emit changed();
}

// ---- every 2 seconds -----------------------------------------------------

void RemoteAccess::refreshSessions()
{
    QList<Session> found;
    if (m_login.on) {
        QStringList ids;
        const QJsonArray list = QJsonDocument::fromJson(run(QStringLiteral("loginctl"), {QStringLiteral("list-sessions"), QStringLiteral("--json=short")})).array();
        for (const QJsonValue &v : list) ids << v.toObject().value(QLatin1String("session")).toString();
        if (!ids.isEmpty()) {
            // Blocks of key=value, one per session, in the order asked
            const QString out = QString::fromUtf8(run(QStringLiteral("loginctl"), QStringList{QStringLiteral("show-session")} + ids
                                                      + QStringList{QStringLiteral("-p"), QStringLiteral("Id"), QStringLiteral("-p"), QStringLiteral("Name"),
                                                                    QStringLiteral("-p"), QStringLiteral("Service"), QStringLiteral("-p"), QStringLiteral("RemoteHost"),
                                                                    QStringLiteral("-p"), QStringLiteral("State")}));
            for (const QString &block : out.split(QStringLiteral("\n\n"), Qt::SkipEmptyParts)) {
                QHash<QString, QString> kv;
                for (const QString &line : block.split(u'\n', Qt::SkipEmptyParts)) kv.insert(line.section(u'=', 0, 0), line.section(u'=', 1));
                if (kv.value(QStringLiteral("Service")) != QLatin1String("sshd") || kv.value(QStringLiteral("State")) == QLatin1String("closing")) continue;
                Session s;
                s.id = kv.value(QStringLiteral("Id"));
                s.user = kv.value(QStringLiteral("Name"));
                s.from = kv.value(QStringLiteral("RemoteHost"));
                if (s.from.isEmpty()) s.from = QStringLiteral("another computer");
                if (!m_since.contains(s.id)) {
                    m_since.insert(s.id, now());
                    emit logged(QStringLiteral("remote"), QStringLiteral("%1 logged in remotely from %2").arg(s.user, s.from));
                }
                s.since = m_since.value(s.id);
                found << s;
            }
        }
    }
    QSet<QString> present;
    for (const Session &s : std::as_const(found)) present.insert(s.id);
    for (auto it = m_since.begin(); it != m_since.end();) it = present.contains(it.key()) ? std::next(it) : m_since.erase(it);
    const bool differ = found.size() != m_sessions.size()
                        || !std::equal(found.cbegin(), found.cend(), m_sessions.cbegin(), [](const Session &a, const Session &b) { return a.id == b.id; });
    m_sessions = found;
    if (differ) emit changed();
}

void RemoteAccess::tick()
{
    const qint64 t = now();
    if (m_login.on && m_login.until > 0 && t >= m_login.until) stopLogin(QStringLiteral("by itself"));
    if (m_desktop.on && m_desktop.until > 0 && t >= m_desktop.until) {
        m_desktop.on = false;
        emit logged(QStringLiteral("remote"), QStringLiteral("Remote desktop turned off by itself"));
        emit changed();
    }
    if (m_login.on || !m_sessions.isEmpty()) refreshSessions();
}
