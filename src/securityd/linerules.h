// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Zirah Remote's line (src/remote/line) in the app firewall: the rules the
// security service keeps for it in OpenSnitch's folder (Service::lineRules
// writes them when they change; tests/tst_remotesecond.cpp checks them).
//
// The line is what strangers reach first, so it may send out only what it
// must. Answers to apps that came to it aren't new connections, so the engine
// never sees them. New ones: mDNS (announcing itself while pairing is open),
// its mDNS library's wake-ups (a datagram from the line to a socket of the
// line's own on 127.0.0.1: only to the ports the service saw the line's own
// sockets at, never another program's), and with a relay (CONTRACT.md
// "Through a relay"), the relay's addresses as the service looked them up,
// at its UDP port and TCP 443 (the seal's spec remote-line-relay lets it
// connect over TCP to port 443 only), while remote desktop is on and used
// on the network it's on. Everything else is dropped (deny: a refusal,
// reject, would make the engine close the socket it came from, which is
// the line's door), before the allow Zirah's own programs get at Standard
// (100-); and this computer's loopback is never reached otherwise, before
// the rules that let every program talk to itself (001, 002). (Its other
// addresses: never among the relay's, as the service leaves this
// computer's own out each time it gives them, and the line has no other way
// to them.) A person who blocked Remote desktop in Network Monitor keeps
// that: then nothing is let through.
//
// The engine takes the first rule, by name, that matches and drops, or that
// matches and has precedence; else the last that matched. The relay's come
// before the blocklists' (000-zirah-list-*, which reject: a relay's name on
// one would close the line's door), as an administrator chose it, with its
// key, and the line goes there only.
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QRegularExpression>
#include <QStringList>

#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <linux/netfilter.h>
#include <linux/netfilter/nf_tables.h>
#include <linux/netfilter/nfnetlink.h>
#include <linux/netlink.h>
#include <sys/socket.h>

