// SPDX-License-Identifier: GPL-3.0-or-later
#include "link.h"
#include "identity.h"

#include <QDateTime>
#include <QSslSocket>

namespace ludo
{
namespace
{
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }
constexpr int kQuietMs = 15000;           // the host says something every 4 s
constexpr int kComeBackMs = 10 * 60000;   // how long we keep trying after dropping off
} // namespace

Link::Link(Identity *identity, QObject *parent)
    : QObject(parent)
    , m_identity(identity)
{
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &Link::open);
    connect(&m_beat, &QTimer::timeout, this, [this] {
        if (m_socket && m_socket->isEncrypted() && nowMs() - m_heard > kQuietMs) {
            m_socket->abort();   // the Wi-Fi went; gone() tries again
            return;
        }
        if (m_socket && m_socket->isEncrypted()) send({{"t", "ping"}});
    });
}

Link::~Link()
{
    const QSignalBlocker quiet(this);
    if (m_socket) m_socket->abort();
}

QString Link::address() const
{
    return m_address.isNull() ? QString() : m_address.toString() + u':' + QString::number(m_port);
}

void Link::connectTo(const QHostAddress &address, quint16 port, const QString &fingerprint)
{
    m_address = address;
    m_port = port;
    m_fingerprint = fingerprint.toUpper();
    m_hello = {};
    m_room = m_state = {};
    m_says = {};
    m_you = -1;
    m_lostAt = 0;
    setStatus(QStringLiteral("connecting"));
    open();
}

void Link::open()
{
    if (m_socket) {
        m_socket->disconnect(this);
        m_socket->abort();
        m_socket->deleteLater();
    }
    m_frames = FrameReader();
    m_socket = new QSslSocket(this);
    m_socket->setSslConfiguration(m_identity->clientConfig());
    connect(m_socket, &QSslSocket::encrypted, this, [this] {
        const QString fp = Identity::fingerprintOf(m_socket->peerCertificate());
        if (fp.isEmpty() || (!m_fingerprint.isEmpty() && fp != m_fingerprint)) {
            // Not the computer that announced the game (or not the one we met first)
            m_socket->abort();
            setStatus(QStringLiteral("failed"), QStringLiteral("wrong"));
            return;
        }
        m_fingerprint = fp;
        m_heard = nowMs();
        m_beat.start(4000);
    });
    connect(m_socket, &QSslSocket::readyRead, this, &Link::read);
    connect(m_socket, &QSslSocket::disconnected, this, &Link::gone);
    connect(m_socket, &QSslSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        if (m_socket && m_socket->state() != QAbstractSocket::ConnectedState) gone();
    });
    m_socket->connectToHostEncrypted(m_address.toString(), m_port, QString());
}

void Link::gone()
{
    m_beat.stop();
    if (m_status == QLatin1String("failed") || m_status == QLatin1String("no") || m_status == QLatin1String("closed")) return;
    if (m_status == QLatin1String("in") || m_status == QLatin1String("lost")) {
        if (!m_lostAt) m_lostAt = nowMs();
        if (nowMs() - m_lostAt > kComeBackMs) {
            setStatus(QStringLiteral("closed"), QStringLiteral("lost"));
            return;
        }
        if (m_status != QLatin1String("lost")) setStatus(QStringLiteral("lost"));
        if (!m_retry.isActive()) m_retry.start(3000);
        return;
    }
    setStatus(QStringLiteral("failed"), m_status == QLatin1String("connecting") ? QStringLiteral("reach") : QStringLiteral("dropped"));
}

void Link::read()
{
    const QList<QJsonObject> messages = m_frames.feed(m_socket->readAll());
    if (m_frames.failed()) {
        m_socket->abort();
        return;
    }
    m_heard = nowMs();
    for (const QJsonObject &m : messages) {
        const QString t = m.value(QLatin1String("t")).toString();
        if (t == QLatin1String("ping")) {
            send({{"t", "pong"}});
        } else if (t == QLatin1String("room")) {
            m_room = m.value(QLatin1String("room")).toObject();
            m_hostName = cleanName(m_room.value(QLatin1String("name")).toString());
            if (!m_hello.isEmpty() && (m_status == QLatin1String("lost") || m_status == QLatin1String("in"))) {
                send(m_hello);   // back after dropping off: the host knows our certificate
            } else if (m_status == QLatin1String("connecting")) {
                setStatus(QStringLiteral("room"));
            } else {
                emit changed();
            }
        } else if (t == QLatin1String("asking")) {
            setStatus(QStringLiteral("asking"));
        } else if (t == QLatin1String("in")) {
            m_you = m.value(QLatin1String("you")).toInt(-1);
            m_lostAt = 0;
            setStatus(QStringLiteral("in"));
        } else if (t == QLatin1String("state")) {
            m_state = m.value(QLatin1String("state")).toObject();
            m_says = m.value(QLatin1String("says")).toArray();
            m_you = m.value(QLatin1String("you")).toInt(m_you);
            if (m_status != QLatin1String("in")) setStatus(QStringLiteral("in"));
            else emit changed();
        } else if (t == QLatin1String("no")) {
            setStatus(QStringLiteral("no"), m.value(QLatin1String("why")).toString());
        } else if (t == QLatin1String("closed")) {
            setStatus(QStringLiteral("closed"), QStringLiteral("host"));
        }
    }
}

void Link::ask(const QString &name, int seat, const QString &code, const QString &device)
{
    m_hello = {{"t", "hello"}, {"v", kVersion}, {"name", cleanName(name)}, {"seat", seat}, {"device", cleanName(device)}};
    if (!code.trimmed().isEmpty()) m_hello.insert(QStringLiteral("code"), code.trimmed().toUpper());
    send(m_hello);
}

void Link::leave()
{
    m_retry.stop();
    if (m_socket && m_socket->isEncrypted()) {
        send({{"t", "bye"}});
        m_socket->disconnectFromHost();
    }
    setStatus(QStringLiteral("closed"), QStringLiteral("left"));
}

void Link::send(const QJsonObject &m)
{
    if (m_socket && m_socket->isEncrypted()) m_socket->write(frame(m));
}

void Link::setStatus(const QString &s, const QString &why)
{
    m_status = s;
    m_why = why;
    emit changed();
}
} // namespace ludo
