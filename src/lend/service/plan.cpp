#include "plan.h"

#include <QHostAddress>

#include <QDir>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>

namespace lend
{
QString accountFor(uint uid)
{
    return QStringLiteral("zlent%1").arg(uid - kFirstUid);
}

QString cleanName(const QString &name)
{
    const QString n = name.simplified();
    if (n.isEmpty() || n.size() > 40) return {};
    for (const QChar c : n)
        if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format || c == u':' || c == u',' || c == u'\\' || c == u'/')
            return {};
    return n;
}

QString firstName(const QString &full)
{
    const QString n = full.simplified();
    const QString first = n.section(u' ', 0, 0);
    return first.isEmpty() ? n : first;
}

namespace
{
bool flag(const QVariantMap &m, const char *key, bool fallback)
{
    const QVariant v = m.value(QLatin1String(key));
    return v.isValid() ? v.toBool() : fallback;
}
}

Plan Plan::from(const QVariantMap &m, qint64 now, QString *why)
{
    const auto bad = [why](const QString &w) {
        if (why) *why = w;
        return Plan{};
    };
    Plan p;
    p.kind = m.value(QStringLiteral("kind")).toString();
    static const QStringList kinds{QStringLiteral("friend"), QStringLiteral("child"), QStringLiteral("partner"), QStringLiteral("others")};
    if (!kinds.contains(p.kind)) return bad(QStringLiteral("Say who it’s lent to: a friend, a child, a partner or others."));
    p.name = cleanName(m.value(QStringLiteral("name")).toString());
    if (p.name.isEmpty()) return bad(QStringLiteral("Their name can have up to 40 letters, without colons or commas."));
    p.until = m.value(QStringLiteral("until")).toLongLong();
    if (p.until != 0 && (p.until < now + 60 || p.until > now + 400LL * 86400)) return bad(QStringLiteral("That end time has passed."));

    // Each kind's own switches, as the sheet draws them; the rest can't be had
    const bool child = p.kind == QLatin1String("child"), partner = p.kind == QLatin1String("partner"), others = p.kind == QLatin1String("others");
    p.preset = others ? m.value(QStringLiteral("preset")).toString() : QString();
    if (!p.preset.isEmpty() && p.preset != QLatin1String("repair")) p.preset.clear();
    const bool repair = p.preset == QLatin1String("repair");
    p.sw.internet = flag(m, "internet", true);
    p.sw.homeDevices = flag(m, "homeDevices", partner);
    p.sw.wifi = flag(m, "wifi", true);
    p.sw.installs = child ? false : flag(m, "installs", true);
    p.sw.tests = others && flag(m, "tests", repair);
    p.sw.addons = others && flag(m, "addons", repair);
    p.sw.firmware = others && flag(m, "firmware", repair);
    if (child) {
        p.sw.homeDevices = false;
        for (const QString &s : m.value(QStringLiteral("sites")).toStringList()) {
            const QString h = siteHosts({s}).value(0);
            if (!h.isEmpty() && !p.sites.contains(h)) p.sites.append(h);
            if (p.sites.size() >= 64) break;
        }
    }
    if (partner) {
        p.keep = flag(m, "keep", true);
        p.keptId = m.value(QStringLiteral("keptId")).toString();
        static const QRegularExpression id(QStringLiteral("^[0-9a-f]{8,32}$"));
        if (!p.keptId.isEmpty() && !id.match(p.keptId).hasMatch()) return bad(QStringLiteral("That kept desktop isn’t here."));
        if (!p.keptId.isEmpty()) p.keep = true;
        const QString share = m.value(QStringLiteral("share")).toString();
        if (!share.isEmpty()) {
            if (!QDir::isAbsolutePath(share) || QDir::cleanPath(share) != share || share.size() > 1024)
                return bad(QStringLiteral("That folder can’t be shared."));
            p.share = share;
        }
    }
    if (others) {
        p.note = m.value(QStringLiteral("note")).toString().trimmed().left(500);
        p.note.remove(QRegularExpression(QStringLiteral("[\\x00-\\x08\\x0b-\\x1f\\x7f]")));
    }
    if (why) why->clear();
    return p;
}

QJsonObject Plan::toJson() const
{
    return QJsonObject{{"kind", kind}, {"preset", preset}, {"name", name}, {"until", until},
                       {"internet", sw.internet}, {"homeDevices", sw.homeDevices}, {"wifi", sw.wifi}, {"installs", sw.installs},
                       {"tests", sw.tests}, {"addons", sw.addons}, {"firmware", sw.firmware},
                       {"sites", QJsonArray::fromStringList(sites)}, {"share", share}, {"keep", keep}, {"keptId", keptId}, {"note", note}};
}