namespace linerules {

inline QJsonObject simple(const QString &operand, const QString &data)
{
    return QJsonObject{{"type", "simple"}, {"operand", operand}, {"sensitive", false}, {"data", data}, {"list", QJsonValue::Null}};
}

inline QJsonObject regexp(const QString &operand, const QString &data)
{
    return QJsonObject{{"type", "regexp"}, {"operand", operand}, {"sensitive", false}, {"data", data}, {"list", QJsonValue::Null}};
}

// An address as the engine writes it (Go's net.IP: RFC 5952, the longest
// run of two or more zero groups as "::", the first of equal ones)
inline QString engineAddress(const QHostAddress &a)
{
    if (a.protocol() != QAbstractSocket::IPv6Protocol) return a.toString();
    const Q_IPV6ADDR b = a.toIPv6Address();
    int run = -1, runLength = 0;
    for (int i = 0; i < 8;) {
        int j = i;
        while (j < 8 && b[2 * j] == 0 && b[2 * j + 1] == 0) ++j;
        if (j - i > runLength) {
            run = i;
            runLength = j - i;
        }
        i = j > i ? j : i + 1;
    }
    if (runLength < 2) run = -1;
    QString out;
    for (int i = 0; i < 8; ++i) {
        if (i == run) {
            out += i == 0 ? QStringLiteral("::") : QStringLiteral(":");
            i += runLength - 1;
            continue;
        }
        out += QString::number((b[2 * i] << 8) | b[2 * i + 1], 16);
        if (i < 7) out += u':';
    }
    return out;
}

// No relay is at A: this computer itself, nowhere, a group, or only the
// wire it's on; and RFC 6666's discard prefix, where the line keeps the
// relay's flows ([100::flow]:443)
inline bool noRelayAt(const QHostAddress &a)
{
    if (a.isNull() || a.isLoopback() || a.isMulticast() || a.isLinkLocal() || a.isBroadcast()) return true;
    if (a.protocol() == QAbstractSocket::IPv4Protocol) return (a.toIPv4Address() >> 24) == 0;
    const Q_IPV6ADDR b = a.toIPv6Address();
    bool zero = true;
    for (int i = 0; i < 16; ++i) zero = zero && b[i] == 0;
    if (zero) return true;
    static const quint8 discard[8] = {0x01, 0x00, 0, 0, 0, 0, 0, 0};
    return std::memcmp(b.c, discard, 8) == 0;
}

// Where an address a relay's name led to is (CONTRACT.md "Inside or
// outside, once"): "office", the office's own (RFC 1918's 10/8, 172.16/12
// and 192.168/16; 100.64/10, carrier-grade NAT's, as VPNs use; IPv6's
// unique local fc00::/7); "internet", a public one; "" where no relay is
// (noRelayAt, and what's kept back: 192.0.0/24, 198.18/15, 240/4, IPv6's
// old site-local fec0::/10, IPv4 written in IPv6 the old way, RFC 8215's
// NAT64 prefix for local use, 64:ff9b:1::/48, whose IPv4 inside can't be
// known: a local NAT64 can take it anywhere, 10.0.0.5 too). IPv4 in IPv6
// (::ffff:) is its IPv4 address; NAT64's own (64:ff9b::/96) is "internet"
// only for a public IPv4 address. (Not known here: which public addresses
// are the office's own, as its IPv6 prefix on the wire it's on. An
// administrator who set "on the internet" for such a relay's name is asked
// only what they said)
inline QString addressKind(const QHostAddress &in)
{
    bool v4 = false;
    const quint32 four = in.toIPv4Address(&v4);
    const QHostAddress a = v4 ? QHostAddress(four) : in;
    if (noRelayAt(a)) return {};
    if (v4) {
        const auto within = [four](quint32 net, int bits) { return (four >> (32 - bits)) == (net >> (32 - bits)); };
        if (within(0x0a000000, 8) || within(0xac100000, 12) || within(0xc0a80000, 16) || within(0x64400000, 10)) return QStringLiteral("office");
        if (within(0xc0000000, 24) || within(0xc6120000, 15) || within(0xf0000000, 4)) return {};
        return QStringLiteral("internet");
    }
    const Q_IPV6ADDR b = a.toIPv6Address();
    if ((b[0] & 0xfe) == 0xfc) return QStringLiteral("office");
    if (b[0] == 0xfe && (b[1] & 0xc0) == 0xc0) return {};
    static const quint8 compatible[12] = {0}, nat64[12] = {0x00, 0x64, 0xff, 0x9b, 0, 0, 0, 0, 0, 0, 0, 0};
    static const quint8 localNat64[6] = {0x00, 0x64, 0xff, 0x9b, 0x00, 0x01};
    if (std::memcmp(b.c, compatible, 12) == 0 || std::memcmp(b.c, localNat64, 6) == 0) return {};
    if (std::memcmp(b.c, nat64, 12) == 0) {
        const QString inside = addressKind(QHostAddress(quint32((b[12] << 24) | (b[13] << 16) | (b[14] << 8) | b[15])));
        return inside == QLatin1String("internet") ? inside : QString();
    }
    return QStringLiteral("internet");
}

// Which a relay's name is, by what it led to (a relay set before Zirah
// asked, or the default shown when a name is first set): the one kind all
// its answers are (those of neither left out); "" when none is either, or
// when they're of both kinds (bothKinds: one false answer mustn't decide)
inline QString whereOf(const QList<QHostAddress> &found)
{
    int office = 0, internet = 0;
    for (const QHostAddress &a : found) {
        const QString k = addressKind(a);
        office += k == QLatin1String("office");
        internet += k == QLatin1String("internet");
    }
    if (office && !internet) return QStringLiteral("office");
    if (internet && !office) return QStringLiteral("internet");
    return {};
}
inline bool bothKinds(const QList<QHostAddress> &found)
{
    bool office = false, internet = false;
    for (const QHostAddress &a : found) {
        const QString k = addressKind(a);
        office = office || k == QLatin1String("office");
        internet = internet || k == QLatin1String("internet");
    }
    return office && internet;
}

struct Want {
    QString program;      // the line's own file
    uint owner = 0;       // who turned remote desktop on (the line runs as them)
    bool may = false;     // owner known (>= 1000) and Remote desktop not blocked
    QStringList relayIps; // the relay's addresses now (empty: no relay, or it's off)
    int relayPort = 443;  // its UDP port
    QString relayHost;
    QList<quint16> selfPorts;   // the line's own UDP sockets on 127.0.0.1 (its mDNS library's)
};

// Each rule by its name, as written (without its times); an empty one: no such file
inline QList<QPair<QString, QJsonObject>> rules(const Want &w)
{
    const auto rule = [](const QString &name, const QString &action, bool precedence, const QJsonArray &ops, const QString &what) {
        const QJsonObject op = ops.size() == 1 ? ops.first().toObject()
                                               : QJsonObject{{"type", "list"}, {"operand", "list"}, {"sensitive", false},
                                                             {"data", QString::fromUtf8(QJsonDocument(ops).toJson(QJsonDocument::Compact))}, {"list", ops}};
        return QJsonObject{{"name", name}, {"description", what}, {"enabled", true}, {"precedence", precedence}, {"nolog", false},
                           {"action", action}, {"duration", "always"}, {"operator", op}};
    };
    const QJsonObject who = simple(QStringLiteral("process.path"), w.program);
    const QJsonObject user = simple(QStringLiteral("user.id"), QString::number(w.owner));
    const QJsonObject udp = regexp(QStringLiteral("protocol"), QStringLiteral("^udp6?$")), tcp = regexp(QStringLiteral("protocol"), QStringLiteral("^tcp6?$"));
    QList<QPair<QString, QJsonObject>> out;
    const auto add = [&out](const QString &name, const QJsonObject &r) { out.append({name, r}); };
    // (in the engine's order: by name)
    QStringList ips;
    if (w.may)
        for (const QString &ip : w.relayIps) ips << QRegularExpression::escape(engineAddress(QHostAddress(ip)));
    if (!ips.isEmpty()) {
        const QJsonObject to = regexp(QStringLiteral("dest.ip"), QStringLiteral("^(%1)$").arg(ips.join(u'|')));
        add(QStringLiteral("000-zirah-line-relay-tcp"),
            rule(QStringLiteral("000-zirah-line-relay-tcp"), QStringLiteral("allow"), true,
                 {who, user, tcp, to, simple(QStringLiteral("dest.port"), QStringLiteral("443"))},
                 QStringLiteral("Zirah Remote's line may reach its relay, %1, at the addresses found for it (TCP 443)").arg(w.relayHost)));
        add(QStringLiteral("000-zirah-line-relay-udp"),
            rule(QStringLiteral("000-zirah-line-relay-udp"), QStringLiteral("allow"), true,
                 {who, user, udp, to, simple(QStringLiteral("dest.port"), QString::number(w.relayPort))},
                 QStringLiteral("Zirah Remote's line may reach its relay, %1, at the addresses found for it (UDP)").arg(w.relayHost)));
    } else {
        add(QStringLiteral("000-zirah-line-relay-tcp"), {});
        add(QStringLiteral("000-zirah-line-relay-udp"), {});
    }
    QStringList self;
    for (const quint16 p : w.selfPorts) if (p > 0 && !self.contains(QString::number(p))) self << QString::number(p);
    add(QStringLiteral("000-zirah-line-self"),
        w.may && !self.isEmpty()
            ? rule(QStringLiteral("000-zirah-line-self"), QStringLiteral("allow"), true,
                   {who, user, udp, regexp(QStringLiteral("dest.ip"), QStringLiteral("^127\\.0\\.0\\.1$")),
                    regexp(QStringLiteral("dest.port"), QStringLiteral("^(%1)$").arg(self.join(u'|')))},
                   QStringLiteral("Zirah Remote's line may wake its own mDNS thread (UDP to its own sockets on 127.0.0.1)"))
            : QJsonObject());
    add(QStringLiteral("000-zirah-remote-line-loopback"),
        rule(QStringLiteral("000-zirah-remote-line-loopback"), QStringLiteral("deny"), true,
             {who, regexp(QStringLiteral("dest.ip"), QStringLiteral("^(127\\.[0-9.]+|::1|::ffff:127\\.[0-9.]+)$"))},
             QStringLiteral("Zirah Remote's line never reaches this computer itself (written by Zirah's security service)")));
    add(QStringLiteral("041-zirah-remote-line-mdns"),
        w.may ? rule(QStringLiteral("041-zirah-remote-line-mdns"), QStringLiteral("allow"), true,
                     {who, user, udp, regexp(QStringLiteral("dest.ip"), QStringLiteral("^(224\\.0\\.0\\.251|ff02::fb)$")),
                      simple(QStringLiteral("dest.port"), QStringLiteral("5353"))},
                     QStringLiteral("Zirah Remote's line may announce itself on the network it's on (mDNS)"))
              : QJsonObject());
    add(QStringLiteral("060-zirah-remote-line-others"),
        rule(QStringLiteral("060-zirah-remote-line-others"), QStringLiteral("deny"), false, {who},
             QStringLiteral("Zirah Remote's line: nothing new goes out but mDNS and its relay (000-zirah-line-relay, 041), as Zirah's security service writes them")));
    return out;
}

// ---- Zirah Remote's log to a company's log server (remotelog.h) ----------------
//
// Its sender, zirah-remote-logsend, may reach the log server's addresses as
// the service looked them up, at its TCP port, while "Send the log to" is
// set; nothing else, ever (it asks nobody: a refusal, as problem reports'
// sender has). Before the blocklists, as the relay's: an administrator chose
// it. The kernel holds it there too, by its unit (IPAddressDeny=any, and the
// service sets IPAddressAllow to the same addresses: logfence.h)
struct LogWant {
    QString program;      // the sender's own file
    QStringList ips;      // the log server's addresses now (none: it's off)
    int port = 0;
    QString host;
};
inline QList<QPair<QString, QJsonObject>> logRules(const LogWant &w)
{
    const auto rule = [](const QString &name, const QString &action, bool precedence, const QJsonArray &ops, const QString &what) {
        const QJsonObject op = ops.size() == 1 ? ops.first().toObject()
                                               : QJsonObject{{"type", "list"}, {"operand", "list"}, {"sensitive", false},
                                                             {"data", QString::fromUtf8(QJsonDocument(ops).toJson(QJsonDocument::Compact))}, {"list", ops}};
        return QJsonObject{{"name", name}, {"description", what}, {"enabled", true}, {"precedence", precedence}, {"nolog", false},
                           {"action", action}, {"duration", "always"}, {"operator", op}};
    };
    const QJsonObject who = simple(QStringLiteral("process.path"), w.program);
    QList<QPair<QString, QJsonObject>> out;
    QStringList ips;
    for (const QString &ip : w.ips) {
        const QHostAddress a(ip);
        if (!a.isNull()) ips << QRegularExpression::escape(engineAddress(a));
    }
    const QString to = QStringLiteral("000-zirah-audit-log-to");
    if (!ips.isEmpty() && w.port > 0 && w.port < 65536)
        out.append({to, rule(to, QStringLiteral("allow"), true,
                             {who, regexp(QStringLiteral("protocol"), QStringLiteral("^tcp6?$")),
                              regexp(QStringLiteral("dest.ip"), QStringLiteral("^(%1)$").arg(ips.join(u'|'))),
                              simple(QStringLiteral("dest.port"), QString::number(w.port))},
                             QStringLiteral("Zirah Remote's log may reach the log server %1 at the addresses found for it (TCP %2)").arg(w.host).arg(w.port))});
    else
        out.append({to, {}});
    const QString others = QStringLiteral("060-zirah-audit-log-others");
    out.append({others, rule(others, QStringLiteral("reject"), false, {who},
                             QStringLiteral("Zirah Remote's log: its sender reaches its log server only (000-zirah-audit-log-to), as Zirah's security service writes it"))});
    return out;
}

// ---- The same in the kernel's firewall ---------------------------------------
//
// The engine above lets everything through when it stops (OpenSnitch's queue
// has bypass), so the line is held in the kernel too, with a relay or
// without, in a table of this service's own: inet zirah_line, with its sets
// remote_line, remote_line4, remote_line6 and its chains output and
// remote_line_out. The table has the kernel's flags owner and persist: only
// this service's netlink socket may change it (netfilter.cpp), so loading
// nftables.conf again (flush ruleset), nft -f or nft by hand leave it as it
// is, and it stays when the service stops; the service takes it again when
// it starts. A drop there holds whatever inet zirah accepts. The shell starts the line in a scope of its own
// (systemd-run --user --scope, in the person's app.slice), the service puts
// that scope in remote_line (FenceRemoteLine) before the shell lets the line
// start, and new connections from it may go only where the other two sets
// say: the relay's addresses while one is used, mDNS and its own sockets.
// nft takes a cgroup's number when it's added (the path must be there then,
// and a scope made again is another number), so it's added each time the
// line starts, never at boot.

// The scope's level below the root (the output chain's socket cgroupv2 level 5)
constexpr int kScopeLevel = 5;

// The line's scope from its /proc/<pid>/cgroup (cgroup v2: one line,
// "0::/<path>"), for the person uid: the path below /sys/fs/cgroup, as nft
// takes it, or "" when it isn't the line's scope (yet: systemd-run moves
// itself there before it starts the seal)
inline QString scopeOf(const QByteArray &procCgroup, uint uid)
{
    const QByteArray l = procCgroup.endsWith('\n') ? procCgroup.chopped(1) : procCgroup;
    if (uid < 1000 || !l.startsWith("0::/") || l.contains('\n')) return {};
    const QString path = QString::fromUtf8(l.mid(4));
    const QString slice = QStringLiteral("user.slice/user-%1.slice/user@%1.service/app.slice/").arg(uid);
    static const QRegularExpression scope(QStringLiteral("^zirah-remote-line-[0-9]{6}\\.scope$"));
    if (!path.startsWith(slice) || !scope.match(path.mid(slice.size())).hasMatch()) return {};
    return path;
}

// Where new connections from it may go, as nft's elements ("address . udp . port"),
// IPv4 and IPv6: what the engine's rules above let through, no more
struct Fence {
    QStringList four, six;
    bool operator==(const Fence &o) const { return four == o.four && six == o.six; }
    bool operator!=(const Fence &o) const { return !(*this == o); }
};
inline Fence fence(const Want &w)
{
    Fence f;
    if (!w.may) return f;
    const auto add = [&f](QHostAddress a, const char *proto, int port) {
        if (port < 1 || port > 65535 || a.isNull() || !a.scopeId().isEmpty()) return;
        bool v4 = false;
        const quint32 four = a.toIPv4Address(&v4);
        if (v4) a = QHostAddress(four);
        QStringList &to = v4 ? f.four : f.six;
        const QString e = a.toString() + QStringLiteral(" . ") + QLatin1String(proto) + QStringLiteral(" . ") + QString::number(port);
        if (!to.contains(e)) to << e;
    };
    for (const QString &ip : w.relayIps) {
        add(QHostAddress(ip), "udp", w.relayPort);
        add(QHostAddress(ip), "tcp", 443);
    }
    for (const quint16 p : w.selfPorts) add(QHostAddress(QHostAddress::LocalHost), "udp", p);
    add(QHostAddress(QStringLiteral("224.0.0.251")), "udp", 5353);
    add(QHostAddress(QStringLiteral("ff02::fb")), "udp", 5353);
    return f;
}

// The scripts (nft's, through this service's own socket), each in one go:
// the sets emptied and filled again
inline QByteArray fenceScript(const Fence &f)
{
    QByteArray s = "flush set inet zirah_line remote_line4\nflush set inet zirah_line remote_line6\n";
    if (!f.four.isEmpty()) s += "add element inet zirah_line remote_line4 { " + f.four.join(QStringLiteral(", ")).toLatin1() + " }\n";
    if (!f.six.isEmpty()) s += "add element inet zirah_line remote_line6 { " + f.six.join(QStringLiteral(", ")).toLatin1() + " }\n";
    return s;
}
// A fence set's elements as nft -j lists them (nft -j list set inet
// zirah_line remote_line4), each as fence() writes it ("address . udp .
// port"), sorted; {} when it isn't such a listing
inline QStringList listedElements(const QByteArray &json)
{
    QStringList out;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).object().value(QLatin1String("nftables")).toArray()) {
        const QJsonObject set = v.toObject().value(QLatin1String("set")).toObject();
        for (const QJsonValue &e : set.value(QLatin1String("elem")).toArray()) {
            // (an element with more to it, a counter say, has its value inside)
            QJsonObject o = e.toObject();
            if (o.contains(QLatin1String("elem"))) o = o.value(QLatin1String("elem")).toObject().value(QLatin1String("val")).toObject();
            const QJsonArray c = o.value(QLatin1String("concat")).toArray();
            QHostAddress a(c.at(0).toString());
            bool v4 = false;
            const quint32 four = a.toIPv4Address(&v4);
            if (v4) a = QHostAddress(four);
            const QString proto = c.at(1).isString() ? c.at(1).toString() : QString::number(c.at(1).toInt());
            if (c.size() != 3 || a.isNull() || !c.at(2).isDouble()) out << QStringLiteral("?");
            else out << a.toString() + QStringLiteral(" . ") + proto + QStringLiteral(" . ") + QString::number(c.at(2).toInt());
        }
    }
    out.sort();
    return out;
}
// Whether the fence sets hold just what F says, as listed (FOUR, SIX:
// listedElements' input): nothing more, nothing less
inline bool fenceIs(const Fence &f, const QByteArray &four, const QByteArray &six)
{
    QStringList w4 = f.four, w6 = f.six;
    w4.sort();
    w6.sort();
    return listedElements(four) == w4 && listedElements(six) == w6;
}
// SCOPES: paths scopeOf gave (anything else is left out), added to
// remote_line. Never emptied first: a scope in it stays held, whatever else
// is added or isn't. (A gone scope's number matches nothing, and cgroup
// numbers aren't used again. nft can't name it to take it out, and loading
// the firewall again leaves this table as it is, so the service's looks
// take gone ones out: rescopedScript.) "" when there's nothing to add
inline QByteArray scopesScript(const QStringList &scopes)
{
    static const QRegularExpression plain(QStringLiteral("^[A-Za-z0-9@._/-]+$"));
    QByteArrayList quoted;
    for (const QString &s : scopes)
        if (plain.match(s).hasMatch() && !s.contains(QLatin1String("..")) && !quoted.contains('"' + s.toLatin1() + '"')) quoted << '"' + s.toLatin1() + '"';
    if (quoted.isEmpty()) return {};
    return "add element inet zirah_line remote_line { " + quoted.join(", ") + " }\n";
}

