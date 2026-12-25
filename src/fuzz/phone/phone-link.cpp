// fuzz-phone-link: what a linked Android phone sends once it's in (KDE
// Connect protocol 8), all the way through the real engine
// (src/phone/engine): LanProvider's handshake, Link::readMore cutting the
// TLS stream into lines, Packet::parse, and Engine::packet with everything
// behind it (android.cpp: notifications, texts, calls, the clipboard, media,
// shares, the phone's names as vCards, pairing), then what the engine hands
// the desktop about it (Status, Cards, Threads, each Thread, Notifications,
// Calls).
//
// A fresh engine per input, in a folder of this program's own, with one
// linked phone in its settings (a made-up id and a certificate made with
// phone::Identity::make, kept as linking keeps it). The harness is that
// phone: it connects to the engine from 127.0.0.1 in this program's own
// network (fuzznet.h), says who it is, is TLS's server with its kept
// certificate (as protocol 8 has it), and then writes the input in pieces.
// No message key: the engine keeps messages in memory, as before the
// keyring answers. Payloads a packet announces are fetched from
// 127.0.0.1:<its port>, where nothing answers but the engine's own door.
//
// Input: one control byte, then the bytes the phone sends inside TLS.
//   bit 0      the harness sends the phone's full identity line first
//              (else the input's first line has to be it)
//   bit 1      the engine stops while the phone is still connected; else
//              the phone goes first (and the engine notices)
//   bits 2–7   how the bytes are cut into pieces (fuzznet::Pieces)
#include "fuzz/nearby/fuzznet.h"
#include "engine.h"
#include "identity.h"
#include "packet.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>

#include <cstdlib>

