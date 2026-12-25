// SPDX-License-Identifier: GPL-3.0-or-later
#include "runner.h"

#include "link.h"
#include "names.h"

#include "../p12.h"
#include "../tools.h"

#include <QCoreApplication>
#include <QDir>
#include <QHostAddress>
#include <QRegularExpression>

#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <grp.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <pwd.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/un.h>

extern char **environ;

namespace {
const QString kRun = QStringLiteral("/run/zirah-security");
const QString kKeys = QStringLiteral("/etc/zirah/vpn");
const QString kHook = QStringLiteral("/usr/libexec/zirah/zirah-vpn-hook");
const QString kSelf = QStringLiteral("/usr/libexec/zirah/zirah-vpn-run");
const QString kUser = QStringLiteral("zirah-vpn");
constexpr int kIfId = tunnel::kMark;

// For strongSwan's, pppd's and xl2tpd's settings: in double quotes, with
// nothing in it that ends them
bool quotable(const QString &s)
{
    for (const QChar ch : s) if (ch.unicode() < 0x20 || ch.unicode() == 0x7f) return false;
    return true;
}
QByteArray quoted(const QString &s)
{
    QByteArray b = s.toUtf8();
    b.replace('\\', "\\\\").replace('"', "\\\"");
    return '"' + b + '"';
}
// strongSwan's secrets can be written in base64: no quoting to get wrong
QByteArray secret(const QString &s) { return "0s" + s.toUtf8().toBase64(); }

bool owned(const QString &path, uid_t uid, gid_t gid, mode_t mode)
{
    const QByteArray p = QFile::encodeName(path);
    return ::chown(p.constData(), uid, gid) == 0 && ::chmod(p.constData(), mode) == 0;
}
}   // namespace

Runner::Runner(const QString &id, QObject *parent) : QObject(parent), m_id(id), m_dir(QStringLiteral("/run/zirah-vpn/") + id)
{
    m_cfg = tools::readJson(kRun + QStringLiteral("/vpn-%1.json").arg(id));
    connect(&m_server, &QLocalServer::newConnection, this, [this] {
        QLocalSocket *s = m_server.nextPendingConnection();
        if (m_client) { m_client->disconnect(this); m_client->deleteLater(); }
        m_client = s;
        m_in.clear();
        connect(s, &QLocalSocket::readyRead, this, [this] {
            m_in += m_client->readAll();
            int nl;
            while ((nl = m_in.indexOf('\n')) >= 0) { const QByteArray l = m_in.left(nl); m_in.remove(0, nl + 1); line(l.trimmed()); }
        });
        for (const QByteArray &l : std::as_const(m_early)) s->write(l);
        m_early.clear();
    });
    m_gather.setSingleShot(true);
    m_gather.setInterval(400);
    connect(&m_gather, &QTimer::timeout, this, [this] { up(m_ipsec); });
}

bool Runner::start()
{
    if (m_cfg.isEmpty()) { qWarning("zirah-vpn-run: no settings for %s", qPrintable(m_id)); return false; }
    m_user = c("user");
    const passwd *pw = ::getpwnam(kUser.toLatin1().constData());
    if (!pw) { qWarning("zirah-vpn-run: no user zirah-vpn"); return false; }
    QDir().mkpath(m_dir);
    owned(QStringLiteral("/run/zirah-vpn"), 0, 0, 0755);
    owned(m_dir, 0, pw->pw_gid, 0750);
    const QString path = kRun + QStringLiteral("/vpn-%1.mgmt").arg(m_id);
    QLocalServer::removeServer(path);
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!m_server.listen(path)) { qWarning("zirah-vpn-run: %s", qPrintable(m_server.errorString())); return false; }
    return true;
}

// ---- The security service ------------------------------------------------------------

void Runner::tell(const QByteArray &l)
{
    if (m_client && m_client->state() == QLocalSocket::ConnectedState) { m_client->write(l + '\n'); m_client->flush(); }
    else if (m_early.size() < 50) m_early << l + '\n';
}
void Runner::tell(const char *what, const QJsonObject &o) { tell(QByteArray(">ZIRAH:") + what + ',' + QJsonDocument(o).toJson(QJsonDocument::Compact).toBase64()); }

void Runner::state(const char *what, const QString &why)
{
    QString w = why;
    w.replace(u',', QStringLiteral("\u201a")).replace(u'\n', u' ');   // (a comma ends a word in this language)
    tell(">STATE:" + QByteArray::number(tools::now()) + ',' + what + ',' + w.toUtf8());
}

void Runner::ask(const QJsonObject &q) { tell("ASK", q); }

void Runner::line(const QByteArray &l)
{
    const auto object = [&l] { return QJsonDocument::fromJson(QByteArray::fromBase64(l.mid(l.indexOf(' ') + 1))).object(); };
    if (l.startsWith("hold release")) {
        if (m_started) return;
        m_started = true;
        const QString kind = c("kind");
        if (kind == QLatin1String("openconnect")) startGateway();
        else if (kind == QLatin1String("ikev2") || kind == QLatin1String("l2tp")) startIpsec();
        else if (kind == QLatin1String("sstp")) startSstp();
        else fail(tr("This Zirah doesn’t know this kind of VPN."));
    } else if (l.startsWith("answer ")) {
        answered(object());
    } else if (l.startsWith("web ") && m_sock >= 0) {
        QJsonObject o = object();
        o.insert(QStringLiteral("t"), QStringLiteral("web"));
        vpnlink::send(m_sock, o);
    }
}

void Runner::answered(const QJsonObject &a)
{
    if (c("kind") == QLatin1String("openconnect")) {
        QJsonObject o = a;
        o.insert(QStringLiteral("t"), QStringLiteral("answer"));
        if (m_sock >= 0) vpnlink::send(m_sock, o);
        return;
    }
    const QJsonObject f = a.value(QLatin1String("fields")).toObject();
    if (f.contains(QLatin1String("user"))) m_user = f.value(QLatin1String("user")).toString();
    m_password = f.value(QLatin1String("password")).toString();
    if (!quotable(m_user) || !quotable(m_password)) { askPassword(tr("That can’t be a user name or password.")); return; }
    tell("KEEP", QJsonObject{{"user", m_user}});
    m_needsPassword = false;
    state("CONNECTING");
    if (c("kind") == QLatin1String("ikev2")) initiate();
    else if (c("kind") == QLatin1String("l2tp")) startL2tp();
    else startSstp();
}