// remote_line as nft -j lists it (nft -j list set inet zirah_line
// remote_line): whether a scope in it is gone (nft can't name a gone
// cgroup, so it gives its number), with the ones still there, by path, in
// THERE. No: nothing gone, or a listing it can't read all of (then nothing
// is taken out)
inline bool goneListed(const QByteArray &json, QStringList *there)
{
    static const QRegularExpression number(QStringLiteral("^[0-9]+$"));
    QStringList paths;
    bool gone = false, set = false;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).object().value(QLatin1String("nftables")).toArray()) {
        const QJsonObject o = v.toObject().value(QLatin1String("set")).toObject();
        if (o.isEmpty()) continue;
        set = true;
        for (const QJsonValue &e : o.value(QLatin1String("elem")).toArray()) {
            if (e.isDouble() || (e.isString() && number.match(e.toString()).hasMatch())) gone = true;
            else if (e.isString() && !e.toString().isEmpty()) paths << e.toString();
            else return false;
        }
    }
    if (there) *there = paths;
    return set && gone;
}
// remote_line emptied and SCOPES put in again, in one go (nothing passes
// in between; nft takes none of it if one isn't there any more, so all stay)
inline QByteArray rescopedScript(const QStringList &scopes)
{
    return "flush set inet zirah_line remote_line\n" + scopesScript(scopes);
}

