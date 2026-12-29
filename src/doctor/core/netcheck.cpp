// SPDX-License-Identifier: GPL-3.0-or-later
#include "netcheck.h"
#include "findings.h"
#include "wifisignal.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>

#include <algorithm>

namespace doctor::net
{
namespace
{
struct Words
{
    Q_DECLARE_TR_FUNCTIONS(DoctorNet)
};

QString firstLine(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.read(512)).section(u'\n', 0, 0).trimmed();
}

// 32 hex digits → "fe80::1": groups without leading zeros, the longest run of zero groups as "::"
QString ipv6(const QString &hex)
{
    if (hex.size() != 32) return {};
    QStringList g;
    for (int i = 0; i < 8; ++i) g << QString::number(hex.mid(i * 4, 4).toUInt(nullptr, 16), 16);
    int bestAt = -1, bestLen = 0;
    for (int i = 0; i < 8;) {
        if (g.at(i) != QLatin1String("0")) { ++i; continue; }
        int j = i;
        while (j < 8 && g.at(j) == QLatin1String("0")) ++j;
        if (j - i > bestLen && j - i > 1) { bestAt = i; bestLen = j - i; }
        i = j;
    }
    if (bestAt < 0) return g.join(u':');
    const QString head = QStringList(g.mid(0, bestAt)).join(u':'), tail = QStringList(g.mid(bestAt + bestLen)).join(u':');
    return head + QStringLiteral("::") + tail;
}

// Tunnels, bridges, and the cards of containers and virtual machines: not this computer's link
bool virtualName(const QString &n)
{
    for (const char *p : {"lo", "wg", "tun", "tap", "tailscale", "veth", "docker", "podman", "br-", "virbr", "vnet", "zt", "ppp", "dummy", "sit", "ip6tnl", "gre"})
        if (n.startsWith(QLatin1String(p))) return true;
    return false;
}

QString ms(int n) { return Words::tr("%1 ms").arg(n); }
}

// ---- reading ----------------------------------------------------------------------------

QString hexIp(const QString &hex)
{
    bool ok = false;
    const quint32 v = hex.toUInt(&ok, 16);
    if (!ok || hex.size() != 8) return {};
    // Little-endian: the first octet is the lowest byte
    return QStringLiteral("%1.%2.%3.%4").arg(v & 0xff).arg((v >> 8) & 0xff).arg((v >> 16) & 0xff).arg((v >> 24) & 0xff);
}

Route defaultRoute(const QString &routeText)
{
    Route best;
    for (const QString &line : routeText.split(u'\n')) {
        const QStringList f = line.simplified().split(u' ');
        // Iface Destination Gateway Flags RefCnt Use Metric Mask …
        if (f.size() < 8 || f.at(1) != QLatin1String("00000000") || f.at(7) != QLatin1String("00000000")) continue;
        const uint flags = f.at(3).toUInt(nullptr, 16);
        if (!(flags & 0x1)) continue;   // RTF_UP
        const int metric = f.at(6).toInt();
        if (best.found && metric >= best.metric) continue;
        best.found = true;
        best.iface = f.at(0);
        best.metric = metric;
        best.gateway = (flags & 0x2) ? hexIp(f.at(2)) : QString();   // RTF_GATEWAY
    }
    return best;
}

Route defaultRoute6(const QString &routeText)
{
    Route best;
    for (const QString &line : routeText.split(u'\n')) {
        const QStringList f = line.simplified().split(u' ');
        // dest destlen src srclen nexthop metric refcnt use flags iface
        if (f.size() < 10 || f.at(0) != QString(32, u'0') || f.at(1) != QLatin1String("00")) continue;
        const uint flags = f.at(8).toUInt(nullptr, 16);
        if (!(flags & 0x1) || (flags & 0x200) || f.at(9) == QLatin1String("lo")) continue;   // up, not a "reject" route
        const int metric = int(f.at(5).toUInt(nullptr, 16));
        if (best.found && metric >= best.metric) continue;
        best.found = true;
        best.iface = f.at(9);
        best.metric = metric;
        best.gateway = (flags & 0x2) ? ipv6(f.at(4)) : QString();
    }
    return best;
}