Plan Plan::fromJson(const QJsonObject &o)
{
    Plan p;
    p.kind = o.value(QLatin1String("kind")).toString();
    p.preset = o.value(QLatin1String("preset")).toString();
    p.name = o.value(QLatin1String("name")).toString();
    p.until = qint64(o.value(QLatin1String("until")).toDouble());
    p.sw.internet = o.value(QLatin1String("internet")).toBool(true);
    p.sw.homeDevices = o.value(QLatin1String("homeDevices")).toBool();
    p.sw.wifi = o.value(QLatin1String("wifi")).toBool(true);
    p.sw.installs = o.value(QLatin1String("installs")).toBool(true);
    p.sw.tests = o.value(QLatin1String("tests")).toBool();
    p.sw.addons = o.value(QLatin1String("addons")).toBool();
    p.sw.firmware = o.value(QLatin1String("firmware")).toBool();
    for (const QJsonValue &v : o.value(QLatin1String("sites")).toArray()) p.sites.append(v.toString());
    p.share = o.value(QLatin1String("share")).toString();
    p.keep = o.value(QLatin1String("keep")).toBool();
    p.keptId = o.value(QLatin1String("keptId")).toString();
    p.note = o.value(QLatin1String("note")).toString();
    return p;
}

QStringList siteHosts(const QStringList &sites)
{
    // The helpers a site can't do without (its pictures and videos come from
    // names of their own); everything else is only the site and names under it
    static const QHash<QString, QStringList> helpers{
        {QStringLiteral("youtube.com"), {QStringLiteral("youtube.com"), QStringLiteral("ytimg.com"), QStringLiteral("googlevideo.com"), QStringLiteral("ggpht.com"), QStringLiteral("youtube-nocookie.com")}},
        {QStringLiteral("youtubekids.com"), {QStringLiteral("youtubekids.com"), QStringLiteral("ytimg.com"), QStringLiteral("googlevideo.com"), QStringLiteral("ggpht.com")}},
        {QStringLiteral("wikipedia.org"), {QStringLiteral("wikipedia.org"), QStringLiteral("wikimedia.org")}},
        {QStringLiteral("khanacademy.org"), {QStringLiteral("khanacademy.org"), QStringLiteral("kastatic.org")}},
        {QStringLiteral("scratch.mit.edu"), {QStringLiteral("scratch.mit.edu"), QStringLiteral("scratch.org")}},
        {QStringLiteral("pbskids.org"), {QStringLiteral("pbskids.org"), QStringLiteral("pbs.org")}},
    };
    static const QRegularExpression host(QStringLiteral("^(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\\.)+[a-z]{2,63}$"));
    QStringList out;
    for (QString s : sites) {
        s = s.trimmed().toLower();
        if (const int scheme = s.indexOf(QLatin1String("://")); scheme >= 0) s = s.mid(scheme + 3);
        s = s.section(u'/', 0, 0).section(u'?', 0, 0).section(u'#', 0, 0);
        s = s.section(u'@', -1);       // (user@host)
        s = s.section(u':', 0, 0);     // (a port)
        if (s.startsWith(QLatin1String("www."))) s = s.mid(4);
        if (s.endsWith(u'.')) s.chop(1);
        if (!host.match(s).hasMatch() || s.size() > 253) continue;
        for (const QString &h : helpers.value(s, {s}))
            if (!out.contains(h)) out.append(h);
    }
    return out;
}

QString sitesRegexp(const QStringList &hosts)
{
    QStringList parts;
    for (const QString &h : hosts) parts.append(QRegularExpression::escape(h));
    if (parts.isEmpty()) return {};
    return QStringLiteral("^(.+\\.)?(") + parts.join(u'|') + QStringLiteral(")$");
}

QString cleanPrefix(const QString &prefix, bool v6)
{
    const QString p = prefix.contains(u'/') ? prefix : prefix + (v6 ? QStringLiteral("/128") : QStringLiteral("/32"));
    const QPair<QHostAddress, int> net = QHostAddress::parseSubnet(p);
    if (net.second < 0 || net.first.isNull()) return {};
    const bool isV6 = net.first.protocol() == QAbstractSocket::IPv6Protocol;
    bool mapped = false;
    if (v6) net.first.toIPv4Address(&mapped);   // (IPv4 in IPv6 clothes: ::ffff:0:0/96 has them all)
    if (isV6 != v6 || mapped) return {};
    // (the network's first address: nft refuses a prefix with host bits set)
    if (v6) {
        Q_IPV6ADDR a = net.first.toIPv6Address();
        for (int i = 0; i < 16; ++i) {
            const int keep = qBound(0, net.second - i * 8, 8);
            a[i] &= quint8(0xff << (8 - keep));
        }
        if (net.second == 0) return {};
        return QHostAddress(a).toString() + u'/' + QString::number(net.second);
    }
    if (net.second == 0) return {};
    const quint32 mask = net.second == 32 ? 0xffffffffu : ~(0xffffffffu >> net.second);
    return QHostAddress(net.first.toIPv4Address() & mask).toString() + u'/' + QString::number(net.second);
}