// The two chains that hold it, as nft lists them (nft list chain inet
// zirah_line NAME; tableScript makes them from these): the output chain's
// jump for the line's scope first, and remote_line_out whole. Looked at
// before a line is held and in the service's looks: nobody else can change
// them while the service runs, but the table has no owner while it's
// stopped. (Not nft -j: it leaves the jump's level out.)
inline const QStringList &outputChain()
{
    static const QStringList l{QStringLiteral("type filter hook output priority filter; policy accept;"),
                               QStringLiteral("socket cgroupv2 level %1 @remote_line jump remote_line_out").arg(kScopeLevel)};
    return l;
}
inline const QStringList &lineOutChain()
{
    static const QStringList l{QStringLiteral("ct direction reply accept"),
                               QStringLiteral("meta l4proto { tcp, udp } ip daddr . meta l4proto . th dport @remote_line4 accept"),
                               QStringLiteral("meta l4proto { tcp, udp } ip6 daddr . meta l4proto . th dport @remote_line6 accept"),
                               QStringLiteral("counter drop")};
    return l;
}
// A chain's rules from what nft lists (its counters' numbers left out, as
// they change), or from nftables.conf's text (its comments left out): the
// lines between "chain NAME {" and its "}"; {} when it isn't there
inline QStringList chainRules(const QString &text, const QString &name)
{
    static const QRegularExpression counts(QStringLiteral("\\bcounter packets [0-9]+ bytes [0-9]+\\b"));
    QStringList out;
    bool in = false;
    for (const QString &raw : text.split(u'\n')) {
        QString l = raw.trimmed();
        if (!in) {
            in = l == QStringLiteral("chain ") + name + QStringLiteral(" {");
            continue;
        }
        if (l == QLatin1String("}")) return out;
        if (l.startsWith(u'#') || l.isEmpty()) continue;
        l.replace(counts, QStringLiteral("counter"));
        out << l;
    }
    return {};
}
// Whether the line is held by them: "" yes, else what isn't as Zirah has it
inline QString chainsWhy(const QByteArray &output, const QByteArray &lineOut)
{
    if (chainRules(QString::fromUtf8(output), QStringLiteral("output")) != outputChain()) return QStringLiteral("the output chain's jump for it");
    if (chainRules(QString::fromUtf8(lineOut), QStringLiteral("remote_line_out")) != lineOutChain()) return QStringLiteral("the chain remote_line_out");
    return {};
}

