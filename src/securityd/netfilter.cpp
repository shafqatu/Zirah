// SPDX-License-Identifier: GPL-3.0-or-later
#include "netfilter.h"
#include "linerules.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QProcess>
#include <QStringList>

#include <dlfcn.h>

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

// Zirah Remote's line's table (inet zirah_line, linerules.h) is this
// service's own: the kernel lets only the netlink socket that owns it change
// it. libnftables keeps one socket for as long as its context lives, so the
// service writes to that table through one context for its whole life (nft
// run as a program would own it only until it exits). libnftables.so.1 is
// the nftables package's own library, opened here rather than linked, so
// that no headers are needed: its calls below are its stable interface.
struct LineNft {
    QMutex lock;
    bool library = false;   // libnftables opened, with the calls it should have
    void *ctx = nullptr;
    int (*run)(void *, const char *) = nullptr;
    const char *(*output)(void *) = nullptr;
    const char *(*error)(void *) = nullptr;
};

LineNft &lineNft()
{
    static LineNft n;
    static const bool opened = [] {
        void *lib = ::dlopen("libnftables.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!lib) {
            qWarning("zirah-securityd: can't open libnftables (%s): Zirah Remote's line can't be held", ::dlerror());
            return false;
        }
        const auto fn = [lib](const char *name) { return ::dlsym(lib, name); };
        auto *make = reinterpret_cast<void *(*)(uint32_t)>(fn("nft_ctx_new"));
        auto *bufferOut = reinterpret_cast<int (*)(void *)>(fn("nft_ctx_buffer_output"));
        auto *bufferErr = reinterpret_cast<int (*)(void *)>(fn("nft_ctx_buffer_error"));
        n.run = reinterpret_cast<int (*)(void *, const char *)>(fn("nft_run_cmd_from_buffer"));
        n.output = reinterpret_cast<const char *(*)(void *)>(fn("nft_ctx_get_output_buffer"));
        n.error = reinterpret_cast<const char *(*)(void *)>(fn("nft_ctx_get_error_buffer"));
        if (!make || !bufferOut || !bufferErr || !n.run || !n.output || !n.error) {
            qWarning("zirah-securityd: libnftables hasn't the calls it should: Zirah Remote's line can't be held");
            return false;
        }
        n.library = true;
        // (NFT_CTX_DEFAULT: its netlink socket opened now, kept to the end,
        // and to this service: no program it starts gets it)
        n.ctx = make(0);
        if (!n.ctx) return false;
        linerules::keepNetlinkHere();
        // (what it says goes to its buffers, read after each run, not to stdout)
        bufferOut(n.ctx);
        bufferErr(n.ctx);
        return true;
    }();
    (void)opened;
    return n;
}

// SCRIPT in one go, through the service's own socket: the table taken first
bool lineNftRun(const QByteArray &script)
{
    LineNft &n = lineNft();
    if (!n.ctx) return false;
    QMutexLocker held(&n.lock);
    const QByteArray all = linerules::takeScript() + script;
    const int rc = n.run(n.ctx, all.constData());
    // (were its socket opened again, the new one too)
    linerules::keepNetlinkHere();
    (void)n.output(n.ctx);
    const QByteArray error = QByteArray(n.error(n.ctx)).trimmed();
    if (rc != 0) qWarning("nft (Zirah Remote's line's table) failed: %s", error.constData());
    return rc == 0;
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

bool lineLibraryLoaded()
{
    return lineNft().library;
}

bool makeLineTable()
{
    return lineNftRun(linerules::tableScript());
}

bool takeLineTable()
{
    return lineNftRun({});
}

bool remakeLineTable(const QStringList &scopes, const linerules::Fence &fence)
{
    return lineNftRun(linerules::remadeScript(scopes, fence));
}

bool addRemoteLineScopes(const QStringList &scopes)
{
    const QByteArray script = linerules::scopesScript(scopes);
    return script.isEmpty() || lineNftRun(script);
}

bool setRemoteLineScopes(const QStringList &scopes)
{
    return lineNftRun(linerules::rescopedScript(scopes));
}

bool setRemoteLineFence(const linerules::Fence &fence)
{
    return lineNftRun(linerules::fenceScript(fence));
}
bool remoteLineHas(const QString &scope)
{
    // (only a path scopesScript would add: nothing else is asked; reading
    // needs no owner, so nft itself)
    if (linerules::scopesScript({scope}).isEmpty()) return false;
    QProcess p;
    p.start(QStringLiteral("/usr/sbin/nft"), {QStringLiteral("get"), QStringLiteral("element"), QStringLiteral("inet"), QStringLiteral("zirah_line"),
                                              QStringLiteral("remote_line"), QStringLiteral("{ \"%1\" }").arg(scope)});
    if (!p.waitForStarted(3000)) return false;
    p.closeWriteChannel();
    if (!p.waitForFinished(10000)) { p.kill(); return false; }
    // (not there: nft says "No such file or directory" and exits 1, which isn't a failure to warn of)
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

QByteArray listLineChain(const QString &name)
{
    QByteArray out;
    if (!nft({}, &out, {QStringLiteral("list"), QStringLiteral("chain"), QStringLiteral("inet"), QStringLiteral("zirah_line"), name})) return {};
    return out;
}

QByteArray listLineSet(const QString &name)
{
    QByteArray out;
    if (!nft({}, &out, {QStringLiteral("-j"), QStringLiteral("list"), QStringLiteral("set"), QStringLiteral("inet"), QStringLiteral("zirah_line"), name})) return {};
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
