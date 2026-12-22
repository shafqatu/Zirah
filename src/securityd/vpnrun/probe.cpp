// SPDX-License-Identifier: GPL-3.0-or-later
#include "probe.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkCookie>
#include <QNetworkReply>
#include <QSslError>
#include <QSslSocket>
#include <QTimer>
#include <QUdpSocket>
#include <QUrl>

#include <cstdio>
#include <functional>
#include <sys/random.h>

namespace {

struct Probe : QObject {
    QNetworkAccessManager net;
    QUrl base;
    QHostAddress ip;
    QJsonArray found;
    QStringList kinds;
    QString certWhy;
    bool tls = false, certOk = true;
    int open = 0;

    void add(const char *kind, const char *proto, bool web = false)
    {
        const QString k = QLatin1String(kind) + u'/' + QLatin1String(proto);
        if (kinds.contains(k)) return;
        kinds << k;
        found << QJsonObject{{"kind", QLatin1String(kind)}, {"proto", QLatin1String(proto)}, {"web", web}};
    }
    void done() { if (--open == 0) QCoreApplication::exit(0); }

    void ask(const QString &path, const QByteArray &post, const QList<std::pair<QByteArray, QByteArray>> &headers,
             const std::function<void(QNetworkReply *, const QByteArray &)> &look)
    {
        ++open;
        QUrl u = base;
        u.setPath(path.section(u'?', 0, 0));
        if (path.contains(u'?')) u.setQuery(path.section(u'?', 1));
        QNetworkRequest r(u);
        r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        r.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
        r.setTransferTimeout(7000);
        r.setHeader(QNetworkRequest::UserAgentHeader, QByteArray("Open AnyConnect VPN Agent v9.12"));
        for (const auto &[k, v] : headers) r.setRawHeader(k, v);
        QNetworkReply *reply = post.isEmpty() ? net.get(r) : net.post(r, post);
        connect(reply, &QNetworkReply::encrypted, this, [this] { tls = true; });
        connect(reply, &QNetworkReply::sslErrors, this, [this, reply](const QList<QSslError> &errors) {
            tls = true;
            certOk = false;
            if (!errors.isEmpty()) certWhy = errors.first().errorString();
            reply->ignoreSslErrors();   // only to see which kind it is; nothing of the person's is sent
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, look] {
            look(reply, reply->isOpen() ? reply->read(64 * 1024) : QByteArray());
            reply->deleteLater();
            done();
        });
    }

    // SSTP's own first words, which aren't quite HTTP
    void sstp()
    {
        ++open;
        auto *s = new QSslSocket(this);
        auto *limit = new QTimer(s);
        limit->setSingleShot(true);
        const auto finish = [this, s] { if (s->property("done").toBool()) return; s->setProperty("done", true); s->abort(); s->deleteLater(); done(); };
        connect(limit, &QTimer::timeout, this, finish);
        connect(s, &QSslSocket::sslErrors, s, [s] { s->ignoreSslErrors(); });
        connect(s, &QSslSocket::errorOccurred, this, finish);
        connect(s, &QSslSocket::encrypted, this, [this, s] {
            s->write("SSTP_DUPLEX_POST /sra_{BA195980-CD49-458b-9E23-C84EE0ADCD75}/ HTTP/1.1\r\nHost: " + base.host().toUtf8()
                     + "\r\nContent-Length: 18446744073709551615\r\nSSTPCORRELATIONID: {7BD1F0C9-6D34-4E5B-9C9E-0B5C5C5C5C5C}\r\n\r\n");
        });
        connect(s, &QSslSocket::readyRead, this, [this, s, finish] {
            const QByteArray a = s->peek(4096);
            if (!a.contains("\r\n\r\n")) return;
            if (a.startsWith("HTTP/1.1 200") && a.contains("18446744073709551615")) add("sstp", "");
            finish();
        });
        limit->start(7000);
        s->connectToHostEncrypted(ip.toString(), quint16(base.port(443)), base.host());
    }