// The line's table, this service's: taken (the owner flag: the kernel ties
// the table to the netlink socket that says it; one left without an owner,
// as when the service stopped, is taken again; one another program owns is
// refused), in front of each of the service's writes to it
inline QByteArray takeScript()
{
    return "add table inet zirah_line { flags owner, persist; }\n";
}
// Taken and made as Zirah has it, in one go: the sets there if they aren't
// (their elements kept: a running line's scope stays held through the
// service's restart), both chains' rules as outputChain and lineOutChain
// say, whatever was there. It fails (and changes nothing) when a set of
// that name is there with another type: then remadeScript
inline QByteArray tableScript()
{
    QByteArray s = takeScript()
                   + "add set inet zirah_line remote_line { type cgroupsv2; }\n"
                     "add set inet zirah_line remote_line4 { type ipv4_addr . inet_proto . inet_service; }\n"
                     "add set inet zirah_line remote_line6 { type ipv6_addr . inet_proto . inet_service; }\n"
                     "add chain inet zirah_line remote_line_out\n"
                     "add chain inet zirah_line output { " + outputChain().first().toLatin1() + " }\n"
                     "flush chain inet zirah_line output\n"
                     "flush chain inet zirah_line remote_line_out\n";
    for (const QString &r : lineOutChain()) s += "add rule inet zirah_line remote_line_out " + r.toLatin1() + '\n';
    for (const QString &r : outputChain().mid(1)) s += "add rule inet zirah_line output " + r.toLatin1() + '\n';
    return s;
}
// Made again from nothing, in one go (the one there deleted in the same
// go, so nothing passes in between), with the line's SCOPES and its FENCE
inline QByteArray remadeScript(const QStringList &scopes, const Fence &f)
{
    return takeScript() + "delete table inet zirah_line\n" + tableScript() + scopesScript(scopes) + fenceScript(f);
}

