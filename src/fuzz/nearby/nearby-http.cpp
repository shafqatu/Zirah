// fuzz-nearby-http: what another device sends to Nearby Share's door
// (src/nearby/httpserver.cpp, HttpServer and its HttpConnection): HTTP/1.1
// requests one after another on a kept-alive connection, bodies with
// Content-Length or chunked, read as the network hands them over.
//
// The real server listens with the real certificate setup
// (Identity::serverConfig, in this program's own network: fuzznet.h); a
// TLS client connects from 127.0.0.1 per input (with a device certificate
// or none) and writes the input in pieces. The requests are answered the
// way the engine does (src/nearby/engine.cpp onRequest): /register and
// /prepare-upload read their JSON body (64 KB, 4 MB) and parse it with
// protocol.cpp, /upload streams its body into a file-like sink with a
// limit, a prepare-upload is held unanswered (the person deciding) when the
// query says "hold".
//
// Input: one control byte, then the bytes sent.
//   bit 7      the client shows a device certificate
//   bits 0–6   how the bytes are cut into pieces (fuzznet::Pieces)
#include "fuzz/nearby/fuzznet.h"
#include "httpserver.h"
#include "identity.h"
#include "protocol.h"

#include <QBuffer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QPointer>
#include <QSslKey>
#include <QSslServer>
#include <QSslSocket>

#include <cstdlib>

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

namespace
{
Identity *g_me = nullptr;      // the computer's (the server's)
Identity *g_other = nullptr;   // the sending device's
HttpServer *g_server = nullptr;
quint16 g_port = 0;

QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }
QByteArray errorBody(const char *m) { return json(QJsonObject{{"message", QLatin1String(m)}}); }

void onRequest(HttpRequest *req)
{
    const QString api = QString::fromLatin1(localsend::kApi);
    if (!req->path.startsWith(api)) { req->respond(404, errorBody("Not found")); return; }
    const QString what = req->path.mid(api.size());
    QPointer<HttpRequest> r(req);
    if (req->method == "POST" && what == QLatin1String("register")) {
        req->readBody(64 * 1024, [r](const QByteArray &body) {
            if (!r) return;
            const localsend::DeviceInfo info = localsend::DeviceInfo::fromJson(QJsonDocument::fromJson(body).object());
            if (!info.valid()) { r->respond(400, errorBody("Bad request")); return; }
            r->respond(200, json(info.toJson(false)));
        });
    } else if (req->method == "POST" && what == QLatin1String("prepare-upload")) {
        req->readBody(4 << 20, [r](const QByteArray &body) {
            if (!r) return;
            const QJsonObject o = QJsonDocument::fromJson(body).object();
            const localsend::DeviceInfo info = localsend::DeviceInfo::fromJson(o.value(QLatin1String("info")).toObject());
            const QJsonObject files = o.value(QLatin1String("files")).toObject();
            if (!info.valid() || files.isEmpty() || files.size() > 2000) { r->respond(400, errorBody("Bad request")); return; }
            QJsonObject tokens;
            for (auto it = files.begin(); it != files.end(); ++it) {
                const localsend::FileOffer f = localsend::FileOffer::fromJson(it.value().toObject());
                if (f.size < 0) { r->respond(400, errorBody("Bad request")); return; }
                tokens.insert(f.id.isEmpty() ? it.key() : f.id, QStringLiteral("token"));
            }
            // The person hasn't answered yet: held, and the sender may go meanwhile
            if (r->query.hasQueryItem(QStringLiteral("hold"))) { r->hold(true); return; }
            r->respond(200, json(QJsonObject{{"sessionId", "session"}, {"files", tokens}}));
        });
    } else if (req->method == "POST" && what == QLatin1String("upload")) {
        // The engine's limit is the size the file was offered with
        bool ok = false;
        qint64 max = req->query.queryItemValue(QStringLiteral("size")).toLongLong(&ok);
        if (!ok || max < 0 || max > (1 << 20)) max = 4096;
        auto *sink = new QBuffer(req);
        sink->open(QIODevice::WriteOnly);
        req->streamBody(sink, max, [](qint64) {}, [r, sink, max](bool ok) {
            if (!r) return;
            if (!ok || sink->size() != max) { r->respond(400, errorBody("Incomplete")); return; }
            r->respond(200);
        });
    } else if (req->method == "POST" && what == QLatin1String("cancel")) {
        req->respond(req->query.hasQueryItem(QStringLiteral("sessionId")) ? 200 : 403);
    } else if (req->method == "GET" && what == QLatin1String("info")) {
        localsend::DeviceInfo me;
        me.alias = QStringLiteral("Test computer");
        me.fingerprint = g_me->fingerprint();
        me.deviceType = QStringLiteral("desktop");
        req->respond(200, json(me.toJson(false)));
    } else {
        req->respond(what == QLatin1String("prepare-download") ? 403 : 404, errorBody("Not available"));
    }
}