QString macFor(const QString &arpText, const QString &ip)
{
    for (const QString &line : arpText.split(u'\n')) {
        const QStringList f = line.simplified().split(u' ');
        // IP address  HW type  Flags  HW address  Mask  Device
        if (f.size() < 6 || f.at(0) != ip) continue;
        const uint flags = f.at(2).toUInt(nullptr, 16);
        if ((flags & 0x2) && f.at(3) != QLatin1String("00:00:00:00:00:00")) return f.at(3);   // ATF_COM: complete
    }
    return {};
}

int wifiSignal(const QString &wirelessText, const QString &iface)
{
    for (const QString &line : wirelessText.split(u'\n')) {
        const QString t = line.trimmed();
        if (!t.startsWith(iface + u':')) continue;
        const QStringList f = t.mid(iface.size() + 1).simplified().split(u' ');
        // status link level noise …
        if (f.size() < 3) return 0;
        QString level = f.at(2);
        level.remove(u'.');
        const int dBm = level.toInt();
        return dBm < 0 && dBm > -120 ? dBm : 0;
    }
    return 0;
}

QString signalWords(int dBm)
{
    if (dBm == 0) return {};
    if (dBm >= -60) return Words::tr("strong");
    if (dBm >= -70) return Words::tr("good");
    if (dBm >= -80) return Words::tr("weak");
    return Words::tr("very weak");
}

Link readLink(const QString &root, const QString &routeIface, const QByteArray &networkJson)
{
    const QString net = root + QStringLiteral("/sys/class/net/");
    auto isWifi = [&net](const QString &n) { return QFileInfo::exists(net + n + QStringLiteral("/wireless")) || QFileInfo::exists(net + n + QStringLiteral("/phy80211")); };
    auto isUp = [&net](const QString &n) { return firstLine(net + n + QStringLiteral("/operstate")) == QLatin1String("up"); };
    auto isReal = [&net](const QString &n) { return !virtualName(n) && QFileInfo::exists(net + n + QStringLiteral("/device")); };

    QString pick;
    if (!routeIface.isEmpty() && QFileInfo::exists(net + routeIface) && !virtualName(routeIface)) pick = routeIface;
    const QStringList all = QDir(net).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System, QDir::Name);
    if (pick.isEmpty()) {
        QString firstReal;
        for (int pass = 0; pass < 2 && pick.isEmpty(); ++pass)
            for (const QString &n : all) {
                if (!isReal(n)) continue;
                if (firstReal.isEmpty() || (isWifi(n) && !isWifi(firstReal))) firstReal = n;
                if (isUp(n) && (pass == 1 || isWifi(n))) { pick = n; break; }
            }
        if (pick.isEmpty()) pick = firstReal;
    }
    Link l;
    if (pick.isEmpty()) return l;
    l.iface = pick;
    l.kind = isWifi(pick) ? QStringLiteral("wifi") : QStringLiteral("cable");
    l.up = isUp(pick);
    l.carrier = firstLine(net + pick + QStringLiteral("/carrier")) == QLatin1String("1");
    if (l.kind == QLatin1String("wifi")) {
        // From nl80211 (src/common/wifisignal.h); a made-up root's /proc/net/wireless in the tests
        if (root.isEmpty()) l.signal = zirah::wifi::signal(pick);
        else if (QFile w(root + QStringLiteral("/proc/net/wireless")); w.open(QIODevice::ReadOnly))
            l.signal = wifiSignal(QString::fromUtf8(w.read(16384)), pick);
    }
    const QJsonObject o = QJsonDocument::fromJson(networkJson).object();
    if (l.up) {
        l.name = o.value(QLatin1String("name")).toString().left(64);
        l.metered = o.value(QLatin1String("metered")).toBool();
    }
    return l;
}

// ---- the verdict ------------------------------------------------------------------------