// What the kernel says of the firewall's changes (nfnetlink's nftables
// group; Service::watchFirewall): whether one is worth a look. Of inet
// zirah (its sets are filled again when it's loaded again): the table made
// or gone (a load), a chain or rule put in or taken out, a set gone. Of
// inet zirah_line (the line's: no other table can let the line out, as its
// drop holds whatever another table's chains accept; nobody else can change
// it while the service runs, so this is for the time it has no owner): the
// table gone, a chain or rule taken out, a set gone, and of the sets'
// elements, any taken out of remote_line. Its other writes to its sets
// aren't looked at, nor anything from the ports in OWN (this service's own
// sockets, ownNetfilterPorts: its own writes to the line's table, as when
// it makes it so again, would start another look, and so on)
inline bool worthALook(const char *data, int len, const QList<quint32> &own = {})
{
    // Whether a message's attributes say TABLE (type 1 in each kind the
    // nftables group sends: NFTA_TABLE_NAME, NFTA_CHAIN_TABLE, NFTA_RULE_TABLE,
    // NFTA_SET_TABLE, NFTA_SET_ELEM_LIST_TABLE) and, for SET, that set
    // (type 2: NFTA_SET_NAME, NFTA_SET_ELEM_LIST_SET)
    const auto says = [](const nlmsghdr *h, const char *table, const char *set) {
        const auto named = [](const nlattr *a, const char *want) {
            const int n = int(a->nla_len) - NLA_HDRLEN;
            const int w = int(std::strlen(want)) + 1;
            return n >= w && std::memcmp(reinterpret_cast<const char *>(a) + NLA_HDRLEN, want, size_t(w)) == 0;
        };
        const int head = int(NLMSG_LENGTH(NLMSG_ALIGN(sizeof(nfgenmsg))));
        if (int(h->nlmsg_len) < head) return false;
        if (reinterpret_cast<const nfgenmsg *>(NLMSG_DATA(h))->nfgen_family != NFPROTO_INET) return false;
        bool isTable = false, isSet = !set;
        int rest = int(h->nlmsg_len) - head;
        for (auto *a = reinterpret_cast<const nlattr *>(reinterpret_cast<const char *>(h) + head);
             rest >= NLA_HDRLEN && int(a->nla_len) >= NLA_HDRLEN && int(a->nla_len) <= rest;
             rest -= NLA_ALIGN(a->nla_len), a = reinterpret_cast<const nlattr *>(reinterpret_cast<const char *>(a) + NLA_ALIGN(a->nla_len))) {
            const int type = a->nla_type & NLA_TYPE_MASK;
            if (type == 1) isTable = named(a, table);
            else if (type == 2 && set) isSet = named(a, set);
        }
        return isTable && isSet;
    };
    int left = len;
    for (auto *h = reinterpret_cast<const nlmsghdr *>(data); NLMSG_OK(h, left); h = NLMSG_NEXT(h, left)) {
        if (NFNL_SUBSYS_ID(h->nlmsg_type) != NFNL_SUBSYS_NFTABLES) continue;
        // (the kernel's own changes say port 0)
        if (h->nlmsg_pid && own.contains(h->nlmsg_pid)) continue;
        switch (NFNL_MSG_TYPE(h->nlmsg_type)) {
        case NFT_MSG_NEWTABLE: case NFT_MSG_NEWCHAIN: case NFT_MSG_NEWRULE:
            if (says(h, "zirah", nullptr)) return true;
            break;
        case NFT_MSG_DELTABLE: case NFT_MSG_DELCHAIN: case NFT_MSG_DELRULE: case NFT_MSG_DELSET:
            if (says(h, "zirah", nullptr) || says(h, "zirah_line", nullptr)) return true;
            break;
        case NFT_MSG_DELSETELEM:
            if (says(h, "zirah_line", "remote_line")) return true;
            break;
        default:
            break;
        }
    }
    return false;
}

