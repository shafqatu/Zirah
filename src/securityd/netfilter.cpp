// SPDX-License-Identifier: GPL-3.0-or-later
#include "netfilter.h"
#include "linerules.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStringList>

namespace netfilter {
namespace {

bool nft(const QByteArray &script, QByteArray *out = nullptr, const QStringList &args = {QStringLiteral("-f"), QStringLiteral("-")})
{
    QProcess p;
    p.start(QStringLiteral("/usr/sbin/nft"), args);
    if (!p.waitForStarted(3000)) return false;
    if (!script.isEmpty()) p.write(script);
    p.closeWriteChannel();
    if (!p.waitForFinished(10000)) { p.kill(); return false; }
    if (out) *out = p.readAllStandardOutput();
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        qWarning("nft failed: %s", p.readAllStandardError().constData());
        return false;
    }
    return true;
}

QByteArray portList(const QList<quint16> &ports)
{
    QByteArrayList parts;
    for (quint16 p : ports) parts << QByteArray::number(p);
    return parts.join(", ");
}

}   // namespace

bool setOffline(bool on)
{
    // Delete it if it's there, then (if on) make it again
    QByteArray script = "add table inet zirah_offline\ndelete table inet zirah_offline\n";
    if (on) {
        script +=
            "table inet zirah_offline {\n"
            "  chain incoming { type filter hook input priority filter - 10; policy drop; iifname \"lo\" accept; }\n"
            "  chain outgoing { type filter hook output priority filter - 10; policy drop; oifname \"lo\" accept; }\n"
            "  chain passing { type filter hook forward priority filter - 10; policy drop; }\n"
            "}\n";
    }
    return nft(script);
}

bool setOpenPorts(const QList<quint16> &tcp, const QList<quint16> &udp)
{
    QByteArray script = "flush set inet zirah open_tcp\nflush set inet zirah open_udp\n";
    if (!tcp.isEmpty()) script += "add element inet zirah open_tcp { " + portList(tcp) + " }\n";
    if (!udp.isEmpty()) script += "add element inet zirah open_udp { " + portList(udp) + " }\n";
    return nft(script);
}

bool setTailnet(bool reach, const QList<quint16> &tcp, const QList<quint16> &udp)
{
    QByteArray script = "flush set inet zirah tailnet_if\nflush set inet zirah tailnet_tcp\nflush set inet zirah tailnet_udp\n";
    if (reach) {
        script += "add element inet zirah tailnet_if { \"tailscale0\" }\n";
        if (!tcp.isEmpty()) script += "add element inet zirah tailnet_tcp { " + portList(tcp) + " }\n";
        if (!udp.isEmpty()) script += "add element inet zirah tailnet_udp { " + portList(udp) + " }\n";
    }
    return nft(script);
}

bool setRemoteWeb(bool on, bool *missing)
{
    QByteArray script = "flush set inet zirah remote_web\n";
    if (on) script += "add element inet zirah remote_web { 443 }\n";
    if (missing) *missing = false;
    if (nft(script)) return true;
    // Which failure: the set isn't there, or nft didn't get to finish (it's
    // stopped with this service, say)
    if (missing) *missing = !nft({}, nullptr, {QStringLiteral("list"), QStringLiteral("set"), QStringLiteral("inet"), QStringLiteral("zirah"), QStringLiteral("remote_web")});
    return false;
}

bool addRemoteLineScopes(const QStringList &scopes)
{
    const QByteArray script = linerules::scopesScript(scopes);
    return script.isEmpty() || nft(script);
}

bool setRemoteLineFence(const linerules::Fence &fence)
{
    return nft(linerules::fenceScript(fence));
}
bool remoteLineHas(const QString &scope)
{
    // (only a path scopesScript would add: nothing else is asked)
    if (linerules::scopesScript({scope}).isEmpty()) return false;
    QProcess p;
    p.start(QStringLiteral("/usr/sbin/nft"), {QStringLiteral("get"), QStringLiteral("element"), QStringLiteral("inet"), QStringLiteral("zirah"),
                                              QStringLiteral("remote_line"), QStringLiteral("{ \"%1\" }").arg(scope)});
    if (!p.waitForStarted(3000)) return false;
    p.closeWriteChannel();
    if (!p.waitForFinished(10000)) { p.kill(); return false; }
    // (not there: nft says "No such file or directory" and exits 1, which isn't a failure to warn of)
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

QByteArray listChain(const QString &name)
{
    QByteArray out;
    if (!nft({}, &out, {QStringLiteral("list"), QStringLiteral("chain"), QStringLiteral("inet"), QStringLiteral("zirah"), name})) return {};
    return out;
}

qint64 firewallTable()
{
    QByteArray out;
    if (!nft({}, &out, {QStringLiteral("-j"), QStringLiteral("list"), QStringLiteral("tables"), QStringLiteral("inet")})) return -1;
    for (const QJsonValue &v : QJsonDocument::fromJson(out).object().value(QLatin1String("nftables")).toArray()) {
        const QJsonObject t = v.toObject().value(QLatin1String("table")).toObject();
        if (t.value(QLatin1String("name")).toString() == QLatin1String("zirah") && t.value(QLatin1String("handle")).isDouble())
            return t.value(QLatin1String("handle")).toInteger();
    }
    return -1;
}

bool setCastPeers(const QList<QPair<QString, quint16>> &peers)
{
    QByteArray script = "flush set inet zirah cast_peers\n";
    QByteArrayList parts;
    for (const auto &p : peers) parts << p.first.toLatin1() + " . " + QByteArray::number(p.second);
    if (!parts.isEmpty()) script += "add element inet zirah cast_peers { " + parts.join(", ") + " }\n";
    return nft(script);
}

qint64 blockedIn()
{
    QByteArray out;
    if (!nft({}, &out, {QStringLiteral("-j"), QStringLiteral("list"), QStringLiteral("counter"), QStringLiteral("inet"),
                        QStringLiteral("zirah"), QStringLiteral("blocked_in")}))
        return -1;
    const QJsonArray items = QJsonDocument::fromJson(out).object().value(QLatin1String("nftables")).toArray();
    for (const QJsonValue &v : items) {
        const QJsonObject c = v.toObject().value(QLatin1String("counter")).toObject();
        if (!c.isEmpty()) return c.value(QLatin1String("packets")).toInteger();
    }
    return -1;
}

void enableAccounting()
{
    QFile f(QStringLiteral("/proc/sys/net/netfilter/nf_conntrack_acct"));
    if (f.open(QIODevice::WriteOnly)) f.write("1\n");
}

QList<QByteArray> conntrack()
{
    QFile f(QStringLiteral("/proc/net/nf_conntrack"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll().split('\n');
}

}   // namespace netfilter