Verdict judge(const Facts &f)
{
    Verdict v;
    const Link &l = f.link;
    const bool wifi = l.kind == QLatin1String("wifi");
    auto node = [&v](const QString &key, const QString &icon, const QString &name, const QString &note, const QString &tone) {
        v.nodes << Node{key, icon, name, note, tone};
    };
    auto stop = [&v](const QString &at, const QString &title, const QString &text, const QString &action = QString(), const QString &button = QString()) {
        if (!v.stuck.isEmpty()) return;
        v.stuck = at;
        v.tone = QStringLiteral("bad");
        v.title = title;
        v.text = text;
        v.action = action;
        v.button = button;
    };
    const QString openNet = Words::tr("Open Network");

    node(QStringLiteral("computer"), QStringLiteral("laptop"), Words::tr("This computer"), Words::tr("Ready"), QStringLiteral("ok"));

    // ---- Wi-Fi or the cable
    const QString linkName = l.kind == QLatin1String("none") ? Words::tr("Network") : wifi ? Words::tr("Wi-Fi") : Words::tr("Cable");
    const QString linkIcon = wifi || l.kind == QLatin1String("none") ? QStringLiteral("wifi") : QStringLiteral("plug");
    bool linkOk = false, weak = false;
    if (l.kind == QLatin1String("none")) {
        node(QStringLiteral("link"), linkIcon, linkName, Words::tr("None"), QStringLiteral("bad"));
        stop(QStringLiteral("link"), Words::tr("This computer has no network card that works"),
             Words::tr("Zirah finds neither Wi-Fi nor a socket for a cable. A USB network adapter would do."), QStringLiteral("cp:network"), openNet);
    } else if (wifi && !l.up) {
        node(QStringLiteral("link"), linkIcon, linkName, Words::tr("Not joined"), QStringLiteral("bad"));
        stop(QStringLiteral("link"), Words::tr("Wi-Fi isn’t connected to a network"),
             Words::tr("Pick a network in the top bar. If yours isn’t listed, the router may be off or too far away."), QStringLiteral("cp:network"), openNet);
    } else if (!wifi && !l.carrier) {
        node(QStringLiteral("link"), linkIcon, linkName, Words::tr("Not plugged in"), QStringLiteral("bad"));
        stop(QStringLiteral("link"), Words::tr("The cable isn’t connected at the other end"),
             Words::tr("Check that it’s plugged into the router at both ends, and that the router is on."));
    } else if (!l.up) {
        node(QStringLiteral("link"), linkIcon, linkName, Words::tr("Waiting"), QStringLiteral("bad"));
        stop(QStringLiteral("link"), Words::tr("The cable is in, but the network isn’t up"),
             Words::tr("The router hasn’t answered on the cable yet. Wait a moment, or plug it into another socket on the router."), QStringLiteral("cp:network"), openNet);
    } else {
        linkOk = true;
        weak = wifi && l.signal != 0 && l.signal < -75;
        QString note = wifi ? (l.name.isEmpty() ? signalWords(l.signal) : l.signal ? Words::tr("%1 · %2").arg(l.name, signalWords(l.signal)) : l.name)
                            : Words::tr("Connected");
        if (note.isEmpty()) note = Words::tr("Connected");
        node(QStringLiteral("link"), linkIcon, linkName, note, weak ? QStringLiteral("warn") : QStringLiteral("ok"));
    }
    if (l.kind != QLatin1String("none")) {
        QString line = (wifi ? Words::tr("Wi-Fi %1").arg(l.iface) : Words::tr("Cable %1").arg(l.iface));
        if (!l.name.isEmpty()) line += QStringLiteral(" · ") + l.name;
        if (l.signal) line += QStringLiteral(" · ") + Words::tr("%1 dBm").arg(QLocale().toString(l.signal));
        if (!l.up) line += QStringLiteral(" · ") + Words::tr("down");
        v.lines << line;
    }

    // ---- The router
    const bool vpnUsed = f.vpnBlocked || (f.vpnState != QLatin1String("off") && !f.vpnState.isEmpty());
    bool routerOk = false;
    if (!linkOk) {
        node(QStringLiteral("router"), QStringLiteral("router"), Words::tr("Router"), Words::tr("Not checked"), QStringLiteral("none"));
    } else if (f.gateway.isEmpty()) {
        node(QStringLiteral("router"), QStringLiteral("router"), Words::tr("Router"), Words::tr("No address"), QStringLiteral("bad"));
        stop(QStringLiteral("router"), Words::tr("The network didn’t give this computer an address"),
             Words::tr("It’s connected, but no router has handed out an address yet. Turning the router off for ten seconds and on again usually fixes it."));
        v.lines << Words::tr("Router: none (no default route)");
    } else if (f.router.state == 0 && f.gatewayMac.isEmpty()) {
        node(QStringLiteral("router"), QStringLiteral("router"), Words::tr("Router"), Words::tr("No answer"), QStringLiteral("bad"));
        stop(QStringLiteral("router"), Words::tr("The router doesn’t answer"),
             Words::tr("This computer is connected, but the router doesn’t answer. Turn it off for ten seconds and on again."));
    } else if (f.router.state == 1) {
        routerOk = true;
        node(QStringLiteral("router"), QStringLiteral("router"), Words::tr("Router"),
             f.router.ms >= 0 ? Words::tr("Answers in %1").arg(ms(f.router.ms)) : Words::tr("Answers", "it responds"), QStringLiteral("ok"));
    } else if (!f.gatewayMac.isEmpty()) {
        routerOk = true;
        node(QStringLiteral("router"), QStringLiteral("router"), Words::tr("Router"), Words::tr("It’s there"), QStringLiteral("ok"));
    } else {
        node(QStringLiteral("router"), QStringLiteral("router"), Words::tr("Router"), Words::tr("Not checked"), QStringLiteral("none"));
    }
    if (!f.gateway.isEmpty()) {
        const QString answered = f.router.state == 1 ? (f.router.ms >= 0 ? Words::tr("answered in %1").arg(ms(f.router.ms)) : Words::tr("answered"))
                               : f.router.state == 0 ? (f.gatewayMac.isEmpty() ? (f.router.why.isEmpty() ? Words::tr("no answer") : f.router.why) : Words::tr("its card answers (%1), it doesn’t").arg(f.gatewayMac))
                               : f.gatewayMac.isEmpty() ? Words::tr("not asked") : Words::tr("its card is %1").arg(f.gatewayMac);
        v.lines << Words::tr("Router %1 · %2").arg(f.gateway, answered);
    }

    // ---- The VPN, when one is in use: everything past the router goes through it
    bool vpnOk = true;
    if (vpnUsed) {
        const QString name = f.vpnName.isEmpty() ? Words::tr("VPN") : f.vpnName;
        if (!routerOk) {
            node(QStringLiteral("vpn"), QStringLiteral("vpn"), Words::tr("VPN"), Words::tr("Not checked"), QStringLiteral("none"));
        } else if (f.vpnBlocked && f.vpnState != QLatin1String("on")) {
            vpnOk = false;
            node(QStringLiteral("vpn"), QStringLiteral("vpn"), Words::tr("VPN"), Words::tr("Holding everything"), QStringLiteral("bad"));
            stop(QStringLiteral("vpn"), Words::tr("The VPN’s kill switch is holding everything back"),
                 Words::tr("The VPN isn’t connected, and its kill switch lets nothing through until it is. Connect it again, or turn the kill switch off."),
                 QStringLiteral("cp:network"), openNet);
        } else if (f.vpnState == QLatin1String("on")) {
            node(QStringLiteral("vpn"), QStringLiteral("vpn"), Words::tr("VPN"), name, QStringLiteral("ok"));
        } else {
            vpnOk = false;
            node(QStringLiteral("vpn"), QStringLiteral("vpn"), Words::tr("VPN"), Words::tr("Connecting…"), QStringLiteral("warn"));
        }
        v.lines << Words::tr("VPN %1 · %2").arg(name, f.vpnBlocked && f.vpnState != QLatin1String("on") ? Words::tr("kill switch holding") : f.vpnState)
                       + (f.vpnError.isEmpty() ? QString() : QStringLiteral(" (") + f.vpnError + u')');
    }

    // ---- The internet, by number
    bool internetOk = false;
    if (!routerOk || (vpnUsed && f.vpnBlocked && f.vpnState != QLatin1String("on"))) {
        node(QStringLiteral("internet"), QStringLiteral("globe"), Words::tr("Internet"), Words::tr("Not checked"), QStringLiteral("none"));
    } else if (f.internet.state == 0) {
        node(QStringLiteral("internet"), QStringLiteral("globe"), Words::tr("Internet"), Words::tr("No answer"), QStringLiteral("bad"));
        if (vpnUsed && !vpnOk)
            stop(QStringLiteral("vpn"), Words::tr("The VPN isn’t connected yet"),
                 f.vpnError.isEmpty() ? Words::tr("Everything goes through the VPN, and its server isn’t answering yet. Wait a moment, or turn the VPN off.") : f.vpnError,
                 QStringLiteral("cp:network"), openNet);
        else if (vpnUsed)
            stop(QStringLiteral("internet"), Words::tr("The VPN is on, but nothing comes back through it"),
                 Words::tr("The router answers, but the internet doesn’t, through the VPN. Its server may be down: turn the VPN off to see whether that’s it."),
                 QStringLiteral("cp:network"), openNet);
        else if (f.strict)
            stop(QStringLiteral("internet"), Words::tr("The router answers, but the internet doesn’t"),
                 Words::tr("The app firewall is at Strict, so it may have held Doctor’s own knock: if it asked about Zirah Doctor, allow it and check again. If not, the problem is past the router, usually on the internet provider’s side."),
                 QStringLiteral("cp:security"), Words::tr("Open Security Center"));
        else
            stop(QStringLiteral("internet"), Words::tr("The router answers, but the internet doesn’t"),
                 Words::tr("The problem is past the router, usually on the internet provider’s side. Restarting the router helps sometimes; if not, the provider knows whether something is down."));
    } else if (f.internet.state == 1) {
        internetOk = true;
        node(QStringLiteral("internet"), QStringLiteral("globe"), Words::tr("Internet"), Words::tr("Answers by number"), QStringLiteral("ok"));
    } else {
        node(QStringLiteral("internet"), QStringLiteral("globe"), Words::tr("Internet"), Words::tr("Not checked"), QStringLiteral("none"));
    }
    if (f.internet.state >= 0)
        v.lines << Words::tr("Internet %1 · %2").arg(f.internet.where, f.internet.state == 1 ? Words::tr("answered in %1").arg(ms(qMax(0, f.internet.ms)))
                                                                                            : f.internet.why.isEmpty() ? Words::tr("no answer") : f.internet.why);

    // ---- Names, and so websites
    if (!internetOk) {
        node(QStringLiteral("names"), QStringLiteral("names"), Words::tr("Names (DNS)"), Words::tr("Not checked"), QStringLiteral("none"));
        node(QStringLiteral("web"), QStringLiteral("link"), Words::tr("Websites"), Words::tr("Not checked"), QStringLiteral("none"));
    } else if (f.names.state == 0) {
        node(QStringLiteral("names"), QStringLiteral("names"), Words::tr("Names (DNS)"), Words::tr("No answer"), QStringLiteral("bad"));
        node(QStringLiteral("web"), QStringLiteral("link"), Words::tr("Websites"), Words::tr("Can’t be found"), QStringLiteral("bad"));
        stop(QStringLiteral("names"), Words::tr("Names don’t turn into addresses"),
             Words::tr("The internet answers by number, but names such as zirah.org can’t be looked up, so websites can’t be found. "
                       "The name server (DNS) isn’t answering; often it’s the router’s, and restarting the router brings it back."),
             QStringLiteral("cp:network"), openNet);
    } else if (f.names.state == 1) {
        node(QStringLiteral("names"), QStringLiteral("names"), Words::tr("Names (DNS)"),
             f.names.ms >= 0 ? Words::tr("Answers in %1").arg(ms(f.names.ms)) : Words::tr("Answers", "it responds"), QStringLiteral("ok"));
        node(QStringLiteral("web"), QStringLiteral("link"), Words::tr("Websites"), Words::tr("Can be found"), QStringLiteral("ok"));
    } else {
        node(QStringLiteral("names"), QStringLiteral("names"), Words::tr("Names (DNS)"), Words::tr("Not checked"), QStringLiteral("none"));
        node(QStringLiteral("web"), QStringLiteral("link"), Words::tr("Websites"), Words::tr("Not checked"), QStringLiteral("none"));
    }
    if (f.names.state >= 0) {
        const int n = int(f.addresses.size());
        const QString got = f.names.state == 1 ? (n == 1 ? Words::tr("1 address in %1").arg(ms(qMax(0, f.names.ms)))
                                                         : Words::tr("%n addresses in %1", nullptr, n).arg(ms(qMax(0, f.names.ms))))
                                               : f.names.why.isEmpty() ? Words::tr("no answer") : f.names.why;
        v.lines << Words::tr("Names %1 · %2").arg(f.names.where, got);
    }

    if (v.stuck.isEmpty()) {
        const bool all = f.names.state == 1;
        if (weak && all) {
            v.tone = QStringLiteral("warn");
            v.title = Words::tr("The internet works, but the Wi-Fi signal is weak");
            v.text = Words::tr("Each link answers. Closer to the router, or with the router higher up and out in the open, it’s faster and steadier.");
            v.stuck = QStringLiteral("link");
        } else if (all) {
            v.tone = QStringLiteral("ok");
            v.title = Words::tr("The internet works");
            v.text = Words::tr("Each link answers, from this computer to the websites.");
        } else {
            v.tone = QStringLiteral("none");
            v.title = linkOk ? Words::tr("Connected") : Words::tr("Not checked yet");
            v.text = Words::tr("Doctor knocks on each link when you press Check.");
        }
    }
    return v;
}

