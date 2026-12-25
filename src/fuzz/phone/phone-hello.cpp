// fuzz-phone-hello: what anything on the network may send the phone link
// before any key is shown (src/phone/engine/lan.cpp, LanProvider): a UDP
// identity packet on port 1716 (udpReady), or the unencrypted identity
// line a phone sends first when it connects over TCP (incoming), read with
// Packet::parse (src/phone/core/packet.cpp).
//
// A fresh LanProvider per input (as the engine starts it: our identity,
// one linked phone by its kept certificate, maybe looking for new phones),
// in this program's own network (fuzznet.h), so a connection it makes to the
// port a packet names stays inside. A valid identity goes on to TLS; the
// rest of the input then meets the TLS handshake, which ends it.
//
// Input: one control byte, then the bytes sent.
//   bit 0      a UDP datagram (else a TCP connection to the port it listens on)
//   bit 1      someone is linking a phone (unknown phones are taken)
//   bit 2      the computer stops (the provider is deleted) while the phone
//              is still connected; else the phone goes first
//   bits 3–7   how TCP bytes are cut into pieces (fuzznet::Pieces)
#include "fuzz/nearby/fuzznet.h"
#include "identity.h"
#include "lan.h"
#include "packet.h"

#include <QHostAddress>
#include <QNetworkProxy>
#include <QTcpSocket>
#include <QUdpSocket>

#include <cstdlib>

namespace
{
// A made-up linked phone
const QString kPhone = QStringLiteral("0f1e2d3c4b5a69788796a5b4c3d2e1f0");
phone::Identity *g_me = nullptr;
QSslCertificate g_phoneCert;
}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    fuzznet::isolate();
    fuzznet::app();
    const QString dir = fuzznet::tempDir("phone-hello");
    g_me = new phone::Identity;
    if (!g_me->load(dir + QStringLiteral("/identity"))) std::abort();
    QByteArray key, cert;
    if (!phone::Identity::make(kPhone, &key, &cert)) std::abort();
    g_phoneCert = QSslCertificate(cert, QSsl::Pem);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1 || size > (64 << 10)) return 0;
    const bool udp = data[0] & 1, looking = data[0] & 2, stopFirst = data[0] & 4;
    fuzznet::Pieces pieces(data[0] >> 3);
    const char *in = reinterpret_cast<const char *>(data) + 1;
    const qint64 len = qint64(size - 1);

    auto *lan = new phone::LanProvider(g_me);
    lan->name = QStringLiteral("Zirah");
    lan->pinned = [](const QString &id) { return id == kPhone ? g_phoneCert : QSslCertificate(); };
    lan->isLinked = [](const QString &) { return false; };
    lan->identityFor = [](const QString &) { return QJsonObject{{"deviceName", "Test computer"}, {"deviceType", "desktop"}}; };
    lan->setLooking(looking);
    if (!lan->start()) std::abort();

    if (udp) {
        QUdpSocket out;
        out.writeDatagram(in, len, QHostAddress(QHostAddress::LocalHost), phone::kUdpPort);
        // Heard: it may connect to the port the packet named (inside this network)
        fuzznet::settle(6);
    } else {
        auto *s = new QTcpSocket;
        s->setProxy(QNetworkProxy::NoProxy);
        qint64 answered = 0;
        QByteArray answer;
        QObject::connect(s, &QTcpSocket::readyRead, s, [s, &answered, &answer] {
            const QByteArray b = s->readAll();
            answered += b.size();
            if (answer.size() < 4096) answer += b;
        });
        s->connectToHost(QHostAddress(QHostAddress::LocalHost), lan->tcpPort());
        fuzznet::pumpUntil([s] { return s->state() == QAbstractSocket::ConnectedState || s->state() == QAbstractSocket::UnconnectedState; }, 5000);
        if (s->state() != QAbstractSocket::ConnectedState) std::abort();
        qint64 off = 0;
        while (off < len && s->state() == QAbstractSocket::ConnectedState) {
            const qint64 n = qint64(pieces.next(size_t(len - off)));
            s->write(in + off, n);
            s->flush();
            off += n;
            fuzznet::settle(2);
        }
        for (int quiet = 0, i = 0; i < 100 && quiet < 3 && s->state() == QAbstractSocket::ConnectedState; ++i) {
            const qint64 before = answered;
            fuzznet::settle(1);
            quiet = answered == before ? quiet + 1 : 0;
        }
        fuzznet::show("the answer", answer);
        if (stopFirst) {
            delete lan;
            lan = nullptr;
            fuzznet::settle(2);
        }
        s->abort();
        delete s;
        fuzznet::settle(2);
    }
    delete lan;
    fuzznet::settle(2);
    return 0;
}