namespace
{
const QString kPhone = QStringLiteral("0f1e2d3c4b5a69788796a5b4c3d2e1f0");
phone::Engine::Paths g_paths;
QByteArray g_settings;
QSslConfiguration g_phoneTls;

QByteArray line(const QString &type, const QJsonObject &body)
{
    return QJsonDocument(QJsonObject{{"id", 1767000000000LL}, {"type", type}, {"body", body}}).toJson(QJsonDocument::Compact) + '\n';
}

QJsonValue ask(phone::Engine *e, const char *method, const QJsonArray &args = {})
{
    QString error;
    return e->call(QLatin1String(method), args, QStringLiteral("shell"), &error);
}
}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    fuzznet::isolate();
    fuzznet::app();
    const QString dir = fuzznet::tempDir("phone-link");
    g_paths.settings = dir + QStringLiteral("/phone.json");
    g_paths.data = dir + QStringLiteral("/data");
    g_paths.run = dir + QStringLiteral("/run");
    g_paths.shares = dir + QStringLiteral("/shares");
    // The computer's identity, made once (the engine loads it each time)
    phone::Identity me;
    if (!me.load(g_paths.data + QStringLiteral("/identity"))) std::abort();
    // The phone's
    QByteArray key, cert;
    if (!phone::Identity::make(kPhone, &key, &cert)) std::abort();
    g_phoneTls = QSslConfiguration::defaultConfiguration();
    g_phoneTls.setLocalCertificate(QSslCertificate(cert, QSsl::Pem));
    g_phoneTls.setPrivateKey(QSslKey(key, QSsl::Ec, QSsl::Pem));
    g_phoneTls.setPeerVerifyMode(QSslSocket::VerifyNone);
    g_phoneTls.setProtocol(QSsl::TlsV1_2OrLater);
    g_phoneTls.setCaCertificates({});   // (loading the system's for each handshake took ms)
    QJsonObject shares;
    for (const char *k : {"texts", "notifications", "names", "battery", "ring", "music", "clipboard", "calls", "files"}) shares.insert(QLatin1String(k), true);
    g_settings = QJsonDocument(QJsonObject{
        {"name", "Test computer"}, {"keep", "30days"},
        {"phones", QJsonArray{QJsonObject{{"id", kPhone}, {"kind", "android"}, {"name", "Test phone"}, {"model", "Pixel"},
                                          {"cert", QString::fromLatin1(cert)}, {"linkedAt", 1766000000000LL}, {"shares", shares},
                                          {"apps", QJsonObject{{"Quiet app", false}}}}}}}).toJson();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1 || size > (1 << 20)) return 0;
    const bool sayWho = data[0] & 1, stopFirst = data[0] & 2;
    fuzznet::Pieces pieces(data[0] >> 2);
    const char *in = reinterpret_cast<const char *>(data) + 1;
    const qint64 len = qint64(size - 1);

    // As linking left it (a packet may unlink the phone, which rewrites it)
    {
        QFile f(g_paths.settings);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) std::abort();
        f.write(g_settings);
    }
    auto *engine = new phone::Engine(g_paths);
    if (!engine->start()) std::abort();
    const int port = ask(engine, "Status").toObject().value(QLatin1String("port")).toInt();

    auto *ph = new QSslSocket;
    ph->setProxy(QNetworkProxy::NoProxy);
    ph->setSslConfiguration(g_phoneTls);
    QObject::connect(ph, &QSslSocket::sslErrors, ph, [ph] { ph->ignoreSslErrors(); });
    qint64 answered = 0;
    QObject::connect(ph, &QSslSocket::readyRead, ph, [ph, &answered] { answered += ph->readAll().size(); });
    ph->connectToHost(QHostAddress(QHostAddress::LocalHost), quint16(port));
    fuzznet::pumpUntil([ph] { return ph->state() == QAbstractSocket::ConnectedState || ph->state() == QAbstractSocket::UnconnectedState; }, 5000);
    if (ph->state() != QAbstractSocket::ConnectedState) std::abort();
    // Who it is, before TLS; then TLS, the phone as its server
    ph->write(line(QStringLiteral("kdeconnect.identity"), {{"deviceId", kPhone}, {"deviceName", "Test phone"}, {"protocolVersion", 8},
                                                          {"deviceType", "phone"}, {"tcpPort", 1716}}));
    ph->flush();
    ph->startServerEncryption();
    fuzznet::pumpUntil([ph] { return ph->isEncrypted() || ph->state() == QAbstractSocket::UnconnectedState; }, 5000);
    if (!ph->isEncrypted()) std::abort();   // the engine didn't take its own linked phone
    if (sayWho) {
        const QJsonArray caps{"kdeconnect.battery", "kdeconnect.clipboard", "kdeconnect.connectivity_report", "kdeconnect.contacts.response_vcards",
                              "kdeconnect.mpris", "kdeconnect.notification", "kdeconnect.share.request", "kdeconnect.sms.messages", "kdeconnect.telephony"};
        ph->write(line(QStringLiteral("kdeconnect.identity"), {{"deviceId", kPhone}, {"deviceName", "Test phone"}, {"deviceType", "phone"},
                                                              {"protocolVersion", 8}, {"incomingCapabilities", caps}, {"outgoingCapabilities", caps}}));
        ph->flush();
        fuzznet::settle(3);
    }
    qint64 off = 0;
    while (off < len && ph->state() == QAbstractSocket::ConnectedState) {
        const qint64 n = qint64(pieces.next(size_t(len - off)));
        ph->write(in + off, n);
        ph->flush();
        off += n;
        fuzznet::settle(2);
    }
    for (int quiet = 0, i = 0; i < 100 && quiet < 3 && ph->state() == QAbstractSocket::ConnectedState; ++i) {
        const qint64 before = answered;
        fuzznet::settle(1);
        quiet = answered == before ? quiet + 1 : 0;
    }

    // What the desktop is told about it
    auto out = [](const char *what, const QJsonValue &v) {
        const QByteArray j = v.isObject() ? QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact) : QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact);
        fuzznet::show(what, j);
    };
    out("Status", ask(engine, "Status"));
    out("Cards", ask(engine, "Cards"));
    out("LockCounts", ask(engine, "LockCounts"));
    for (const QJsonValue &t : ask(engine, "Threads", {kPhone}).toArray())
        out("Thread", ask(engine, "Thread", {kPhone, t.toObject().value(QLatin1String("id")).toString(), false}));
    out("Notifications", ask(engine, "Notifications", {kPhone}));
    out("Calls", ask(engine, "Calls", {kPhone}));

    if (stopFirst) {
        // The engine stops (the computer logs out) with the phone still there
        delete engine;
        fuzznet::settle(3);
        ph->abort();
        delete ph;
    } else {
        // The phone goes, the engine notices, then it stops
        ph->abort();
        fuzznet::settle(3);
        delete ph;
        delete engine;
    }
    fuzznet::settle(3);
    return 0;
}
