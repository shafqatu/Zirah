// Zirah 0.9.13's relay check and what its security service keeps of the
// relay, for tst_remotesecond's going back and forth: checkRelay and the
// helpers it calls copied as they are from 8548c1f6 (src/securityd/remote.cpp
// lines 66-70, 967-981, 983-998, 1012-1025, 1038-1058 and 1087-1141; only
// "inline" added, and RemoteAccess:: taken off), and 0.9.13's
// RemoteAccess::load and ::saved for the relay (lines 149-153 and 157-163)
// with the rest of "remote" as it was: the nine keys it writes, nothing else
#pragma once

#include <QHostAddress>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <cstring>

namespace remote0913 {

struct Relay {
    QString host;
    int port = 443;
    QString key;
};
constexpr int kRelayPort = 443;

inline bool hexOf(const QString &s, int bytes)
{
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]+\\z"));
    return s.size() == bytes * 2 && hex.match(s).hasMatch();
}

inline bool odd(const QHostAddress &a)
{
    // Not a relay anywhere: this computer itself, nowhere, a group, or only
    // the wire it's on; and RFC 6666's discard prefix, where the line keeps
    // the relay's flows ([100::flow]:443)
    if (a.isNull() || a.isLoopback() || a.isMulticast() || a.isLinkLocal() || a.isBroadcast()) return true;
    if (a.protocol() == QAbstractSocket::IPv4Protocol) return (a.toIPv4Address() >> 24) == 0;
    const Q_IPV6ADDR b = a.toIPv6Address();
    bool zero = true;
    for (int i = 0; i < 16; ++i) zero = zero && b[i] == 0;
    if (zero) return true;
    static const quint8 discard[8] = {0x01, 0x00, 0, 0, 0, 0, 0, 0};
    return std::memcmp(b.c, discard, 8) == 0;
}

inline QHostAddress plainAddress(const QHostAddress &in)
{
    QHostAddress a = in;
    a.setScopeId(QString());
    if (a.protocol() != QAbstractSocket::IPv6Protocol) return a;
    const Q_IPV6ADDR b = a.toIPv6Address();
    bool head = true;
    for (int i = 0; i < 10; ++i) head = head && b[i] == 0;
    if (head && b[10] == 0xff && b[11] == 0xff)
        return QHostAddress(quint32((b[12] << 24) | (b[13] << 16) | (b[14] << 8) | b[15]));
    // (IPv4-compatible, long deprecated: never a relay's; "::" and "::1" stay what they are)
    if (head && b[10] == 0 && b[11] == 0 && b[12] != 0) return QHostAddress();
    return a;
}

inline QHostAddress literal(const QString &host)
{
    static const QRegularExpression quad(QStringLiteral("^(0|[1-9][0-9]{0,2})\\.(0|[1-9][0-9]{0,2})\\.(0|[1-9][0-9]{0,2})\\.(0|[1-9][0-9]{0,2})\\z"));
    if (host.contains(u':')) {
        QHostAddress a;
        if (!a.setAddress(host) || a.protocol() != QAbstractSocket::IPv6Protocol || !a.scopeId().isEmpty()) return {};
        return a;
    }
    const QRegularExpressionMatch m = quad.match(host);
    if (!m.hasMatch()) return {};
    for (int i = 1; i <= 4; ++i) if (m.captured(i).toInt() > 255) return {};
    return QHostAddress(host);
}

inline bool weakKey(const QByteArray &k)
{
    if (k.size() != 32) return true;
    static const char *const small[] = {
        "0000000000000000000000000000000000000000000000000000000000000000",   // 0 (order 4)
        "0100000000000000000000000000000000000000000000000000000000000000",   // 1 (order 1)
        "26e8958fc2b227b045c3f489f2ef98f0d5dfac05d3c63339b13802886d53fc05",   // order 8
        "c7176a703d4dd84fba3c0b760d10670f2a2053fa2c39ccc64ec7fd7792ac037a",   // order 8
        "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",   // p-1 (order 2)
    };
    QByteArray plain = k;
    plain[31] = char(uchar(plain[31]) & 0x7f);
    for (const char *s : small)
        if (plain == QByteArray::fromHex(s)) return true;
    // y >= p = 2^255 - 19: ed..ff ff…ff 7f
    if (uchar(plain[0]) < 0xed || uchar(plain[31]) != 0x7f) return false;
    for (int i = 1; i < 31; ++i)
        if (uchar(plain[i]) != 0xff) return false;
    return true;
}

