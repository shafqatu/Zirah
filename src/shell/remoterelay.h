// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Zirah Remote through a relay a company runs itself (src/remote/CONTRACT.md
// "Through a relay"), the shell's part (remotedesktop.cpp): what the line is
// given, when it starts again, and what it says of its link. Only plain
// rules here, so tests/tst_remoterelay.cpp can check them.
//
//   - The security service keeps the setting and looks the relay's host up;
//     the line gets {name, addresses, key} in start (from RemoteDoor), and in
//     a relay message when the addresses change, or when it's used again on
//     this network ({} when it isn't: remote desktop on for trusted networks
//     only, on one that isn't). Kept sessions stay kept for those.
//   - Another relay set (another name or key), or none where there was one,
//     or one where there was none: the line starts again, behind the seal's
//     spec remote-line-relay (TCP to port 443 too) or remote-line.
//   - The line runs in a scope of its own (lineUnit), relay or not, held in
//     the kernel's firewall by it before it gets start (to the relay while
//     one is used, else to mDNS and itself).
//   - The line's relay messages ({state, why, via, address}) go to the
//     security service with the rest of the door's state (RemoteDoorState),
//     with the relay's name and key, so it knows which relay they're about.
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include <QVariantMap>

#include <algorithm>

namespace remoterelay {

inline bool isName(const QString &s)
{
    // (the security service's checks made it small letters, digits, dots,
    // hyphens, or an IPv6 address's colons)
    static const QRegularExpression re(QStringLiteral("^[a-z0-9.:-]{1,253}\\z"));
    return re.match(s).hasMatch();
}

inline bool isKey(const QString &s)
{
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{64}\\z"));
    return re.match(s).hasMatch();
}

// "ip:port" or "[ip6]:port", as the security service writes them
// (\z, not $: $ would let a newline at the end through)
inline bool isAddress(const QString &s)
{
    static const QRegularExpression re(QStringLiteral("^(\\[[0-9a-f:.]{2,45}\\]|[0-9]{1,3}(\\.[0-9]{1,3}){3}):[0-9]{1,5}\\z"));
    if (!re.match(s).hasMatch()) return false;
    const int port = s.mid(s.lastIndexOf(u':') + 1).toInt();
    return port >= 1 && port <= 65535;
}

// {name, addresses, key} as the line takes it, from RemoteDoor's relay or
// the status's ({host, key, addresses}); {} for none, or for anything that
// isn't one. At most 16 addresses (the line takes no more), each once
inline QJsonObject make(const QString &name, const QString &key, const QJsonArray &addresses)
{
    if (!isName(name) || !isKey(key)) return {};
    QJsonArray out;
    for (const QJsonValue &a : addresses) {
        const QString s = a.toString();
        if (!isAddress(s) || out.contains(s)) continue;
        out.append(s);
        if (out.size() >= 16) break;
    }
    return QJsonObject{{"name", name}, {"addresses", out}, {"key", key}};
}

inline QJsonObject fromDoor(const QJsonObject &door)
{
    const QJsonObject r = door.value(QLatin1String("relay")).toObject();
    return make(r.value(QLatin1String("name")).toString(), r.value(QLatin1String("key")).toString(), r.value(QLatin1String("addresses")).toArray());
}

// The relay the line goes through now: {} where it isn't used (remote
// desktop on for trusted networks only, on one that isn't; the security
// service's RemoteDoor gives none there too)
inline QJsonObject fromStatus(const QVariantMap &desktop)
{
    const QJsonObject r = QJsonObject::fromVariantMap(desktop.value(QStringLiteral("relay")).toMap());
    if (!r.value(QLatin1String("used")).toBool()) return {};
    return make(r.value(QLatin1String("host")).toString(), r.value(QLatin1String("key")).toString(), r.value(QLatin1String("addresses")).toArray());
}

// Which relay it is: its name and key ("" for none)
inline QString idOf(const QJsonObject &relay)
{
    return relay.isEmpty() ? QString() : relay.value(QLatin1String("name")).toString() + u' ' + relay.value(QLatin1String("key")).toString();
}

// Which relay is set, used on this network or not ("" for none): the line's
// walls are for it
inline QString setOf(const QVariantMap &desktop)
{
    const QVariantMap r = desktop.value(QStringLiteral("relay")).toMap();
    const QString host = r.value(QStringLiteral("host")).toString(), key = r.value(QStringLiteral("key")).toString();
    return isName(host) && isKey(key) ? host + u' ' + key : QString();
}

enum class Change { None, Tell, Again };

// What the line started for the relay WALLS (setOf), going through RUNNING,
// does when the security service says SET and NOW: starts again for another
// relay set, or none, or one; is told (a relay message) when it's used or
// not on this network, or at other addresses; the same addresses in another
// order are nothing
inline Change change(const QString &walls, const QJsonObject &running, const QString &set, const QJsonObject &now)
{
    if (walls != set) return Change::Again;
    if (idOf(running) != idOf(now)) return Change::Tell;
    const auto sorted = [](const QJsonObject &r) {
        QStringList out;
        for (const QJsonValue &a : r.value(QLatin1String("addresses")).toArray()) out << a.toString();
        out.sort();
        return out;
    };
    if (sorted(running) != sorted(now)) return Change::Tell;
    return Change::None;
}

// The seal's spec for the line: with a relay set it may connect to TCP 443 too
inline QString spec(const QString &walls)
{
    return walls.isEmpty() ? QStringLiteral("remote-line") : QStringLiteral("remote-line-relay");
}

// The line runs in a scope of its own, by which the security service holds
// it in the kernel's firewall (FenceRemoteLine, src/securityd/linerules.h)
// before it may start: systemd-run's words for it
// in the person's app.slice (systemd-run moves itself there, then starts the
// seal in its place, the same process). N: six digits
inline QString lineUnit(int n)
{
    return QStringLiteral("zirah-remote-line-%1").arg(n);
}
// Its scope's folder, as systemd makes it from scopeArgs (the person owns it:
// cgroup.kill there stops all of it, the line's children too)
inline QString scopeDir(uint uid, const QString &unit)
{
    return QStringLiteral("/sys/fs/cgroup/user.slice/user-%1.slice/user@%1.service/app.slice/%2.scope").arg(uid).arg(unit);
}
inline QStringList scopeArgs(const QString &unit, const QString &seal, const QString &spec)
{
    return {QStringLiteral("--user"), QStringLiteral("--scope"), QStringLiteral("--quiet"), QStringLiteral("--collect"),
            QStringLiteral("--slice=app.slice"), QStringLiteral("--unit=") + unit, QStringLiteral("--description=Zirah Remote"),
            QStringLiteral("--"), seal, spec, QStringLiteral("--")};
}

// The line's word on its link, kept to what's known: {state, why, via, address}
inline QJsonObject linkOf(const QJsonObject &said)
{
    static const QStringList states{QStringLiteral("linking"), QStringLiteral("linked"), QStringLiteral("refused"), QStringLiteral("unreachable")};
    static const QStringList whys{QStringLiteral("not-allowed"), QStringLiteral("key-changed"), QStringLiteral("other-version"), QStringLiteral("full")};
    const QString state = said.value(QLatin1String("state")).toString();
    if (!states.contains(state)) return {};
    const QString why = said.value(QLatin1String("why")).toString(), via = said.value(QLatin1String("via")).toString();
    const QString address = said.value(QLatin1String("address")).toString().toLower();
    return QJsonObject{{"state", state}, {"why", state == QLatin1String("refused") && whys.contains(why) ? why : QString()},
                       {"via", via == QLatin1String("udp") || via == QLatin1String("tcp") ? via : QString()},
                       {"address", isAddress(address) ? address : QString()}};
}

// For RemoteDoorState: the link, and which relay it's about; {} without either
inline QJsonObject forSecurity(const QJsonObject &link, const QJsonObject &relay)
{
    if (link.isEmpty() || relay.isEmpty()) return {};
    QJsonObject o = link;
    o.insert(QStringLiteral("name"), relay.value(QLatin1String("name")));
    o.insert(QStringLiteral("key"), relay.value(QLatin1String("key")));
    return o;
}

// How an app came in, for Security Center's line: hello's path
inline QString pathWords(const QString &path)
{
    if (path == QLatin1String("tcp")) return QStringLiteral(" over TCP 443");
    if (path == QLatin1String("relay")) return QStringLiteral(" through the relay");
    if (path == QLatin1String("relay-tcp")) return QStringLiteral(" through the relay, over TCP 443");
    return {};
}

}   // namespace remoterelay

// A line that stops by itself starts again, but not over and over
// (remotedesktop.cpp startLine): the 5th start in ten minutes is the last,
// and the door stays shut after it ("stopped"), still turned on, till Try
// again in Control Panel (no password: nothing else changes) or it's turned
// off and on. A line sent away for the security service, or started again for
// another relay, didn't stop by itself: it isn't counted
namespace linestops {

constexpr int kMost = 5;            // starts in kWindow
constexpr qint64 kWindow = 600;     // seconds

// Too many starts at now (those older than ten minutes let go)
inline bool tooOften(QList<qint64> &starts, qint64 now)
{
    starts.erase(std::remove_if(starts.begin(), starts.end(), [now](qint64 t) { return now - t > kWindow; }), starts.end());
    return starts.size() >= kMost;
}

// What Control Panel says of a door stopped so (RemoteDoorState's trouble):
// the last line's reason while it's one to mend, else stopped-often
// (service-away was the security service's, and it's back by then)
inline QString stoppedWhy(const QString &last)
{
    return last == QLatin1String("user-manager") || last == QLatin1String("firewall") || last == QLatin1String("firewall-library")
        ? last : QStringLiteral("stopped-often");
}

}   // namespace linestops
