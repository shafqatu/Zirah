#include "channel.h"

#include "pb.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSslConfiguration>
#include <QtEndian>

namespace
{
constexpr int kMaxFrame = 64 * 1024;
constexpr int kPingMs = 5000;
constexpr int kSilenceMs = 15000;   // three PINGs unanswered and nothing else: the device is gone
constexpr int kProofMs = 8000;
}

CastChannel::CastChannel(QObject *parent)
    : QObject(parent)
{
    // Unique per link: the device keeps one connection per sender id
    m_senderId = QStringLiteral("sender-zirah-%1").arg(QRandomGenerator::system()->bounded(100000, 999999));

    // Cast devices show a self-signed TLS certificate made for the day; it is
    // what the device-auth signature vouches for, so TLS itself checks nothing
    QSslConfiguration conf = QSslConfiguration::defaultConfiguration();
    conf.setPeerVerifyMode(QSslSocket::VerifyNone);
    conf.setProtocol(QSsl::TlsV1_2OrLater);
    m_socket.setSslConfiguration(conf);
    connect(&m_socket, &QSslSocket::encrypted, this, &CastChannel::onEncrypted);
    connect(&m_socket, &QSslSocket::readyRead, this, &CastChannel::onReadyRead);
    connect(&m_socket, &QSslSocket::disconnected, this, [this] { fail(QStringLiteral("the TV closed the connection")); });
    connect(&m_socket, &QSslSocket::errorOccurred, this, [this](QAbstractSocket::SocketError e) {
        if (e == QAbstractSocket::RemoteHostClosedError) return;   // disconnected() says it
        fail(m_socket.errorString());
    });
    connect(&m_socket, &QSslSocket::sslErrors, this, [this](const QList<QSslError> &) { m_socket.ignoreSslErrors(); });

    m_ping.setInterval(kPingMs);
    connect(&m_ping, &QTimer::timeout, this, [this] {
        writeFrame(m_senderId, QStringLiteral("receiver-0"), castns::Heartbeat, R"({"type":"PING"})", false);
    });
    m_silence.setSingleShot(true);
    m_silence.setInterval(kSilenceMs);
    connect(&m_silence, &QTimer::timeout, this, [this] { fail(QStringLiteral("the TV stopped answering")); });
    m_proofTimer.setSingleShot(true);
    m_proofTimer.setInterval(kProofMs);
    connect(&m_proofTimer, &QTimer::timeout, this, [this] {
        deviceauth::Result r;
        r.why = QStringLiteral("it didn't answer the genuine-device check");
        finishProof(r);
    });
}

CastChannel::~CastChannel()
{
    // The socket first: closing it as a member would run fail() on members
    // already freed (the same fault as SpellClient's, 24 Dec 2026)
    m_socket.disconnect();
    m_socket.abort();
    for (auto &w : m_waiting) delete w.timer;
}

void CastChannel::open(const QHostAddress &address, quint16 port)
{
    m_address = address;
    m_state = Connecting;
    m_socket.connectToHostEncrypted(address.toString(), port);
    m_silence.start();
}

void CastChannel::close()
{
    if (m_state == Open)
        for (const QString &dest : std::as_const(m_connected))
            writeFrame(m_senderId, dest, castns::Connection, R"({"type":"CLOSE"})", false);
    m_socket.flush();
    m_state = Closed;
    m_ping.stop();
    m_silence.stop();
    m_proofTimer.stop();
    m_socket.disconnectFromHost();
}

QHostAddress CastChannel::localAddress() const
{
    return m_socket.localAddress();
}

void CastChannel::onEncrypted()
{
    const QSslCertificate cert = m_socket.peerCertificate();
    m_peerCert = cert.toDer();
    m_state = Proving;
    m_nonce = deviceauth::makeNonce();
    writeFrame(m_senderId, QStringLiteral("receiver-0"), castns::DeviceAuth, deviceauth::challenge(m_nonce), true);
    m_proofTimer.start();
}

void CastChannel::finishProof(const deviceauth::Result &r)
{
    if (m_state != Proving) return;
    m_proofTimer.stop();
    m_proof = r;
    if (!r.genuine) qInfo("cast: %s is not proven genuine: %s", qPrintable(m_address.toString()), qPrintable(r.why));
    else qInfo("cast: %s is a genuine Cast device (%s)%s", qPrintable(m_address.toString()), qPrintable(r.subject),
               r.audioOnly ? " , audio only" : "");
    m_state = Open;
    connectTo(QStringLiteral("receiver-0"));
    m_ping.start();
    emit opened();
}

void CastChannel::connectTo(const QString &destination)
{
    if (m_connected.contains(destination)) return;
    m_connected.append(destination);
    QJsonObject c{{"type", "CONNECT"}, {"origin", QJsonObject{}}, {"userAgent", "Zirah Cast"},
                  {"senderInfo", QJsonObject{{"sdkType", 2}, {"version", "1.0"}, {"browserVersion", "Zirah"}, {"platform", 4}, {"connectionType", 1}}}};
    writeFrame(m_senderId, destination, castns::Connection, QJsonDocument(c).toJson(QJsonDocument::Compact), false);
}