void Runner::askPassword(const QString &error)
{
    m_needsPassword = true;
    ask(QJsonObject{{"kind", "vpn-form"}, {"error", error}, {"fields", QJsonArray{
        QJsonObject{{"name", "user"}, {"type", "user"}, {"value", m_user}}, QJsonObject{{"name", "password"}, {"type", "password"}}}}});
}

void Runner::fail(const QString &why)
{
    if (m_stopping) return;
    tell(">ZIRAH:DONE");
    state("EXITING", why);
    quit();
}

void Runner::quit()
{
    if (m_client && m_client->state() == QLocalSocket::ConnectedState && m_client->bytesToWrite() > 0) m_client->waitForBytesWritten(500);
    clear();
    QCoreApplication::exit(0);
}

void Runner::stop()
{
    if (m_stopping) return;
    m_stopping = true;
    if (m_sock >= 0) vpnlink::send(m_sock, {{"t", "cancel"}});
    if (m_gateway.state() != QProcess::NotRunning) {
        m_gateway.terminate();
        m_gateway.waitForFinished(4000);   // it signs out
    }
    if (m_charon.state() != QProcess::NotRunning && m_up)
        tools::run(QStringLiteral("/usr/sbin/swanctl"), {QStringLiteral("--terminate"), QStringLiteral("--ike"), QStringLiteral("vpn"), QStringLiteral("--timeout"), QStringLiteral("2"),
                                                          QStringLiteral("--uri"), QStringLiteral("unix://%1/vici").arg(m_dir)}, {}, 3000);
    quit();
}

void Runner::clear()
{
    m_gather.stop();
    for (QProcess *p : {&m_gateway, &m_ppp, &m_swanctl, &m_charon}) {
        if (p->state() == QProcess::NotRunning) continue;
        p->disconnect(this);
        p->terminate();
        if (!p->waitForFinished(3000)) { p->kill(); p->waitForFinished(1000); }
    }
    if (m_notify) { m_notify->setEnabled(false); m_notify->deleteLater(); m_notify = nullptr; }
    if (m_sock >= 0) { ::close(m_sock); m_sock = -1; }
    if (m_hookNotify) { m_hookNotify->setEnabled(false); m_hookNotify->deleteLater(); m_hookNotify = nullptr; }
    if (m_hook >= 0) { ::close(m_hook); m_hook = -1; }
    tools::run(QStringLiteral("/usr/sbin/nft"), {QStringLiteral("delete"), QStringLiteral("table"), QStringLiteral("inet"), QStringLiteral("zirah_vpnrun")}, {}, 3000);
    tunnel::undo();
    m_up = false;
    QDir(m_dir).removeRecursively();
}

void Runner::again(const QString &why, int ms)
{
    if (m_stopping) return;
    state("RECONNECTING", why);
    clear();
    QDir().mkpath(m_dir);
    if (const passwd *pw = ::getpwnam(kUser.toLatin1().constData())) owned(m_dir, 0, pw->pw_gid, 0750);
    m_again.disconnect(this);
    m_again.setSingleShot(true);
    connect(&m_again, &QTimer::timeout, this, [this] {
        if (m_stopping) return;
        if (c("kind") == QLatin1String("openconnect")) startGateway();
        else if (c("kind") == QLatin1String("sstp")) startSstp();
        else startIpsec();
    });
    m_again.start(ms);
}

void Runner::up(const tunnel::Settings &s)
{
    const QString why = tunnel::apply(s, m_cfg.value(QLatin1String("names")).toBool(true));
    if (!why.isEmpty()) { fail(why); return; }
    m_up = true;
    m_tries = 0;
    tell(">ZIRAH:DONE");
    tell(">ZIRAH:SENDS," + QByteArray(s.all() ? "all" : "some") + ',' + s.includes.mid(0, 40).join(u' ').toLatin1());
    state("CONNECTED");
}

// ---- The network under it ----------------------------------------------------------------

QByteArray Runner::uplink()
{
    QByteArray out;
    for (const char *v : {"-4", "-6"}) {
        const tools::Ran r = tools::run(QStringLiteral("/usr/sbin/ip"), {QStringLiteral("-j"), QLatin1String(v), QStringLiteral("route"), QStringLiteral("show"), QStringLiteral("default"), QStringLiteral("table"), QStringLiteral("main")}, {}, 2000);
        for (const QJsonValue &j : QJsonDocument::fromJson(r.out).array()) {
            const QJsonObject o = j.toObject();
            if (!o.value(QLatin1String("type")).toString().isEmpty()) continue;   // ("unreachable")
            out += o.value(QLatin1String("dev")).toString().toUtf8() + ' ' + o.value(QLatin1String("gateway")).toString().toUtf8() + ' ' + o.value(QLatin1String("prefsrc")).toString().toUtf8() + '\n';
        }
    }
    return out;
}

void Runner::watchUplink()
{
    if (m_links >= 0) return;
    m_links = ::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_ROUTE);
    sockaddr_nl a{};
    a.nl_family = AF_NETLINK;
    a.nl_groups = RTMGRP_LINK | RTMGRP_IPV4_IFADDR | RTMGRP_IPV4_ROUTE | RTMGRP_IPV6_ROUTE;
    if (m_links < 0 || ::bind(m_links, reinterpret_cast<sockaddr *>(&a), sizeof a) < 0) return;
    m_uplink = uplink();
    m_settled.setSingleShot(true);
    m_settled.setInterval(1500);
    connect(&m_settled, &QTimer::timeout, this, [this] {
        const QByteArray now = uplink();
        if (now == m_uplink) return;
        m_uplink = now;
        if (now.isEmpty() || m_stopping || m_needsPassword) return;
        // A network at last (Wi-Fi after the computer started), or another one:
        // a try that can't work any more, or the wait for the next, is over
        const bool gateway = c("kind") == QLatin1String("openconnect");
        if (!m_up && (m_again.isActive() || !gateway)) { again({}, 200); return; }
        if (m_up && m_gateway.state() == QProcess::Running) ::kill(pid_t(m_gateway.processId()), SIGUSR1);
    });
    m_linksNotify = new QSocketNotifier(m_links, QSocketNotifier::Read, this);
    connect(m_linksNotify, &QSocketNotifier::activated, this, [this] {
        char buf[16384];
        while (::recv(m_links, buf, sizeof buf, 0) > 0) { }
        m_settled.start();
    });
}