    // IKEv2 and IKEv1: a first packet each; whatever comes back with our own
    // number in it is an answer, a refusal too
    void ike()
    {
        ++open;
        auto *u = new QUdpSocket(this);
        u->bind(QHostAddress(ip.protocol() == QAbstractSocket::IPv6Protocol ? QHostAddress::AnyIPv6 : QHostAddress::AnyIPv4), 0);
        QByteArray spi(8, '\0');
        if (::getrandom(spi.data(), spi.size(), 0) != spi.size()) spi = "zirahvp";
        const auto be16 = [](int v) { QByteArray b; b += char(v >> 8); b += char(v & 0xff); return b; };
        const auto be32 = [&be16](quint32 v) { return be16(int(v >> 16)) + be16(int(v & 0xffff)); };
        // IKE_SA_INIT: one proposal (AES-CBC-256, SHA-256, MODP-2048), a key and a nonce
        const auto transform = [&be16](bool last, int type, int id, bool bits = false) {
            const QByteArray attr = bits ? be16(0x800e) + be16(256) : QByteArray();
            return QByteArray(1, last ? 0 : 3) + '\0' + be16(8 + attr.size()) + char(type) + '\0' + be16(id) + attr;
        };
        const QByteArray transforms = transform(false, 1, 12, true) + transform(false, 2, 5) + transform(false, 3, 12) + transform(true, 4, 14);
        const QByteArray proposal = QByteArray(2, '\0') + be16(8 + transforms.size()) + char(1) + char(1) + '\0' + char(4) + transforms;
        QByteArray key(256, '\x5a'), nonce(32, '\x33');
        const QByteArray sa = QByteArray(1, 34) + '\0' + be16(4 + proposal.size()) + proposal;
        const QByteArray ke = QByteArray(1, 40) + '\0' + be16(8 + key.size()) + be16(14) + be16(0) + key;
        const QByteArray no = QByteArray(2, '\0') + be16(4 + nonce.size()) + nonce;
        const QByteArray body = sa + ke + no;
        const QByteArray v2 = spi + QByteArray(8, '\0') + char(33) + char(0x20) + char(34) + char(0x08) + be32(0) + be32(quint32(28 + body.size())) + body;
        // IKEv1 main mode: 3DES/AES, SHA-1, shared key, MODP-1024
        const QByteArray attrs = be16(0x8001) + be16(7) + be16(0x800e) + be16(256) + be16(0x8002) + be16(2) + be16(0x8003) + be16(1) + be16(0x8004) + be16(2) + be16(0x800b) + be16(1) + be16(0x800c) + be16(3600);
        const QByteArray t1 = QByteArray(2, '\0') + be16(8 + attrs.size()) + char(1) + char(1) + be16(0) + attrs;
        const QByteArray p1 = QByteArray(2, '\0') + be16(8 + t1.size()) + char(1) + char(1) + '\0' + char(1) + t1;
        const QByteArray b1 = QByteArray(2, '\0') + be16(12 + p1.size()) + be32(1) + be32(1) + p1;
        QByteArray spi1 = spi;
        spi1[0] = char(spi1[0] ^ 0x55);
        const QByteArray v1 = spi1 + QByteArray(8, '\0') + char(1) + char(0x10) + char(2) + '\0' + be32(0) + be32(quint32(28 + b1.size())) + b1;
        connect(u, &QUdpSocket::readyRead, this, [this, u, spi, spi1] {
            while (u->hasPendingDatagrams()) {
                QByteArray d(int(u->pendingDatagramSize()), Qt::Uninitialized);
                u->readDatagram(d.data(), d.size());
                if (d.size() < 28) continue;
                if (d.startsWith(spi) && uchar(d[17]) == 0x20) add("ikev2", "");
                // (a server that only refuses IKEv1 says so with an information packet)
                if (d.startsWith(spi1) && uchar(d[17]) == 0x10 && uchar(d[18]) == 2) add("l2tp", "");
            }
        });
        const auto send = [this, u, v1, v2] { u->writeDatagram(v2, ip, 500); u->writeDatagram(v1, ip, 500); };
        send();
        QTimer::singleShot(1500, u, send);
        QTimer::singleShot(4000, this, [this, u] { u->deleteLater(); done(); });
    }