QByteArray nftScript(const WallSpec &w)
{
    // Every socket of a lent account (meta skuid: the kernel's, not the
    // program's say): the resolver on loopback and nothing else there; no
    // local network unless "Your home devices"; not the Wi-Fi with "Use my
    // Wi-Fi" off; nothing at all with the internet off, nor once the time is
    // up (set "stopped"). Their connections are marked so both directions
    // are counted, and every try at the local network is counted and logged
    // (rate-limited) for the note.
    const QByteArray uids = QByteArray::number(kFirstUid) + '-' + QByteArray::number(kLastUid);
    const QByteArray mark = "0x" + QByteArray::number(kConnMark, 16);
    QByteArray lan4 = "0.0.0.0/8, 10.0.0.0/8, 100.64.0.0/10, 169.254.0.0/16, 172.16.0.0/12, 192.0.0.0/24, 192.168.0.0/16, 198.18.0.0/15, 224.0.0.0/4, 240.0.0.0/4";
    // (NAT64's ways to the private IPv4 networks, too)
    QByteArray lan6 = "::/127, ::ffff:0:0/96, 64:ff9b::a00:0/104, 64:ff9b::ac10:0/108, 64:ff9b::c0a8:0/112, 64:ff9b::a9fe:0/112, "
                      "64:ff9b::6440:0/106, 64:ff9b:1::/48, fc00::/7, fe80::/10, ff00::/8";
    for (const QString &p : w.onLink4)
        if (const QString c = cleanPrefix(p, false); !c.isEmpty()) lan4 += ", " + c.toLatin1();
    for (const QString &p : w.onLink6)
        if (const QString c = cleanPrefix(p, true); !c.isEmpty()) lan6 += ", " + c.toLatin1();
    QByteArray s;
    s += "table inet zirah_lend\n"
         "delete table inet zirah_lend\n"
         "table inet zirah_lend {\n"
         "  set lan4 {\n    type ipv4_addr; flags interval; auto-merge\n"
         "    elements = { " + lan4 + " }\n  }\n"
         "  set lan6 {\n    type ipv6_addr; flags interval; auto-merge\n"
         "    elements = { " + lan6 + " }\n  }\n"
         "  set stopped {\n    typeof meta skuid\n  }\n"
         "  counter lend_out { }\n  counter lend_in { }\n  counter lend_lan { }\n  counter lend_off { }\n"
         "  chain out {\n    type filter hook output priority filter - 5; policy accept;\n"
         "    meta skuid " + uids + " jump lent\n  }\n"
         "  chain lent {\n"
         "    ct mark set " + mark + "\n"
         "    meta skuid @stopped counter name lend_off drop\n";
    if (w.homeDevices) s += "    oifname \"lo\" ip daddr 127.0.0.1 tcp dport 631 accept\n"
                            "    oifname \"lo\" ip6 daddr ::1 tcp dport 631 accept\n";
    // With the internet off, not even names are looked up (no way out through the resolver)
    if (!w.internet) s += "    counter name lend_off drop\n";
    s += "    oifname \"lo\" ip daddr { 127.0.0.53, 127.0.0.54 } meta l4proto { tcp, udp } th dport 53 accept\n"
         "    oifname \"lo\" counter name lend_lan drop\n";
    if (!w.homeDevices)
        s += "    ip daddr @lan4 counter name lend_lan limit rate 30/minute burst 10 packets log prefix \"zirah-lend-lan: \" level info\n"
             "    ip daddr @lan4 drop\n"
             "    ip6 daddr @lan6 counter name lend_lan limit rate 30/minute burst 10 packets log prefix \"zirah-lend-lan: \" level info\n"
             "    ip6 daddr @lan6 drop\n";
    if (!w.wifi && !w.wifiIfaces.isEmpty()) {
        QByteArrayList names;
        for (const QString &i : w.wifiIfaces) {
            static const QRegularExpression ok(QStringLiteral("^[A-Za-z0-9_.-]{1,15}$"));
            if (ok.match(i).hasMatch()) names.append('"' + i.toLatin1() + '"');
        }
        if (!names.isEmpty()) s += "    oifname { " + names.join(", ") + " } counter name lend_off drop\n";
    }
    s += "    counter name lend_out\n  }\n"
         "  chain in {\n    type filter hook input priority filter - 5; policy accept;\n"
         "    ct mark " + mark + " counter name lend_in\n  }\n"
         "}\n";
    return s;
}

bool validPin(const QByteArray &pin)
{
    if (pin.isEmpty()) return true;
    if (pin.size() < 4 || pin.size() > 8) return false;
    for (const char c : pin)
        if (c < '0' || c > '9') return false;
    return true;
}
}