// ---- A company's gateway: the other half, as zirah-vpn ---------------------------------

QString Runner::said(const QString &words)
{
    static const struct { const char *from; const char *to; } list[] = {
        {"That isn’t a gateway’s address", QT_TR_NOOP("That isn’t a VPN server’s address.")},
        {"The sign-in didn’t finish", QT_TR_NOOP("The sign-in didn’t finish.")},
        {"The gateway didn’t accept the sign-in", QT_TR_NOOP("The VPN’s server didn’t accept the sign-in.")},
        {"The gateway didn’t start the tunnel", QT_TR_NOOP("The VPN’s server didn’t start the tunnel.")},
        {"The gateway ended the VPN", QT_TR_NOOP("The VPN’s server ended it.")},
        // libopenconnect's, on a server's certificate
        {"signer not found", QT_TR_NOOP("Its certificate isn’t signed by anyone this computer knows.")},
        {"signer not a CA certificate", QT_TR_NOOP("Its certificate isn’t signed by anyone this computer knows.")},
        {"insecure algorithm", QT_TR_NOOP("Its certificate uses an old, weak signature.")},
        {"certificate not yet activated", QT_TR_NOOP("Its certificate isn’t valid yet. Check this computer’s clock.")},
        {"certificate expired", QT_TR_NOOP("Its certificate has run out.")},
        {"certificate revoked", QT_TR_NOOP("Its certificate has been taken back.")},
        {"signature verification failed", QT_TR_NOOP("Its certificate’s signature is wrong.")},
        {"certificate does not match hostname", QT_TR_NOOP("Its certificate is for another name.")},
        // and on reaching it
        {"getaddrinfo failed", QT_TR_NOOP("There’s no server by that name.")},
        {"Failed to connect to", QT_TR_NOOP("The VPN’s server isn’t answering.")},
        {"Failed to open HTTPS connection", QT_TR_NOOP("The VPN’s server isn’t answering.")},
        {"Failed to reconnect", QT_TR_NOOP("The VPN’s server isn’t answering.")},
    };
    for (const auto &w : list) if (words.startsWith(QString::fromUtf8(w.from))) return tr(w.to);
    return words;   // (anything else in libopenconnect's English: better than nothing)
}

void Runner::mark(int fd)
{
    const int m = tunnel::kMark;
    ::setsockopt(fd, SOL_SOCKET, SO_MARK, &m, sizeof m);
}

// The server's address now, asked past the kill switch; the one from before
// when nothing answers (the computer has only just started)
void Runner::freshAddress()
{
    const QString ip = vpnnames::lookUp(c("server"), mark);
    if (!ip.isEmpty()) m_cfg.insert(QStringLiteral("ip"), ip);
}

void Runner::startGateway()
{
    freshAddress();
    int pair[2];
    if (::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair) != 0) { fail(tr("Couldn’t start the VPN.")); return; }
    const int big = 1 << 20;
    for (const int s : pair) { ::setsockopt(s, SOL_SOCKET, SO_SNDBUF, &big, sizeof big); ::setsockopt(s, SOL_SOCKET, SO_RCVBUF, &big, sizeof big); }
    m_sock = pair[0];
    const passwd *pw = ::getpwnam(kUser.toLatin1().constData());
    if (!pw) {
        // (0.9.8) Its user gone since start() looked: never run it as anyone else
        ::close(pair[0]);
        ::close(pair[1]);
        m_sock = -1;
        fail(tr("Couldn’t start the VPN."));
        return;
    }
    watchUplink();
    const uid_t uid = pw->pw_uid;
    const gid_t gid = pw->pw_gid;
    // Its certificates, where it may read them
    QJsonObject start = m_cfg;
    start.insert(QStringLiteral("t"), QStringLiteral("start"));
    for (const auto &[key, file] : {std::pair{"cert", "p12"}, std::pair{"ca", "ca"}}) {
        start.remove(QLatin1String(key));
        const QByteArray data = tools::readFile(kKeys + u'/' + m_id + u'.' + QLatin1String(file));
        const QString to = m_dir + u'/' + QLatin1String(file);
        if (data.isEmpty() || !tools::writeFile(to, data, 0600) || !owned(to, uid, gid, 0400)) continue;
        start.insert(QLatin1String(key), to);
    }
    start.insert(QStringLiteral("certPass"), QString::fromUtf8(tools::readFile(kKeys + u'/' + m_id + QStringLiteral(".p12pass"), 4096)));
    const int other = pair[1];
    m_gateway.setChildProcessModifier([uid, gid, other] {
        if (other == 3) ::fcntl(3, F_SETFD, 0);
        else if (::dup2(other, 3) != 3) ::_exit(126);
        if (::setgroups(0, nullptr) || ::setresgid(gid, gid, gid) || ::setresuid(uid, uid, uid)) ::_exit(126);
        ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
    });
    m_gateway.setProcessChannelMode(QProcess::ForwardedChannels);
    m_gateway.disconnect(this);
    connect(&m_gateway, &QProcess::finished, this, [this] { if (!m_stopping) { gatewaySays(); fail(tr("The VPN stopped by itself.")); } });
    m_gateway.start(kSelf, {QStringLiteral("--gateway")});
    ::close(other);
    if (!m_gateway.waitForStarted(5000)) { fail(tr("Couldn’t start the VPN.")); return; }
    m_notify = new QSocketNotifier(m_sock, QSocketNotifier::Read, this);
    connect(m_notify, &QSocketNotifier::activated, this, [this] { gatewaySays(); });
    vpnlink::send(m_sock, start);
}