    void start()
    {
        // Cisco AnyConnect (and ocserv)
        ask(QStringLiteral("/"), "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<config-auth client=\"vpn\" type=\"init\" aggregate-auth-version=\"2\"><version who=\"vpn\">v9.12</version>"
                                  "<device-id>linux-64</device-id><group-access>" + base.toEncoded() + "</group-access></config-auth>\n",
            {{"X-Aggregate-Auth", "1"}, {"X-Transcend-Version", "1"}, {"Content-Type", "application/xml; charset=utf-8"}}, [this](QNetworkReply *r, const QByteArray &b) {
                if (b.contains("<config-auth") || r->hasRawHeader("X-Aggregate-Auth")) add("openconnect", "anyconnect", b.contains("single-sign-on"));
            });
        ask(QStringLiteral("/+CSCOE+/logon.html"), {}, {}, [this](QNetworkReply *r, const QByteArray &b) {
            if (b.contains("CSCOE") || r->rawHeader("Set-Cookie").contains("webvpn")) add("openconnect", "anyconnect");
        });
        for (const char *p : {"/global-protect/prelogin.esp", "/ssl-vpn/prelogin.esp"})
            ask(QLatin1String(p) + QStringLiteral("?tmp=tmp&clientVer=4100&clientos=Linux"), {}, {}, [this](QNetworkReply *, const QByteArray &b) {
                if (b.contains("<prelogin-response>")) add("openconnect", "gp", b.contains("<saml-auth-method>"));
            });
        ask(QStringLiteral("/remote/login?lang=en"), {}, {}, [this](QNetworkReply *r, const QByteArray &b) {
            if (b.contains("/remote/logincheck") || b.contains("fgt_lang") || b.contains("/remote/saml/start") || r->rawHeader("Set-Cookie").contains("SVPNCOOKIE"))
                add("openconnect", "fortinet", b.contains("saml"));
        });
        ask(QStringLiteral("/dana-na/"), {}, {}, [this](QNetworkReply *r, const QByteArray &b) {
            if (r->rawHeader("Location").contains("/dana-na/auth") || b.contains("/dana-na/auth") || r->rawHeader("Set-Cookie").contains("DSSIGNIN")) add("openconnect", "pulse");
        });
        ask(QStringLiteral("/"), {}, {}, [this](QNetworkReply *r, const QByteArray &b) {
            const QByteArray server = r->rawHeader("Server");
            if (r->rawHeader("Location").contains("/my.policy") || r->rawHeader("Set-Cookie").contains("MRHSession") || server.contains("BigIP")) add("openconnect", "f5");
            if (server.contains("OpenVPN-AS") || b.contains("openvpn_sess") || r->rawHeader("Set-Cookie").contains("openvpn_sess")) add("openvpn-as", "");
        });
        sstp();
        ike();
        QTimer::singleShot(12000, this, [] { QCoreApplication::exit(0); });
    }
};

}   // namespace

int runProbe(const QString &address)
{
    QString a = address.trimmed();
    if (!a.contains(QLatin1String("://"))) a.prepend(QLatin1String("https://"));
    const QUrl u(a, QUrl::StrictMode);
    Probe p;
    QJsonObject out;
    if (!u.isValid() || u.host().isEmpty()) {
        out.insert(QStringLiteral("error"), QStringLiteral("address"));
    } else {
        p.base.setScheme(QStringLiteral("https"));
        p.base.setHost(u.host());
        if (u.port() > 0) p.base.setPort(u.port());
        out.insert(QStringLiteral("host"), p.base.host());
        out.insert(QStringLiteral("port"), u.port(443));
        out.insert(QStringLiteral("path"), u.path().mid(1));
        const QHostInfo info = QHostInfo::fromName(p.base.host());
        for (const QHostAddress &h : info.addresses())
            if (p.ip.isNull() || (p.ip.protocol() == QAbstractSocket::IPv6Protocol && h.protocol() == QAbstractSocket::IPv4Protocol)) p.ip = h;
        if (p.ip.isNull()) out.insert(QStringLiteral("error"), QStringLiteral("name"));
        else { out.insert(QStringLiteral("ip"), p.ip.toString()); p.start(); QCoreApplication::exec(); }
    }
    out.insert(QStringLiteral("found"), p.found);
    out.insert(QStringLiteral("tls"), p.tls);
    out.insert(QStringLiteral("certOk"), p.certOk);
    out.insert(QStringLiteral("certWhy"), p.certWhy);
    std::printf("%s\n", QJsonDocument(out).toJson(QJsonDocument::Compact).constData());
    return 0;
}

// ---- Whether a page's site answers --------------------------------------------------------