QVariantList nodes(const Verdict &v)
{
    QVariantList out;
    for (const Node &n : v.nodes)
        out << QVariantMap{{QStringLiteral("key"), n.key}, {QStringLiteral("icon"), n.icon}, {QStringLiteral("name"), n.name},
                           {QStringLiteral("note"), n.note}, {QStringLiteral("tone"), n.tone}};
    return out;
}

QVariantList findings(const Verdict &v)
{
    if (v.tone != QLatin1String("bad") && v.tone != QLatin1String("warn")) return {};
    // A computer that isn't online at all may mean it: good to know, nothing to do today
    const bool offline = v.stuck == QLatin1String("link") && v.tone == QLatin1String("bad");
    const QString tone = offline ? QStringLiteral("info") : QStringLiteral("warn");
    QVariantList acts{action(QStringLiteral("go:net"), Words::tr("See where it’s stuck"), v.action.isEmpty())};
    if (!v.action.isEmpty()) acts.prepend(action(v.action, v.button, true));
    QVariantMap f = finding(QStringLiteral("net.") + v.stuck, QStringLiteral("net"), tone, v.title, v.text, offline ? 20 : v.tone == QLatin1String("warn") ? 25 : 60, acts);
    f.insert(QStringLiteral("short"), v.tone == QLatin1String("warn") ? Words::tr("Weak Wi-Fi") : offline ? Words::tr("Not online") : Words::tr("Internet stuck"));
    return {f};
}