void Runner::gatewaySays()
{
    while (m_sock >= 0 && !m_stopping) {
        QJsonObject o;
        int fd = -1;
        const int r = vpnlink::receive(m_sock, &o, &fd, MSG_DONTWAIT);
        if (r <= 0) { if (r == 0 && m_notify) m_notify->setEnabled(false); return; }
        const QString t = o.value(QLatin1String("t")).toString();
        if (t == QLatin1String("mark")) {
            const unsigned mark = tunnel::kMark;
            if (fd >= 0) ::setsockopt(fd, SOL_SOCKET, SO_MARK, &mark, sizeof mark);
            // (a server that doesn't answer: 15 seconds, not the kernel's two minutes)
            const int tries = 3;
            if (fd >= 0) ::setsockopt(fd, IPPROTO_TCP, TCP_SYNCNT, &tries, sizeof tries);
            vpnlink::send(m_sock, {{"t", "marked"}});
        } else if (t == QLatin1String("form")) {
            o.remove(QStringLiteral("t"));
            o.insert(QStringLiteral("kind"), QStringLiteral("vpn-form"));
            if (const QString e = o.value(QLatin1String("error")).toString(); !e.isEmpty()) o.insert(QStringLiteral("error"), said(e));
            ask(o);
        } else if (t == QLatin1String("cert")) {
            ask(QJsonObject{{"kind", "vpn-cert"}, {"reason", said(o.value(QLatin1String("reason")).toString())}, {"hash", o.value(QLatin1String("hash"))}, {"host", o.value(QLatin1String("host"))}});
        } else if (t == QLatin1String("web")) {
            o.remove(QStringLiteral("t"));
            o.insert(QStringLiteral("kind"), QStringLiteral("vpn-web"));
            ask(o);
        } else if (t == QLatin1String("webdone")) {
            tell(">ZIRAH:DONE");
        } else if (t == QLatin1String("keep")) {
            o.remove(QStringLiteral("t"));
            tell("KEEP", o);
        } else if (t == QLatin1String("state")) {
            const QString s = o.value(QLatin1String("state")).toString();
            if (s == QLatin1String("on")) state("CONNECTED");
            else if (s == QLatin1String("trying")) state("RECONNECTING", tr("The VPN’s server isn’t answering."));
            else if (s == QLatin1String("again")) { tunnel::undo(); m_up = false; state("RECONNECTING"); }
            else state("CONNECTING");
        } else if (t == QLatin1String("config")) {
            tunnel::Settings s;
            const auto list = [&o](const char *k) { QStringList l; for (const QJsonValue &v : o.value(QLatin1String(k)).toArray()) l << v.toString().trimmed(); return l; };
            if (!o.value(QLatin1String("addr")).toString().isEmpty()) s.addresses << tunnel::cidr(o.value(QLatin1String("addr")).toString(), QStringLiteral("32"));
            const QString six = o.value(QLatin1String("net6")).toString(), six1 = o.value(QLatin1String("addr6")).toString();
            if (!six.isEmpty() || !six1.isEmpty()) s.addresses << (six.isEmpty() ? six1 + QStringLiteral("/128") : six.section(u'/', 0, 0) + QStringLiteral("/128"));
            s.dns = list("dns");
            s.domains = list("domains");
            s.splitDomains = list("split");
            for (const QString &n : list("in")) s.includes << tunnel::cidr(n, {});
            for (const QString &n : list("out")) s.excludes << tunnel::cidr(n, {});
            s.mtu = o.value(QLatin1String("mtu")).toInt();
            const int tun = tunnel::openTun();
            if (tun < 0) { vpnlink::send(m_sock, {{"t", "tun"}, {"why", tr("Couldn’t make the tunnel.")}}); continue; }
            up(s);
            if (m_sock >= 0) vpnlink::send(m_sock, {{"t", "tun"}}, tun);
            ::close(tun);
        } else if (t == QLatin1String("end")) {
            if (o.value(QLatin1String("cancelled")).toBool()) tell(">ZIRAH:CANCELLED");
            const QString why = o.value(QLatin1String("why")).toString();
            // Not reached (the computer has just started, the server is off): again and again
            bool away = false;
            for (const char *w : {"getaddrinfo failed", "Failed to connect to", "Failed to open HTTPS connection", "Failed to reconnect"}) away = away || why.startsWith(QLatin1String(w));
            if (away) again(said(why), 10000);
            else fail(why.isEmpty() ? tr("The VPN stopped.") : said(why));
        }
        if (fd >= 0) ::close(fd);
    }
}

// ---- strongSwan (IKEv2, and L2TP's IPsec) -------------------------------------------------
//
// A strongSwan of its own, with its own settings and socket under
// /run/zirah-vpn/ID, only while the VPN is on. It sets no routes, addresses
// or names itself: it says them through zirah-vpn-hook.