int runReach(const QString &url)
{
    const QUrl u(url.trimmed(), QUrl::StrictMode);
    QJsonObject out;
    const auto done = [&out](const QString &step, qint64 ms) {
        out.insert(QStringLiteral("ok"), step.isEmpty());
        out.insert(QStringLiteral("step"), step);
        if (ms >= 0) out.insert(QStringLiteral("ms"), ms);
        std::printf("%s\n", QJsonDocument(out).toJson(QJsonDocument::Compact).constData());
        return 0;
    };
    if (!u.isValid() || u.scheme() != QLatin1String("https") || u.host().isEmpty()) return done(QStringLiteral("address"), -1);
    out.insert(QStringLiteral("host"), u.host());
    QElapsedTimer clock;
    clock.start();
    QSslSocket s;
    QString step = QStringLiteral("connect");
    bool over = false;
    QTimer limit;
    limit.setSingleShot(true);
    const auto finish = [&](const QString &why) {
        if (over) return;
        over = true;
        step = why;
        QCoreApplication::quit();
    };
    // (connected, then nothing: cut or held after the name was seen)
    QObject::connect(&s, &QAbstractSocket::connected, &s, [&step] { step = QStringLiteral("secure"); });
    QObject::connect(&s, &QSslSocket::encrypted, &s, [&] { finish(QString()); });
    QObject::connect(&s, &QSslSocket::sslErrors, &s, [&](const QList<QSslError> &) { finish(QStringLiteral("cert")); });
    QObject::connect(&s, &QAbstractSocket::errorOccurred, &s, [&](QAbstractSocket::SocketError e) {
        // (a certificate that isn't the site's can end the handshake without sslErrors first)
        finish(e == QAbstractSocket::HostNotFoundError ? QStringLiteral("name")
               : !s.sslHandshakeErrors().isEmpty() ? QStringLiteral("cert") : step);
    });
    QObject::connect(&limit, &QTimer::timeout, &s, [&] { finish(step); });
    limit.start(8000);
    s.connectToHostEncrypted(u.host(), quint16(u.port(443)), u.host());
    if (!over) QCoreApplication::exec();
    s.abort();
    return done(step, step.isEmpty() ? clock.elapsed() : -1);
}

// ---- How far away -------------------------------------------------------------------------
//
// Names on standard input, one a line; "name milliseconds" back for each that
// answers: a ping (Linux lets everyone send those), or how long a connection to
// port 443 takes to be accepted or refused where pings are dropped.

namespace {
double answerTime(const sockaddr_storage &to, socklen_t len)
{
    using Clock = std::chrono::steady_clock;
    const auto since = [](Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); };
    double best = -1;
    const bool six = to.ss_family == AF_INET6;
    if (const int s = ::socket(to.ss_family, SOCK_DGRAM | SOCK_CLOEXEC, six ? int(IPPROTO_ICMPV6) : int(IPPROTO_ICMP)); s >= 0) {
        for (int i = 0; i < 2; ++i) {
            unsigned char echo[16] = {static_cast<unsigned char>(six ? 128 : 8), 0, 0, 0, 0, 0, 0, static_cast<unsigned char>(i + 1)};
            // (the kernel fills in the number and the checksum)
            const auto t = Clock::now();
            if (::sendto(s, echo, sizeof echo, 0, reinterpret_cast<const sockaddr *>(&to), len) < 0) break;
            pollfd p{s, POLLIN, 0};
            if (::poll(&p, 1, 1200) != 1) break;
            unsigned char in[64];
            if (::recv(s, in, sizeof in, 0) < 8) break;
            const double ms = since(t);
            if (best < 0 || ms < best) best = ms;
        }
        ::close(s);
    }
    if (best >= 0) return best;
    const int s = ::socket(to.ss_family, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (s < 0) return -1;
    const auto t = Clock::now();
    ::connect(s, reinterpret_cast<const sockaddr *>(&to), len);
    pollfd p{s, POLLOUT, 0};
    if (::poll(&p, 1, 1200) == 1) {
        int e = 0;
        socklen_t n = sizeof e;
        ::getsockopt(s, SOL_SOCKET, SO_ERROR, &e, &n);
        if (e == 0 || e == ECONNREFUSED) best = since(t);
    }
    ::close(s);
    return best;
}
}   // namespace

int runPing()
{
    std::vector<std::string> names;
    for (std::string l; std::getline(std::cin, l) && names.size() < 400;)
        if (!l.empty() && l.size() < 254 && l.find(' ') == std::string::npos) names.push_back(l);
    std::atomic<size_t> next{0};
    std::mutex out;
    const auto work = [&] {
        for (size_t i; (i = next++) < names.size();) {
            addrinfo want{}, *a = nullptr;
            want.ai_socktype = SOCK_STREAM;
            if (::getaddrinfo(names[i].c_str(), "443", &want, &a) != 0 || !a) continue;
            sockaddr_storage to{};
            std::memcpy(&to, a->ai_addr, a->ai_addrlen);
            const socklen_t len = a->ai_addrlen;
            ::freeaddrinfo(a);
            const double ms = answerTime(to, len);
            if (ms < 0) continue;
            const std::lock_guard lock(out);
            std::printf("%s %.1f\n", names[i].c_str(), ms);
            std::fflush(stdout);
        }
    };
    std::vector<std::thread> pool;
    for (size_t i = 0; i < std::min<size_t>(24, names.size()); ++i) pool.emplace_back(work);
    for (std::thread &t : pool) t.join();
    return 0;
}