QVariantList fine(const Verdict &v)
{
    if (v.tone != QLatin1String("ok")) return {};
    return {doctor::fine(QStringLiteral("net"), Words::tr("The internet works, link by link"))};
}

QVariantMap glance(const Verdict &v)
{
    QVariantList chain;
    for (const Node &n : v.nodes) {
        if (n.key != QLatin1String("computer") && n.key != QLatin1String("link") && n.key != QLatin1String("router") && n.key != QLatin1String("internet")) continue;
        const QVariant ok = n.tone == QLatin1String("none") ? QVariant::fromValue(nullptr) : QVariant(n.tone != QLatin1String("bad"));
        chain << QVariantMap{{QStringLiteral("icon"), n.icon}, {QStringLiteral("ok"), ok}};
    }
    QString tone = v.tone == QLatin1String("bad") ? QStringLiteral("warn") : v.tone;
    QString toneText;
    if (v.tone == QLatin1String("ok")) toneText = Words::tr("Works");
    else if (v.tone == QLatin1String("warn")) toneText = Words::tr("Weak signal");
    else if (v.tone == QLatin1String("bad")) {
        for (const Node &n : v.nodes)
            if (n.key == v.stuck) toneText = Words::tr("Stuck at: %1").arg(n.name);
    } else toneText = v.title;
    QString foot;
    for (const Node &n : v.nodes)
        if (n.key == QLatin1String("link")) foot = n.tone == QLatin1String("bad") ? n.name : Words::tr("%1 · %2").arg(n.name, n.note);
    return {{QStringLiteral("tone"), tone}, {QStringLiteral("toneText"), toneText}, {QStringLiteral("foot"), foot},
            {QStringLiteral("chain"), chain}, {QStringLiteral("line"), v.title}};
}