void Runner::listenForHook()
{
    if (m_hook >= 0) return;
    const QByteArray path = QFile::encodeName(m_dir + QStringLiteral("/hook"));
    ::unlink(path.constData());
    m_hook = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    qstrncpy(a.sun_path, path.constData(), sizeof a.sun_path);
    if (m_hook < 0 || ::bind(m_hook, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0) { fail(tr("Couldn’t start the VPN.")); return; }
    ::chmod(path.constData(), 0600);
    m_hookNotify = new QSocketNotifier(m_hook, QSocketNotifier::Read, this);
    connect(m_hookNotify, &QSocketNotifier::activated, this, [this] {
        char buf[65536];
        ssize_t n;
        while (m_hook >= 0 && (n = ::recv(m_hook, buf, sizeof buf, 0)) > 0) hook(QJsonDocument::fromJson(QByteArray(buf, n)).object());
    });
}

bool Runner::markTunnel(const QByteArray &rules)
{
    // xl2tpd and sstpc can't mark what they send as the tunnel's own, so the
    // firewall does, for this service's connections to this one server
    const QByteArray table = "table inet zirah_vpnrun\ndelete table inet zirah_vpnrun\ntable inet zirah_vpnrun {\n  chain own {\n"
                             "    type route hook output priority -170; policy accept;\n" + rules + "  }\n}\n";
    const tools::Ran r = tools::run(QStringLiteral("/usr/sbin/nft"), {QStringLiteral("-f"), QStringLiteral("-")}, table, 5000);
    if (!r.ok) qWarning("zirah-vpn-run: %s", r.err.constData());
    return r.ok;
}

void Runner::startIpsec()
{
    watchUplink();
    freshAddress();
    listenForHook();
    const QString base = m_dir + QStringLiteral("/swanctl");
    for (const char *d : {"x509", "x509ca", "x509ocsp", "x509aa", "x509ac", "x509crl", "pubkey", "private", "rsa", "ecdsa", "pkcs8", "pkcs12", "conf.d"})
        QDir().mkpath(base + u'/' + QLatin1String(d));
    QFile::setPermissions(m_dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    const QByteArray plugins =
        // Only what a client of these two kinds needs, by name
        "  load_modular = no\n  load = nonce openssl aes gcm ccm ctr cmac hmac kdf sha1 sha2 md5 mgf1 curve25519 chapoly gcrypt drbg random pem pkcs1 pkcs7 pkcs8 "
        "x509 pubkey constraints revocation kernel-netlink socket-default updown vici eap-identity eap-mschapv2 eap-md5 eap-gtc eap-tls eap-ttls xauth-generic\n"
        "  plugins {\n    vici {\n      socket = unix://" + m_dir.toUtf8() + "/vici\n    }\n"
        "    socket-default {\n      fwmark = " + QByteArray::number(tunnel::kMark) + "\n    }\n"
        // (the server's names servers are said to zirah-vpn-hook, like the rest)
        "    updown {\n      dns_handler = yes\n    }\n  }\n";
    const QByteArray conf =
        "charon-systemd {\n  install_routes = no\n  install_virtual_ip = no\n  routing_table = 0\n  interfaces_ignore = " + tunnel::kIface.toLatin1() + "\n  port = 0\n  port_nat_t = 0\n  ignore_routing_tables = " + QByteArray::number(tunnel::kTable)
        + "\n  retransmit_tries = 4\n  retransmit_timeout = 2.0\n  delete_rekeyed_delay = 5\n  accept_private_algs = no\n" + plugins
        + "  journal {\n    default = -1\n  }\n"
        // (its words come here as they're said, and go on to the journal from here)
        "  filelog {\n    here {\n      path = stderr\n      flush_line = yes\n      default = 1\n      enc = 0\n      asn = 0\n    }\n  }\n}\nswanctl {\n  load = pem pkcs1 pkcs8 x509 pkcs7 revocation constraints pubkey openssl random\n}\n";
    if (!tools::writeFile(m_dir + QStringLiteral("/strongswan.conf"), conf, 0600)) { fail(tr("Couldn’t write the VPN’s settings.")); return; }
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("STRONGSWAN_CONF"), m_dir + QStringLiteral("/strongswan.conf"));
    env.insert(QStringLiteral("SWANCTL_DIR"), base);
    env.remove(QStringLiteral("NOTIFY_SOCKET"));
    m_charon.setProcessEnvironment(env);
    m_swanctl.setProcessEnvironment(env);
    m_charon.setProcessChannelMode(QProcess::MergedChannels);
    m_charon.disconnect(this);
    connect(&m_charon, &QProcess::readyRead, this, [this] {
        const QByteArray said = m_charon.readAll();
        std::fwrite(said.constData(), 1, said.size(), stderr);
        m_ikeWords = (m_ikeWords + said).right(65536);
        // IKEv1 has no words for a wrong shared key: the server can't read what
        // Zirah says from the third message on, and stays silent or can't be read either
        if (!m_stopping && m_swanctl.state() != QProcess::NotRunning && c("kind") == QLatin1String("l2tp")
            && m_ikeWords.contains("sending retransmit 2 of request message ID 0, seq 3") && !m_ikeWords.contains("established between")) {
            m_swanctl.disconnect(this);
            fail(tr("The server didn’t accept the shared key."));
        }
    });
    connect(&m_charon, &QProcess::finished, this, [this] { if (!m_stopping) again(tr("strongSwan stopped"), 5000); });
    m_charon.start(QStringLiteral("/usr/sbin/charon-systemd"), QStringList());
    if (!m_charon.waitForStarted(5000)) { fail(tr("strongSwan isn’t on this computer.")); return; }
    state("CONNECTING");
    m_tries = 0;
    ipsecReady();
}

void Runner::ipsecReady()
{
    if (m_stopping || m_charon.state() == QProcess::NotRunning) return;
    if (!QFile::exists(m_dir + QStringLiteral("/vici"))) {
        if (++m_tries > 60) { fail(tr("strongSwan didn’t start.")); return; }
        QTimer::singleShot(250, this, [this] { ipsecReady(); });
        return;
    }
    // L2TP's IPsec needs only its shared key; its user name and password come after it
    const QString auth = c("auth");
    if (c("kind") == QLatin1String("ikev2") && (auth.isEmpty() || auth == QLatin1String("eap")) && m_password.isEmpty()) { askPassword({}); return; }
    initiate();
}

void Runner::initiate()
{
    const bool l2tp = c("kind") == QLatin1String("l2tp");
    const QString base = m_dir + QStringLiteral("/swanctl");
    const QString auth = l2tp ? QStringLiteral("psk") : c("auth").isEmpty() ? QStringLiteral("eap") : c("auth");
    const QString server = c("server"), remoteId = c("identity").isEmpty() ? server : c("identity");
    const QString localId = c("localId");
    const QString psk = QString::fromUtf8(tools::readFile(kKeys + u'/' + m_id + QStringLiteral(".psk"), 4096)).trimmed();
    for (const QString &s : {remoteId, localId, m_user})
        if (!quotable(s)) { fail(tr("The VPN’s settings aren’t usable.")); return; }

    // Whose word counts for the server's certificate: the VPN's own authority
    // if it came with one, else the ones this computer trusts
    const QByteArray own = tools::readFile(kKeys + u'/' + m_id + QStringLiteral(".ca"));
    if (!own.isEmpty()) tools::writeFile(base + QStringLiteral("/x509ca/own.pem"), own, 0600);
    else if (auth != QLatin1String("psk"))
        for (const QFileInfo &f : QDir(QStringLiteral("/etc/ssl/certs")).entryInfoList({QStringLiteral("*.pem")}, QDir::Files))
            QFile::link(f.absoluteFilePath(), base + QStringLiteral("/x509ca/") + f.fileName());
    const QByteArray p12 = tools::readFile(kKeys + u'/' + m_id + QStringLiteral(".p12"));
    const QString p12pass = QString::fromUtf8(tools::readFile(kKeys + u'/' + m_id + QStringLiteral(".p12pass"), 4096));
    bool ownCert = false;
    if (!p12.isEmpty()) {
        // Opened here, not by strongSwan: it can't read every kind of .p12, and has to be told
        // which certificate to show. The key is in memory, root's alone, until strongSwan has it.
        const p12::Opened o = p12::open(p12, p12pass.toUtf8(), true);
        if (!o.ok) { fail(o.wrongPassword ? tr("The certificate’s password isn’t right.") : tr("This VPN’s certificate can’t be opened.")); return; }
        tools::writeFile(base + QStringLiteral("/private/own.pem"), o.key, 0600);
        ownCert = tools::writeFile(base + QStringLiteral("/x509/own.pem"), o.cert, 0600);
        if (o.others.contains("BEGIN CERTIFICATE")) tools::writeFile(base + QStringLiteral("/x509ca/with-own.pem"), o.others, 0600);
    }
    const QByteArray shown = ownCert ? "      certs = own.pem\n" : "";

    // Today's protection first; what old servers know (Windows Server as it
    // comes, home routers) only when the server turns the first down
    const QByteArray ike = m_old || l2tp ? "aes256-sha256-modp2048,aes256-sha1-modp2048,aes128-sha1-modp2048,aes256-sha256-modp1024,aes256-sha1-modp1024,aes128-sha1-modp1024,3des-sha1-modp2048,3des-sha1-modp1024"
                                         : "aes256gcm16-prfsha384-ecp384,aes256gcm16-prfsha256-ecp256,aes256-sha384-ecp384,aes256-sha256-ecp256,aes256-sha256-x25519,aes256-sha256-modp4096,aes256-sha256-modp3072,aes256-sha256-modp2048,aes128-sha256-ecp256,aes128-sha256-modp2048,default";
    const QByteArray esp = m_old || l2tp ? "aes256-sha256,aes256-sha1,aes128-sha256,aes128-sha1,3des-sha1" : "aes256gcm16,aes128gcm16,aes256-sha256,aes256-sha384,aes128-sha256,aes256-sha1,default";
    QByteArray conf = "connections {\n  vpn {\n    version = " + QByteArray(l2tp ? "1" : "2") + "\n    remote_addrs = " + c("ip").toLatin1()
                      + "\n    proposals = " + ike + "\n    dpd_delay = 30s\n    dpd_timeout = 150s\n    encap = yes\n    mobike = " + (l2tp ? "no" : "yes") + "\n    send_certreq = yes\n";
    if (!l2tp) conf += "    vips = 0.0.0.0, ::\n    if_id_in = " + QByteArray::number(kIfId) + "\n    if_id_out = " + QByteArray::number(kIfId) + "\n";
    conf += "    local {\n";
    if (auth == QLatin1String("eap")) conf += "      auth = eap\n      eap_id = " + quoted(m_user) + "\n" + (localId.isEmpty() ? "      id = " + quoted(m_user) + "\n" : "      id = " + quoted(localId) + "\n");
    else if (auth == QLatin1String("eap-tls")) conf += "      auth = eap-tls\n" + shown + (localId.isEmpty() ? QByteArray() : "      id = " + quoted(localId) + "\n");
    else if (auth == QLatin1String("cert")) conf += "      auth = pubkey\n" + shown + (localId.isEmpty() ? QByteArray() : "      id = " + quoted(localId) + "\n");
    else conf += "      auth = psk\n" + (localId.isEmpty() ? QByteArray() : "      id = " + quoted(localId) + "\n");
    conf += "    }\n    remote {\n      auth = " + QByteArray(auth == QLatin1String("psk") ? "psk" : "pubkey") + "\n      id = " + (l2tp ? QByteArray("%any") : quoted(remoteId)) + "\n    }\n";
    conf += "    children {\n      vpn {\n        esp_proposals = " + esp + "\n        set_mark_out = " + QByteArray::number(tunnel::kMark) + "\n";
    if (l2tp) conf += "        mode = transport\n        local_ts = dynamic[udp/1701]\n        remote_ts = dynamic[udp/1701]\n";
    else conf += "        mode = tunnel\n        remote_ts = 0.0.0.0/0, ::/0\n        updown = " + kHook.toUtf8() + ' ' + m_dir.toUtf8() + "/hook\n        dpd_action = restart\n        close_action = start\n";
    conf += "      }\n    }\n  }\n}\nsecrets {\n";
    if (auth == QLatin1String("eap")) conf += "  eap-own {\n    id = " + quoted(m_user) + "\n    secret = " + secret(m_password) + "\n  }\n";
    if (auth == QLatin1String("psk")) conf += "  ike-own {\n    secret = " + secret(psk) + "\n  }\n";
    conf += "}\n";
    // (strongSwan's swanctl looks for the certificates beside the file it's given)
    const QString file = base + QStringLiteral("/swanctl.conf"), uri = QStringLiteral("unix://%1/vici").arg(m_dir);
    if (!tools::writeFile(file, conf, 0600)) { fail(tr("Couldn’t write the VPN’s settings.")); return; }
    if (!l2tp) {
        tools::run(QStringLiteral("/usr/sbin/ip"), {QStringLiteral("link"), QStringLiteral("delete"), tunnel::kIface}, {}, 3000);
        const tools::Ran link = tools::run(QStringLiteral("/usr/sbin/ip"), {QStringLiteral("link"), QStringLiteral("add"), tunnel::kIface, QStringLiteral("type"), QStringLiteral("xfrm"),
                                                                             QStringLiteral("dev"), QStringLiteral("lo"), QStringLiteral("if_id"), QString::number(kIfId)}, {}, 5000);
        if (!link.ok) { fail(tr("Couldn’t make the tunnel.")); return; }
    }
    m_ipsec = {};
    m_swanctl.disconnect(this);
    m_swanctl.setProcessChannelMode(QProcess::MergedChannels);
    m_ikeWords.clear();
    connect(&m_swanctl, &QProcess::finished, this, [this, l2tp, file, auth](int code) {
        QFile::remove(QFileInfo(file).path() + QStringLiteral("/private/own.pem"));
        QFile::remove(file);   // strongSwan has read them; the password isn't left on a disk of any kind
        if (m_stopping) return;
        const QByteArray own = m_swanctl.readAll(), out = m_ikeWords + own;
        for (const QByteArray &l : own.split('\n')) if (l.contains("failed") || l.contains("rror")) std::fprintf(stderr, "%s\n", l.trimmed().constData());
        if (code == 0 && out.contains("initiate completed successfully")) { if (l2tp) { if (m_password.isEmpty()) askPassword({}); else startL2tp(); } return; }
        if (out.contains("NO_PROPOSAL_CHOSEN") && !m_old && !l2tp) { m_old = true; initiate(); return; }
        // The server's own certificate first: nothing of the person's was wrong, or even sent
        if (out.contains("no trusted") || out.contains("constraint check failed") || out.contains("no issuer certificate")) {
            fail(tr("The server’s certificate isn’t one this computer trusts, or isn’t for %1.").arg(c("server")));
            return;
        }
        if (auth == QLatin1String("eap") && (out.contains("EAP_FAILURE") || out.contains("AUTHENTICATION_FAILED") || out.contains("AUTH_FAILED"))) {
            m_password.clear();
            askPassword(tr("That wasn’t accepted. Try again."));
            return;
        }
        if (out.contains("AUTHENTICATION_FAILED") || out.contains("AUTH_FAILED") || out.contains("INVALID_HASH") || out.contains("INVALID_ID"))
            fail(auth == QLatin1String("psk") ? tr("The server didn’t accept the shared key.") : tr("The server didn’t accept this computer’s certificate."));
        else if (out.contains("NO_PROPOSAL_CHOSEN")) fail(tr("The server and Zirah have no kind of protection in common."));
        else if (l2tp && out.contains("of request message ID 0, seq 3")) fail(tr("The server didn’t accept the shared key."));   // (or says nothing at all)
        else if (out.contains("giving up") || out.contains("not responding") || out.contains("timeout")) again(tr("The VPN’s server isn’t answering."), 10000);
        else fail(tr("strongSwan couldn’t connect. The system log has its words."));
    });
    m_swanctl.start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), QStringLiteral("/usr/sbin/swanctl --load-all --noprompt --file \"$1\" --uri \"$2\" && exec /usr/sbin/swanctl --initiate --child vpn --timeout 45 --uri \"$2\""),
                                                QStringLiteral("sh"), file, uri});
}