inline QString checkRelay(const QJsonObject &in, Relay *out)
{
    const QString notOne = QStringLiteral("That isn’t a relay’s setting.");
    for (auto it = in.begin(); it != in.end(); ++it)
        if (it.key() != QLatin1String("host") && it.key() != QLatin1String("port") && it.key() != QLatin1String("key")) return notOne;
    const QJsonValue hv = in.value(QLatin1String("host")), pv = in.value(QLatin1String("port")), kv = in.value(QLatin1String("key"));
    if (!hv.isString() || !kv.isString() || (in.contains(QLatin1String("port")) && !pv.isDouble())) return notOne;

    // The host: a name (letters, digits and hyphens, in parts of 1 to 63
    // between dots, 253 in all) or an address, IPv4 as four numbers or IPv6
    const QString badHost = QStringLiteral("That isn’t an address: a name like relay.example.com, or numbers like 203.0.113.5.");
    QString host = hv.toString().trimmed();
    if (host.isEmpty()) return QStringLiteral("Type the relay’s address.");
    if (host.size() > 255) return badHost;
    if (host.startsWith(u'[') && host.endsWith(u']')) host = host.mid(1, host.size() - 2);
    static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9.:-]+\\z"));
    if (!allowed.match(host).hasMatch()) return badHost;
    host = host.toLower();
    if (host.endsWith(u'.') && !host.contains(u':')) host.chop(1);
    if (host.isEmpty() || host.size() > 253) return badHost;
    static const QRegularExpression numbers(QStringLiteral("^[0-9.]+\\z"));
    if (host.contains(u':') || numbers.match(host).hasMatch()) {
        const QHostAddress a = plainAddress(literal(host));
        if (a.isNull()) return badHost;
        if (odd(a)) return QStringLiteral("That address is this computer itself, or not one another computer can have.");
        host = a.toString();
    } else {
        static const QRegularExpression label(QStringLiteral("^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?\\z"));
        static const QRegularExpression digits(QStringLiteral("^[0-9]+\\z"));
        const QStringList labels = host.split(u'.');
        for (const QString &l : labels) if (!label.match(l).hasMatch()) return badHost;
        if (digits.match(labels.last()).hasMatch()) return badHost;
        if (host == QLatin1String("localhost") || host.endsWith(QLatin1String(".localhost")))
            return QStringLiteral("That address is this computer itself, or not one another computer can have.");
        // (looked up over DNS alone: a name of one part, or one in .local,
        // would be anyone's on the network to answer, so it isn't one)
        if (labels.size() < 2 || labels.last() == QLatin1String("local")) return badHost;
    }

    // The port: UDP's (TCP to the relay is always 443)
    int port = kRelayPort;
    if (in.contains(QLatin1String("port"))) {
        const double p = pv.toDouble();
        if (p != double(qint64(p)) || p < 1 || p > 65535) return QStringLiteral("A port is a number from 1 to 65535.");
        port = int(p);
    }

    // The relay's key in full: what zirah-relay key prints
    const QString key = kv.toString().trimmed().toLower();
    if (!hexOf(key, 32) || weakKey(QByteArray::fromHex(key.toLatin1())))
        return QStringLiteral("The relay’s key is 64 digits and letters a to f: zirah-relay key prints it on the relay.");
    if (out) *out = Relay{host, port, key};
    return {};
}


// 0.9.13 loading "remote" from state.json and saving it again (Service::
// loadState, then saveState): its nine keys, and the relay only if it
// passes its check, as host, port and key
inline QJsonObject loadAndSave(const QJsonObject &saved)
{
    QJsonObject out;
    for (const char *k : {"login", "desktop", "trusted", "held", "apps", "comeBack", "endAfter", "second"})
        if (saved.contains(QLatin1String(k))) out.insert(QLatin1String(k), saved.value(QLatin1String(k)));
    const QJsonObject relay = saved.value(QLatin1String("relay")).toObject();
    Relay r;
    const bool hasRelay = !relay.isEmpty() && checkRelay(relay, &r).isEmpty();
    out.insert(QStringLiteral("relay"), hasRelay ? QJsonObject{{"host", r.host}, {"port", r.port}, {"key", r.key}} : QJsonObject());
    return out;
}

}   // namespace remote0913