// ---- sound ------------------------------------------------------------------------------

QVariantMap soundWords(const QVariantList &outputs, const QVariantList &inputs)
{
    auto current = [](const QVariantList &list) {
        for (const QVariant &v : list)
            if (v.toMap().value(QStringLiteral("current")).toBool()) return v.toMap();
        return list.isEmpty() ? QVariantMap() : list.first().toMap();
    };
    auto nameOf = [](const QVariantMap &d) {
        const QString desc = d.value(QStringLiteral("desc")).toString();
        return (desc.isEmpty() ? d.value(QStringLiteral("name")).toString() : desc).left(60);
    };
    const QVariantMap out = current(outputs), in = current(inputs);
    QVariantMap m;
    const QString name = nameOf(out);
    const int volume = out.value(QStringLiteral("volume")).toInt();
    const bool muted = out.value(QStringLiteral("muted")).toBool();
    m.insert(QStringLiteral("output"), name);
    m.insert(QStringLiteral("volume"), volume);
    m.insert(QStringLiteral("muted"), muted);
    m.insert(QStringLiteral("mic"), nameOf(in));
    m.insert(QStringLiteral("micMuted"), in.value(QStringLiteral("muted")).toBool());
    const QString bold = QStringLiteral("<b>%1</b>").arg(name.toHtmlEscaped());
    QString tone = QStringLiteral("ok"), pill = Words::tr("Working"), text;
    if (out.isEmpty()) {
        tone = QStringLiteral("warn");
        pill = Words::tr("No speakers");
        text = Words::tr("Zirah finds nothing to play sound on: no speakers, headphones or screen with sound.");
    } else if (muted) {
        tone = QStringLiteral("warn");
        pill = Words::tr("Muted");
        text = Words::tr("Sound goes to %1, but it’s muted.").arg(bold);
    } else if (volume == 0) {
        tone = QStringLiteral("warn");
        pill = Words::tr("Turned down");
        text = Words::tr("Sound goes to %1, but it’s turned down to zero.").arg(bold);
    } else {
        text = Words::tr("Sound goes to %1 at %2%.").arg(bold).arg(volume);
    }
    QString mic;
    if (in.isEmpty()) mic = Words::tr("There’s no microphone.");
    else if (in.value(QStringLiteral("muted")).toBool()) mic = Words::tr("The microphone, %1, is muted.").arg(QStringLiteral("<b>%1</b>").arg(nameOf(in).toHtmlEscaped()));
    else mic = Words::tr("The microphone is %1.").arg(QStringLiteral("<b>%1</b>").arg(nameOf(in).toHtmlEscaped()));
    m.insert(QStringLiteral("tone"), tone);
    m.insert(QStringLiteral("pill"), pill);
    m.insert(QStringLiteral("text"), text);
    m.insert(QStringLiteral("micText"), mic);
    m.insert(QStringLiteral("fine"), tone == QLatin1String("ok") && !in.value(QStringLiteral("muted")).toBool());
    return m;
}