void Runner::hook(const QJsonObject &o)
{
    const QJsonObject env = o.value(QLatin1String("env")).toObject();
    const auto e = [&env](const QString &k) { return env.value(k).toString(); };
    const QString verb = e(QStringLiteral("PLUTO_VERB"));
    if (verb.startsWith(QLatin1String("up-"))) {
        // One word for each net; they come at once, so a moment's wait gathers them
        for (int i = 1; i < 8; ++i) {
            for (const char *fam : {"4", "6"}) {
                const QString a = e(QStringLiteral("PLUTO_MY_SOURCEIP%1_%2").arg(QLatin1String(fam)).arg(i));
                if (!a.isEmpty()) { const QString n = tunnel::cidr(a, {}); if (!m_ipsec.addresses.contains(n)) m_ipsec.addresses << n; }
                const QString d = e(QStringLiteral("PLUTO_DNS%1_%2").arg(QLatin1String(fam)).arg(i));
                if (!d.isEmpty() && !m_ipsec.dns.contains(d)) m_ipsec.dns << d;
            }
        }
        const QString net = e(QStringLiteral("PLUTO_PEER_CLIENT"));
        if (tunnel::isNet(net) && !m_ipsec.includes.contains(net)) m_ipsec.includes << net;
        m_ipsec.mtu = 1400;
        m_gather.start();
    } else if (verb.startsWith(QLatin1String("down-"))) {
        // strongSwan starts it again by itself (dpd_action, close_action)
        if (m_up) { m_up = false; m_ipsec = {}; state("RECONNECTING"); }
    } else if (o.value(QLatin1String("ppp")).toBool()) {
        // pppd's ip-up: interface, tty, speed, this computer's address, the server's
        tunnel::Settings s;
        const QString own = o.value(QLatin1String("own")).toString();
        if (!tunnel::isNet(own)) return;
        s.addresses << own + QStringLiteral("/32");
        for (const char *k : {"DNS1", "DNS2"}) { const QString d = e(QLatin1String(k)); if (tunnel::isNet(d) && !s.dns.contains(d)) s.dns << d; }
        s.mtu = 1400;
        for (const QString &n : c("routes").split(u' ', Qt::SkipEmptyParts)) s.includes << n;
        up(s);
    }
}

