// SPDX-License-Identifier: GPL-3.0-or-later
#include "tunnel.h"

#include "../tools.h"

#include <QCoreApplication>
#include <QHostAddress>
#include <QRegularExpression>

#include <fcntl.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <sys/ioctl.h>

namespace tunnel {

namespace {
const QString kIp = QStringLiteral("/usr/sbin/ip");
const QString kResolvectl = QStringLiteral("/usr/bin/resolvectl");
const QString kTableText = QString::number(kTable);
const QString kMarkText = QString::number(kMark);

bool ip(const QStringList &args, QByteArray *err = nullptr)
{
    const tools::Ran r = tools::run(kIp, args, {}, 5000);
    if (!r.ok && err) *err = r.err.trimmed();
    return r.ok;
}
bool six(const QString &net) { return net.contains(u':'); }
QString tr(const char *s) { return QCoreApplication::translate("Vpns", s); }
}   // namespace

bool Settings::all() const
{
    if (includes.isEmpty()) return true;
    for (const QString &n : includes)
        if (n == QLatin1String("0.0.0.0/0") || n == QLatin1String("::/0")) return true;
    return false;
}

bool isNet(const QString &s)
{
    const QString host = s.section(u'/', 0, 0);
    const QHostAddress a(host);
    if (a.isNull() || host.contains(u'%')) return false;
    if (!s.contains(u'/')) return true;
    bool ok = false;
    const int bits = s.section(u'/', 1).toInt(&ok);
    return ok && bits >= 0 && bits <= (a.protocol() == QAbstractSocket::IPv6Protocol ? 128 : 32);
}

QString cidr(const QString &address, const QString &mask)
{
    if (address.contains(u'/')) {
        // a/255.255.0.0, or a/16 already
        const QString m = address.section(u'/', 1);
        return m.contains(u'.') ? cidr(address.section(u'/', 0, 0), m) : address;
    }
    if (mask.isEmpty()) return address + (six(address) ? QStringLiteral("/128") : QStringLiteral("/32"));
    const int bits = mask.contains(u'.') ? QHostAddress::parseSubnet(address + u'/' + mask).second : mask.toInt();
    return address + u'/' + QString::number(bits < 0 ? 32 : bits);
}

bool isDomain(const QString &s)
{
    static const QRegularExpression ok(QStringLiteral("^(?=.{1,253}$)[A-Za-z0-9_]([A-Za-z0-9_-]*[A-Za-z0-9_])?(\\.[A-Za-z0-9_]([A-Za-z0-9_-]*[A-Za-z0-9_])?)*$"));
    return ok.match(s).hasMatch();
}

int openTun()
{
    ip({QStringLiteral("link"), QStringLiteral("delete"), kIface});
    const int fd = ::open("/dev/net/tun", O_RDWR | O_CLOEXEC);
    if (fd < 0) return -1;
    ifreq ifr{};
    ifr.ifr_flags = IFF_TUN | IFF_NO_PI;
    qstrncpy(ifr.ifr_name, kIface.toLatin1().constData(), IFNAMSIZ);
    if (::ioctl(fd, TUNSETIFF, &ifr) < 0) { ::close(fd); return -1; }
    return fd;
}

QString apply(const Settings &s, bool names)
{
    QByteArray err;
    const QString mtu = QString::number(s.mtu >= 576 && s.mtu <= 9000 ? s.mtu : 1400);
    if (!ip({QStringLiteral("link"), QStringLiteral("set"), kIface, QStringLiteral("mtu"), mtu, QStringLiteral("up")}, &err))
        return tr("Couldn’t start the tunnel: %1").arg(QString::fromUtf8(err));
    bool v4 = false, v6 = false;
    for (const QString &a : s.addresses) {
        if (!isNet(a)) continue;
        // (PPP has given its interface the address already)
        const bool is6 = six(a);
        ip({is6 ? QStringLiteral("-6") : QStringLiteral("-4"), QStringLiteral("address"), QStringLiteral("replace"), a, QStringLiteral("dev"), kIface});
        (is6 ? v6 : v4) = true;
    }
    if (!v4 && !v6) return tr("The VPN’s server gave this computer no address.");
    const bool all = s.all();
    for (const bool is6 : {false, true}) {
        const QString fam = is6 ? QStringLiteral("-6") : QStringLiteral("-4");
        const auto route = [&](const QStringList &args) {
            ip(QStringList{fam, QStringLiteral("route"), QStringLiteral("replace")} + args + QStringList{QStringLiteral("table"), kTableText});
        };
        ip({fam, QStringLiteral("route"), QStringLiteral("flush"), QStringLiteral("table"), kTableText});
        const bool have = is6 ? v6 : v4;
        if (all) {
            // A server that gives no IPv6: those addresses end here at once,
            // so apps use IPv4 through the tunnel instead of going around it
            if (have) route({QStringLiteral("default"), QStringLiteral("dev"), kIface});
            else route({QStringLiteral("unreachable"), QStringLiteral("default")});
        }
        if (have) {
            for (const QString &n : s.includes)
                if (isNet(n) && six(n) == is6 && !n.endsWith(QLatin1String("/0"))) route({n, QStringLiteral("dev"), kIface});
            // The names servers are inside the tunnel even when their net isn't named
            for (const QString &n : s.dns)
                if (isNet(n) && six(n) == is6 && !all) route({n, QStringLiteral("dev"), kIface});
        }
        // What the server wants outside the tunnel: back to the ordinary table
        for (const QString &n : s.excludes)
            if (isNet(n) && six(n) == is6 && !n.endsWith(QLatin1String("/0"))) route({QStringLiteral("throw"), n});
        // The same two rules as a WireGuard VPN's: the local network first, then
        // the tunnel for everything that isn't the tunnel's own
        while (ip({fam, QStringLiteral("rule"), QStringLiteral("delete"), QStringLiteral("priority"), QStringLiteral("31999")})) { }
        while (ip({fam, QStringLiteral("rule"), QStringLiteral("delete"), QStringLiteral("priority"), QStringLiteral("32000")})) { }
        if (!ip({fam, QStringLiteral("rule"), QStringLiteral("add"), QStringLiteral("not"), QStringLiteral("fwmark"), kMarkText, QStringLiteral("table"), kTableText,
                 QStringLiteral("priority"), QStringLiteral("32000")}, &err) && !is6)
            return tr("Couldn’t send traffic through the tunnel: %1").arg(QString::fromUtf8(err));
        ip({fam, QStringLiteral("rule"), QStringLiteral("add"), QStringLiteral("table"), QStringLiteral("main"), QStringLiteral("suppress_prefixlength"), QStringLiteral("0"),
            QStringLiteral("priority"), QStringLiteral("31999")});
    }
    // Names through the tunnel: every one when it carries everything, only
    // its own domains when it carries some (as ferrix-vpn-names does)
    QStringList dns, domains, split;
    for (const QString &d : s.dns) if (isNet(d) && !d.contains(u'/')) dns << d;
    for (const QString &d : s.domains) if (isDomain(d)) domains << d;
    for (const QString &d : s.splitDomains) if (isDomain(d)) split << u'~' + d;
    if (names && !dns.isEmpty()) {
        tools::run(kResolvectl, QStringList{QStringLiteral("dns"), kIface} + dns, {}, 5000);
        if (all) {
            tools::run(kResolvectl, QStringList{QStringLiteral("domain"), kIface, QStringLiteral("~.")} + domains, {}, 5000);
            tools::run(kResolvectl, {QStringLiteral("default-route"), kIface, QStringLiteral("true")}, {}, 5000);
        } else {
            if (!split.isEmpty() || !domains.isEmpty())
                tools::run(kResolvectl, QStringList{QStringLiteral("domain"), kIface} + domains + split, {}, 5000);
            // A server that doesn't say which names are its own (IKEv2's usually don't):
            // its names servers are asked beside the network's, and the first to know answers
            tools::run(kResolvectl, {QStringLiteral("default-route"), kIface, split.isEmpty() && domains.isEmpty() ? QStringLiteral("true") : QStringLiteral("false")}, {}, 5000);
        }
    }
    return {};
}

void undo()
{
    for (const QString &fam : {QStringLiteral("-4"), QStringLiteral("-6")}) {
        for (const QString &prio : {QStringLiteral("31999"), QStringLiteral("32000")})
            for (int i = 0; i < 4 && ip({fam, QStringLiteral("rule"), QStringLiteral("delete"), QStringLiteral("priority"), prio}); ++i) { }
        ip({fam, QStringLiteral("route"), QStringLiteral("flush"), QStringLiteral("table"), kTableText});
    }
    tools::run(kResolvectl, {QStringLiteral("revert"), kIface}, {}, 5000);
    ip({QStringLiteral("link"), QStringLiteral("delete"), kIface});
}

}   // namespace tunnel