// ---- printers ---------------------------------------------------------------------------

QList<Printer> readPrinters(const QString &lpstatP, const QString &lpstatO)
{
    QList<Printer> out;
    QString fallback;
    for (const QString &raw : lpstatP.split(u'\n')) {
        if (raw.trimmed().isEmpty()) continue;
        if ((raw.startsWith(u'\t') || raw.startsWith(u' ')) && !out.isEmpty()) {
            if (out.last().reason.isEmpty()) out.last().reason = raw.trimmed().left(120);
            continue;
        }
        const QString line = raw.simplified();
        if (line.startsWith(QLatin1String("system default destination:"))) {
            fallback = line.section(u':', 1).trimmed();
            continue;
        }
        if (!line.startsWith(QLatin1String("printer "))) continue;
        Printer p;
        p.queue = line.section(u' ', 1, 1);
        p.name = QString(p.queue).replace(u'_', u' ');
        const QString rest = line.section(u' ', 2);
        p.state = rest.contains(QLatin1String("disabled")) ? QStringLiteral("paused")
                : rest.startsWith(QLatin1String("now printing")) ? QStringLiteral("printing") : QStringLiteral("idle");
        const int at = rest.indexOf(QLatin1String("since "));
        if (at >= 0) p.since = rest.mid(at + 6).section(QStringLiteral(" -"), 0, 0).trimmed();
        out << p;
    }
    for (Printer &p : out) p.isDefault = p.queue == fallback;
    for (const QString &raw : lpstatO.split(u'\n')) {
        const QString job = raw.simplified().section(u' ', 0, 0);
        const int dash = int(job.lastIndexOf(u'-'));
        if (dash <= 0) continue;
        const QString queue = job.left(dash);
        for (Printer &p : out)
            if (p.queue == queue) ++p.jobs;
    }
    std::stable_sort(out.begin(), out.end(), [](const Printer &a, const Printer &b) {
        const int ra = a.state == QLatin1String("paused") ? 0 : a.isDefault ? 1 : 2, rb = b.state == QLatin1String("paused") ? 0 : b.isDefault ? 1 : 2;
        return ra < rb;
    });
    return out;
}

