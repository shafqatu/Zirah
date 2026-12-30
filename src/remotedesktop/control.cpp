#include "control.h"

#include <QJsonDocument>

#include <cerrno>
#include <cstring>
#include <sys/socket.h>

namespace zrd
{
bool Control::send(const char *kind, const QJsonObject &body)
{
    if (m_closed) return false;
    QByteArray packet(kind);
    packet += ' ';
    packet += QJsonDocument(body).toJson(QJsonDocument::Compact);
    const ssize_t n = ::send(m_fd, packet.constData(), size_t(packet.size()), MSG_NOSIGNAL);
    if (n < 0 && errno != EAGAIN) m_closed = true;
    return n == packet.size();
}

bool Control::receive(QByteArray &kind, QJsonObject &body)
{
    if (m_closed) return false;
    char buf[4096];
    const ssize_t n = recv(m_fd, buf, sizeof buf, MSG_DONTWAIT);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
        m_closed = true;
        return false;
    }
    if (n < 0) return false;
    const QByteArray packet(buf, n);
    const qsizetype space = packet.indexOf(' ');
    kind = space < 0 ? packet : packet.left(space);
    body = space < 0 ? QJsonObject() : QJsonDocument::fromJson(packet.mid(space + 1)).object();
    return true;
}
}