// Each of this process's netlink sockets, as FN(fd); false: no list of them
template <typename Fn>
inline bool eachNetlink(Fn fn)
{
    DIR *d = ::opendir("/proc/self/fd");
    if (!d) return false;
    const int listing = ::dirfd(d);
    while (const dirent *e = ::readdir(d)) {
        char *end = nullptr;
        const long fd = std::strtol(e->d_name, &end, 10);
        if (end == e->d_name || *end || fd < 0 || fd == listing) continue;
        int domain = 0;
        socklen_t n = sizeof domain;
        if (::getsockopt(int(fd), SOL_SOCKET, SO_DOMAIN, &domain, &n) == 0 && domain == AF_NETLINK) fn(int(fd));
    }
    ::closedir(d);
    return true;
}

// This process's netlink sockets kept to it, not given to the programs it
// starts (libnftables opens its own without SOCK_CLOEXEC, and one of them
// owns the line's table: a program started with it, tailscale up for up to
// 15 minutes, say, would hold the table after this service stops, so a new
// one couldn't take it). How many weren't so before (-1: no list of them)
inline int keepNetlinkHere()
{
    int marked = 0;
    const bool listed = eachNetlink([&marked](int fd) {
        const int flags = ::fcntl(fd, F_GETFD);
        if (flags >= 0 && !(flags & FD_CLOEXEC) && ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC) == 0) ++marked;
    });
    return listed ? marked : -1;
}