int connections()
{
    int n = 0;
    for (QObject *c : g_server->children()) n += qobject_cast<QSslServer *>(c) ? 0 : 1;
    return n;
}
}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    fuzznet::isolate();
    fuzznet::app();
    const QString dir = fuzznet::tempDir("nearby-http");
    g_me = new Identity;
    g_other = new Identity;
    if (!g_me->load(dir + QStringLiteral("/me")).isEmpty() || !g_other->load(dir + QStringLiteral("/other")).isEmpty()) std::abort();
    g_server = new HttpServer;
    g_server->onRequest = onRequest;
    // The real setup, without the system's authorities: nothing is checked
    // against them (QueryPeer), and loading them for each connection made
    // every handshake take 10 ms here. And an EC key instead of the RSA one
    // (3 ms a handshake): only TLS's speed differs, not what's read inside.
    QSslConfiguration config = g_me->serverConfig();
    config.setCaCertificates({});
    {
        EVP_PKEY *key = EVP_EC_gen("P-256");
        X509 *x = X509_new();
        X509_set_version(x, 2);
        ASN1_INTEGER_set(X509_get_serialNumber(x), 1);
        X509_gmtime_adj(X509_getm_notBefore(x), -3600);
        X509_gmtime_adj(X509_getm_notAfter(x), 3600L * 24 * 365);
        X509_set_pubkey(x, key);
        X509_NAME_add_entry_by_txt(X509_get_subject_name(x), "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char *>("LocalSend User"), -1, -1, 0);
        X509_set_issuer_name(x, X509_get_subject_name(x));
        X509_sign(x, key, EVP_sha256());
        BIO *kb = BIO_new(BIO_s_mem()), *cb = BIO_new(BIO_s_mem());
        PEM_write_bio_PrivateKey(kb, key, nullptr, nullptr, 0, nullptr, nullptr);
        PEM_write_bio_X509(cb, x);
        char *p = nullptr;
        const long kn = BIO_get_mem_data(kb, &p);
        config.setPrivateKey(QSslKey(QByteArray(p, int(kn)), QSsl::Ec));
        const long cn = BIO_get_mem_data(cb, &p);
        config.setLocalCertificate(QSslCertificate(QByteArray(p, int(cn))));
        BIO_free(kb);
        BIO_free(cb);
        X509_free(x);
        EVP_PKEY_free(key);
        if (config.privateKey().isNull() || config.localCertificate().isNull()) std::abort();
    }
    for (quint16 port : {localsend::kPort, quint16(43317), quint16(48317)}) {
        if (g_server->listen(config, port).isEmpty()) { g_port = port; break; }
    }
    if (!g_port) std::abort();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1 || size > (1 << 20)) return 0;
    const bool cert = data[0] & 0x80;
    fuzznet::Pieces pieces(data[0] & 0x7f);

    auto *client = new QSslSocket;
    client->setProxy(QNetworkProxy::NoProxy);
    QSslConfiguration c = cert ? g_other->clientConfig() : QSslConfiguration::defaultConfiguration();
    c.setPeerVerifyMode(QSslSocket::VerifyNone);
    c.setCaCertificates({});
    client->setSslConfiguration(c);
    qint64 answered = 0;
    QByteArray answer;
    QObject::connect(client, &QSslSocket::readyRead, client, [client, &answered, &answer] {
        const QByteArray b = client->readAll();
        answered += b.size();
        if (answer.size() < 4096) answer += b;
    });
    client->connectToHostEncrypted(QStringLiteral("127.0.0.1"), g_port);
    fuzznet::pumpUntil([client] { return client->isEncrypted() || client->state() == QAbstractSocket::UnconnectedState; }, 5000);
    if (!client->isEncrypted()) std::abort();   // the door didn't let a lone client in

    size_t off = 1;
    while (off < size && client->state() == QAbstractSocket::ConnectedState) {
        const size_t n = pieces.next(size - off);
        client->write(reinterpret_cast<const char *>(data) + off, qint64(n));
        client->flush();
        off += n;
        fuzznet::settle(2);
    }
    // Whatever is complete gets its answer; then the sender goes
    for (int quiet = 0, i = 0; i < 200 && quiet < 3 && client->state() == QAbstractSocket::ConnectedState; ++i) {
        const qint64 before = answered;
        fuzznet::settle(1);
        quiet = answered == before ? quiet + 1 : 0;
    }
    fuzznet::show("the answer", answer);
    client->abort();
    delete client;
    // The server notices and lets the connection go
    if (!fuzznet::pumpUntil([] { return connections() == 0; }, 5000)) std::abort();
    return 0;
}
