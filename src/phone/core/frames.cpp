#include "frames.h"

#include <QJsonDocument>
#include <QLocalSocket>

namespace phone
{
FrameLink::FrameLink(QLocalSocket *socket, QObject *parent) : QObject(parent), m_socket(socket)
{
    socket->setParent(this);
    connect(socket, &QLocalSocket::readyRead, this, &FrameLink::readMore);
    connect(socket, &QLocalSocket::disconnected, this, &FrameLink::closed);
    if (socket->bytesAvailable()) readMore();
}

bool FrameLink::connected() const { return m_socket && m_socket->state() == QLocalSocket::ConnectedState; }

void FrameLink::send(const QJsonObject &frame)
{
    if (!connected()) return;
    const QByteArray body = QJsonDocument(frame).toJson(QJsonDocument::Compact);
    if (body.size() > kMaxFrame) { qWarning("zirah-phone: a frame too big to send (%lld bytes)", qlonglong(body.size())); return; }
    const quint32 n = quint32(body.size());
    const char head[4] = {char(n >> 24), char(n >> 16), char(n >> 8), char(n)};
    m_socket->write(head, 4);
    m_socket->write(body);
}

void FrameLink::readMore()
{
    if (!m_socket) return;
    m_buf.append(m_socket->readAll());
    while (m_buf.size() >= 4) {
        const auto *u = reinterpret_cast<const unsigned char *>(m_buf.constData());
        const quint32 n = (quint32(u[0]) << 24) | (quint32(u[1]) << 16) | (quint32(u[2]) << 8) | quint32(u[3]);
        if (n > quint32(kMaxFrame)) {
            qWarning("zirah-phone: the other half sent a frame too big; closing");
            m_buf.clear();
            m_socket->abort();
            return;
        }
        if (m_buf.size() < 4 + qsizetype(n)) return;
        const QJsonDocument doc = QJsonDocument::fromJson(m_buf.mid(4, n));
        m_buf.remove(0, 4 + n);
        if (doc.isObject()) emit frame(doc.object());
    }
}
}