void CastChannel::send(const QString &destination, const QString &ns, QJsonObject message)
{
    if (m_state != Open) return;
    if (!message.contains(QLatin1String("requestId"))) message.insert(QStringLiteral("requestId"), m_nextRequest++);
    writeFrame(m_senderId, destination, ns, QJsonDocument(message).toJson(QJsonDocument::Compact), false);
}

void CastChannel::request(const QString &destination, const QString &ns, QJsonObject message, Reply reply, int timeoutMs)
{
    if (m_state != Open) {
        if (reply) reply({});
        return;
    }
    const qint64 id = m_nextRequest++;
    message.insert(QStringLiteral("requestId"), id);
    auto *timer = new QTimer(this);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, this, [this, id] {
        const Waiting w = m_waiting.take(id);
        if (w.timer) w.timer->deleteLater();
        if (w.reply) w.reply({});
    });
    timer->start(timeoutMs);
    m_waiting.insert(id, Waiting{std::move(reply), timer});
    writeFrame(m_senderId, destination, ns, QJsonDocument(message).toJson(QJsonDocument::Compact), false);
}

void CastChannel::writeFrame(const QString &source, const QString &destination, const QString &ns, const QByteArray &payload, bool binary)
{
    pb::Writer w;
    w.number(1, 0);   // CASTV2_1_0
    w.string(2, source);
    w.string(3, destination);
    w.string(4, ns);
    w.number(5, binary ? 1 : 0);
    w.bytes(binary ? 7 : 6, payload);
    const QByteArray &body = w.data();
    if (body.size() > kMaxFrame) {
        qWarning("cast: message on %s too long (%lld bytes), not sent", qPrintable(ns), qlonglong(body.size()));
        return;
    }
    char len[4];
    qToBigEndian(quint32(body.size()), len);
    m_socket.write(len, 4);
    m_socket.write(body);
}

void CastChannel::onReadyRead()
{
    m_buffer += m_socket.readAll();
    while (m_buffer.size() >= 4) {
        const quint32 len = qFromBigEndian<quint32>(m_buffer.constData());
        if (len > quint32(kMaxFrame)) {
            fail(QStringLiteral("the TV sent a message too large"));
            return;
        }
        if (m_buffer.size() < qsizetype(4 + len)) break;
        const QByteArray frame = m_buffer.mid(4, len);
        m_buffer.remove(0, 4 + len);
        onFrame(frame);
        if (m_state == Closed) return;
    }
}

void CastChannel::onFrame(const QByteArray &frame)
{
    m_silence.start();
    QList<pb::Field> f;
    if (!pb::parse(frame, f)) {
        fail(QStringLiteral("the TV sent something that isn't a Cast message"));
        return;
    }
    const pb::Field *src = pb::find(f, 2), *dst = pb::find(f, 3), *ns = pb::find(f, 4), *type = pb::find(f, 5);
    if (!src || !dst || !ns || !type) return;
    const QString source = QString::fromUtf8(src->bytes);
    const QString nspace = QString::fromUtf8(ns->bytes);
    const QString destination = QString::fromUtf8(dst->bytes);
    if (destination != m_senderId && destination != QLatin1String("*")) return;

    if (type->value == 1) {   // binary: only device auth uses it
        const pb::Field *bin = pb::find(f, 7);
        if (nspace == castns::DeviceAuth && m_state == Proving && bin)
            finishProof(deviceauth::verify(bin->bytes, m_nonce, m_peerCert, QDateTime::currentSecsSinceEpoch()));
        return;
    }
    const pb::Field *text = pb::find(f, 6);
    if (!text) return;
    QJsonParseError err;
    const QJsonObject body = QJsonDocument::fromJson(text->bytes, &err).object();
    if (err.error != QJsonParseError::NoError) return;

    if (nspace == castns::Heartbeat) {
        if (body.value(QLatin1String("type")).toString() == QLatin1String("PING"))
            writeFrame(m_senderId, source, castns::Heartbeat, R"({"type":"PONG"})", false);
        return;
    }
    if (nspace == castns::Connection && body.value(QLatin1String("type")).toString() == QLatin1String("CLOSE")) {
        m_connected.removeAll(source);
        if (source == QLatin1String("receiver-0")) {
            fail(QStringLiteral("the TV closed the connection"));
            return;
        }
        emit message(source, nspace, body);
        return;
    }
    const qint64 id = body.value(QLatin1String("requestId")).toInteger(-1);
    if (id > 0 && m_waiting.contains(id)) {
        const Waiting w = m_waiting.take(id);
        delete w.timer;
        if (w.reply) w.reply(body);
        // A status answer is also news (the session's state follows it)
        const QString t = body.value(QLatin1String("type")).toString();
        if (t == QLatin1String("RECEIVER_STATUS") || t == QLatin1String("MEDIA_STATUS")) emit message(source, nspace, body);
        return;
    }
    emit message(source, nspace, body);
}

void CastChannel::fail(const QString &why)
{
    if (m_state == Closed) return;
    m_state = Closed;
    m_ping.stop();
    m_silence.stop();
    m_proofTimer.stop();
    m_socket.abort();
    const auto waiting = std::exchange(m_waiting, {});
    for (const Waiting &w : waiting) {
        delete w.timer;
        if (w.reply) w.reply({});
    }
    emit closed(why);
}