// ---- PPP: L2TP and SSTP ----------------------------------------------------------------

QByteArray Runner::pppOptions(bool sstp) const
{
    QByteArray o = "ifname " + tunnel::kIface.toLatin1() + "\nnoauth\nnodetach\nnodefaultroute\nusepeerdns\nnoipdefault\nipcp-accept-local\nipcp-accept-remote\nmtu 1400\nmru 1400\n"
                   "lcp-echo-interval 20\nlcp-echo-failure 4\nrefuse-mschap\nnobsdcomp\nnodeflate\nnovj\nhide-password\nip-up-script " + kHook.toLatin1() + "\nip-down-script " + kHook.toLatin1()
                   + "\nipparam " + m_dir.toUtf8() + "/hook\nuser " + quoted(m_user) + "\npassword " + quoted(m_password) + "\n";
    if (sstp) {
        const QString host = c("server");
        const int port = m_cfg.value(QLatin1String("port")).toInt(443);
        const QByteArray ip = c("ip").toLatin1();
        // (by its address: the name was looked up before the kill switch; --host
        // is the name its certificate has to be for)
        o += "plugin sstp-pppd-plugin.so\nsstp-sock /run/sstpc/sstpc-" + m_id.toLatin1() + "\nrefuse-eap\npty \"/usr/sbin/sstpc --log-level 1 --log-stderr --tls-ext --host " + host.toLatin1() + " "
             + (QFile::exists(kKeys + u'/' + m_id + QStringLiteral(".ca")) ? "--ca-cert " + (kKeys + u'/' + m_id + QStringLiteral(".ca")).toUtf8() : QByteArray("--ca-path /etc/ssl/certs"))
             + " --ipparam " + m_id.toLatin1() + " --nolaunchpppd " + (ip.contains(':') ? '[' + ip + ']' : ip) + (port == 443 ? QByteArray() : ':' + QByteArray::number(port)) + "\"\n";
    }
    return o;
}

