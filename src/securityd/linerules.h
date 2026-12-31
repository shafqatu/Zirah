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

}   // namespace linerules