namespace
{
QString waiting(int jobs)
{
    if (jobs <= 0) return Words::tr("Nothing is waiting to print.");
    return jobs == 1 ? Words::tr("1 thing is waiting to print.") : Words::tr("%n things are waiting to print.", nullptr, jobs);
}
}

QVariantMap printerWords(const QList<Printer> &printers)
{
    QVariantList list;
    for (const Printer &p : printers)
        list << QVariantMap{{QStringLiteral("name"), p.name}, {QStringLiteral("queue"), p.queue}, {QStringLiteral("state"), p.state},
                            {QStringLiteral("jobs"), p.jobs}, {QStringLiteral("isDefault"), p.isDefault}, {QStringLiteral("reason"), p.reason}};
    if (printers.isEmpty())
        return {{QStringLiteral("tone"), QStringLiteral("none")}, {QStringLiteral("pill"), Words::tr("None")},
                {QStringLiteral("text"), Words::tr("No printer is set up.")}, {QStringLiteral("printers"), list}};
    const Printer &p = printers.first();
    const QString bold = QStringLiteral("<b>%1</b>").arg(p.name.toHtmlEscaped());
    QString tone = QStringLiteral("ok"), pill, text;
    if (p.state == QLatin1String("paused")) {
        tone = QStringLiteral("warn");
        pill = Words::tr("Paused");
        text = Words::tr("%1 is paused.").arg(bold) + u' ' + waiting(p.jobs);
    } else if (p.state == QLatin1String("printing")) {
        pill = Words::tr("Printing");
        text = Words::tr("%1 is printing.").arg(bold) + u' ' + waiting(p.jobs);
    } else {
        pill = Words::tr("Ready");
        text = Words::tr("%1 is ready.").arg(bold) + (p.jobs > 0 ? u' ' + waiting(p.jobs) : QString());
    }
    return {{QStringLiteral("tone"), tone}, {QStringLiteral("pill"), pill}, {QStringLiteral("text"), text},
            {QStringLiteral("name"), p.name}, {QStringLiteral("printers"), list}};
}

QVariantList printerFindings(const QList<Printer> &printers)
{
    QVariantList out;
    for (const Printer &p : printers) {
        if (p.state != QLatin1String("paused")) continue;
        QVariantMap f = finding(QStringLiteral("net.printer.") + p.queue, QStringLiteral("net"), p.jobs > 0 ? QStringLiteral("warn") : QStringLiteral("info"),
                                Words::tr("%1 is paused").arg(p.name), waiting(p.jobs) + u' ' + Words::tr("Control Panel › Printers starts it again."),
                                p.jobs > 0 ? 35 : 10, {action(QStringLiteral("cp:printers"), Words::tr("Open Printers"), true)});
        f.insert(QStringLiteral("short"), Words::tr("A printer is paused"));
        out << f;
    }
    return out;
}
}