// The ports (nl_pid) of this process's netfilter sockets: the kernel's
// messages of a change to the firewall say the port it came from, so this
// service's own writes to the line's table are told from anyone else's
// (worthALook)
inline QList<quint32> ownNetfilterPorts()
{
    QList<quint32> out;
    eachNetlink([&out](int fd) {
        int protocol = -1;
        socklen_t n = sizeof protocol;
        sockaddr_nl a{};
        socklen_t an = sizeof a;
        if (::getsockopt(fd, SOL_SOCKET, SO_PROTOCOL, &protocol, &n) != 0 || protocol != NETLINK_NETFILTER) return;
        if (::getsockname(fd, reinterpret_cast<sockaddr *>(&a), &an) == 0 && a.nl_family == AF_NETLINK && a.nl_pid && !out.contains(a.nl_pid))
            out << a.nl_pid;
    });
    return out;
}

// Whether the line's table may be made so again now (at NOW, a steady
// clock's ms), LAST the time it last was (-1: never): at most once EVERY, so
// a look that never finds it as Zirah has it can't remake it over and over;
// a yes is kept as LAST
inline bool remakeDue(qint64 &last, qint64 now, qint64 every = 60000)
{
    if (last >= 0 && now - last < every) return false;
    last = now;
    return true;
}

}   // namespace linerules