bool Runner::startPpp(QProcess *p, const QString &program, const QStringList &args)
{
    m_pppWords.clear();
    p->disconnect(this);
    p->setProcessChannelMode(QProcess::MergedChannels);
    connect(p, &QProcess::readyRead, this, [this, p] {
        const QByteArray b = p->readAll();
        std::fwrite(b.constData(), 1, b.size(), stderr);
        m_pppWords = (m_pppWords + b).right(8192);
        // xl2tpd runs pppd itself, keeps its words and goes on when the server
        // says no; it only says how pppd ended (19: the sign-in was refused)
        const bool ended = m_pppWords.contains("pppd exited for call");
        if ((m_pppWords.contains("uthentication failed") || (ended && m_pppWords.contains("with code 19"))) && !m_needsPassword && !m_stopping) {
            m_pppWords.clear();
            m_password.clear();
            p->disconnect(this);
            p->terminate();
            p->waitForFinished(2000);
            askPassword(tr("That wasn’t accepted. Try again."));
        } else if (c("kind") == QLatin1String("l2tp") && (ended || m_pppWords.contains("Connection terminated") || m_pppWords.contains("Maximum retries exceeded"))) {
            m_pppWords.clear();
            again(m_up ? QString() : tr("The VPN’s server isn’t answering."), m_up ? 2000 : 10000);
        }
    });
    connect(p, &QProcess::finished, this, [this] {
        if (m_stopping || m_needsPassword) return;
        const bool cert = m_pppWords.contains("certificate") || m_pppWords.contains("erif");
        if (!m_up && cert) fail(tr("The server’s certificate isn’t one this computer trusts, or isn’t for %1.").arg(c("server")));
        else again(m_up ? QString() : tr("The VPN’s server isn’t answering."), m_up ? 2000 : 10000);
    });
    p->start(program, args);
    return p->waitForStarted(5000);
}

void Runner::startL2tp()
{
    listenForHook();
    if (m_hook < 0) return;
    const QByteArray ip = c("ip").toLatin1();
    const QByteArray fam = ip.contains(':') ? "ip6" : "ip";
    // L2TP only ever leaves inside IPsec: without it, it's stopped here
    if (!markTunnel("    " + fam + " daddr " + ip + " udp dport 1701 rt ipsec missing drop\n    " + fam + " daddr " + ip + " udp dport 1701 meta mark set " + QByteArray::number(tunnel::kMark) + "\n")) {
        fail(tr("Couldn’t start the VPN."));
        return;
    }
    const QString conf = m_dir + QStringLiteral("/xl2tpd.conf"), opts = m_dir + QStringLiteral("/ppp.options");
    tools::writeFile(opts, pppOptions(false), 0600);
    tools::writeFile(conf, "[global]\nport = 1701\naccess control = no\n\n[lac vpn]\nlns = " + ip + "\nautodial = yes\nredial = no\nlength bit = yes\nppp debug = no\npppoptfile = " + opts.toUtf8() + "\n", 0600);
    if (!startPpp(&m_ppp, QStringLiteral("/usr/sbin/xl2tpd"), {QStringLiteral("-D"), QStringLiteral("-c"), conf, QStringLiteral("-p"), m_dir + QStringLiteral("/xl2tpd.pid"),
                                                                QStringLiteral("-C"), m_dir + QStringLiteral("/xl2tpd.control"), QStringLiteral("-s"), m_dir + QStringLiteral("/xl2tpd.secrets")}))
        fail(tr("Couldn’t start the VPN."));
}

void Runner::startSstp()
{
    watchUplink();
    freshAddress();
    listenForHook();
    if (m_hook < 0) return;
    if (m_password.isEmpty()) { askPassword({}); return; }
    static const QRegularExpression host(QStringLiteral("^[A-Za-z0-9.:-]{1,253}$"));
    if (!host.match(c("server")).hasMatch()) { fail(tr("That isn’t a server name or address.")); return; }
    const QByteArray ip = c("ip").toLatin1();
    const QByteArray fam = ip.contains(':') ? "ip6" : "ip";
    const QByteArray port = QByteArray::number(m_cfg.value(QLatin1String("port")).toInt(443));
    if (!markTunnel("    " + fam + " daddr " + ip + " tcp dport " + port + " socket cgroupv2 level 2 \"system.slice/zirah-vpn-run@" + m_id.toLatin1() + ".service\" meta mark set " + QByteArray::number(tunnel::kMark) + "\n")) {
        fail(tr("Couldn’t start the VPN."));
        return;
    }
    const QString opts = m_dir + QStringLiteral("/ppp.options");
    tools::writeFile(opts, pppOptions(true), 0600);
    if (!startPpp(&m_ppp, QStringLiteral("/usr/sbin/pppd"), {QStringLiteral("file"), opts})) fail(tr("Couldn’t start the VPN."));
}

// ---- zirah-vpn-hook ---------------------------------------------------------------------

int runHook(int argc, char **argv)
{
    // strongSwan: "zirah-vpn-hook SOCKET", its words in PLUTO_*.
    // pppd: "zirah-vpn-hook IFACE TTY SPEED OWN PEER SOCKET", its words in DNS1, DNS2.
    const bool ppp = argc >= 7;
    const char *to = ppp ? argv[6] : argc >= 2 ? argv[1] : nullptr;
    // (0.9.9: the length comes from the words themselves. The rename left it
    // at 16, the length of "/run/ferrix-vpn/", so every VPN's words were
    // dropped and IKEv2, L2TP and SSTP never got past "connecting")
    static constexpr char kRunDir[] = "/run/zirah-vpn/";
    if (!to || std::strncmp(to, kRunDir, sizeof kRunDir - 1) != 0) return 0;
    QJsonObject env;
    for (char **e = environ; *e; ++e) {
        const QByteArray v(*e);
        if (v.startsWith("CONNECT_TIME=")) return 0;   // pppd's ip-down: the runner sees pppd end
        if (v.startsWith("PLUTO_") || v.startsWith("DNS")) env.insert(QString::fromLatin1(v.left(v.indexOf('='))), QString::fromUtf8(v.mid(v.indexOf('=') + 1)));
    }
    QJsonObject o{{"env", env}};
    if (ppp) { o.insert(QStringLiteral("ppp"), true); o.insert(QStringLiteral("own"), QString::fromLatin1(argv[4])); }
    const QByteArray data = QJsonDocument(o).toJson(QJsonDocument::Compact);
    const int s = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    qstrncpy(a.sun_path, to, sizeof a.sun_path);
    if (s >= 0) { ::sendto(s, data.constData(), data.size(), MSG_NOSIGNAL, reinterpret_cast<sockaddr *>(&a), sizeof a); ::close(s); }
    return 0;
}
