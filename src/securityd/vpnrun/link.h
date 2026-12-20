// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The line between the two halves of ferrix-vpn-run: the one with the rights
// to make a tunnel (runner.cpp) and the one that talks to a company's gateway
// and has none (gateway.cpp). One JSON object per packet (SOCK_SEQPACKET),
// with a file descriptor along when one is handed over.
#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>

namespace vpnlink {

constexpr int kMax = 192 * 1024;

inline bool send(int sock, const QJsonObject &o, int fd = -1)
{
    const QByteArray data = QJsonDocument(o).toJson(QJsonDocument::Compact);
    if (data.size() > kMax) return false;
    iovec iov{const_cast<char *>(data.constData()), size_t(data.size())};
    msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};
    if (fd >= 0) {
        msg.msg_control = control;
        msg.msg_controllen = sizeof control;
        cmsghdr *c = CMSG_FIRSTHDR(&msg);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof(int));
        std::memcpy(CMSG_DATA(c), &fd, sizeof(int));
    }
    ssize_t n;
    do n = ::sendmsg(sock, &msg, MSG_NOSIGNAL); while (n < 0 && errno == EINTR);
    return n == data.size();
}

// 1: one read; 0: the other side is gone; -1: nothing now, or interrupted (errno)
inline int receive(int sock, QJsonObject *o, int *fd = nullptr, int flags = 0)
{
    QByteArray data(kMax, Qt::Uninitialized);
    iovec iov{data.data(), size_t(data.size())};
    msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};
    msg.msg_control = control;
    msg.msg_controllen = sizeof control;
    const ssize_t n = ::recvmsg(sock, &msg, flags | MSG_CMSG_CLOEXEC);
    if (n <= 0) return int(n);
    int got = -1;
    for (cmsghdr *c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c))
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS && c->cmsg_len >= CMSG_LEN(sizeof(int))) std::memcpy(&got, CMSG_DATA(c), sizeof(int));
    if (fd) *fd = got;
    else if (got >= 0) ::close(got);
    *o = QJsonDocument::fromJson(data.left(n)).object();
    return 1;
}

}   // namespace vpnlink
