// SPDX-License-Identifier: GPL-3.0-or-later
#include "names.h"

#include <QFile>
#include <QHostAddress>
#include <QStringList>
#include <QUrl>

#include <poll.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>

namespace vpnnames {

namespace {

QStringList servers()
{
    QFile f(QStringLiteral("/run/systemd/resolve/resolv.conf"));
    QStringList out;
    if (!f.open(QIODevice::ReadOnly)) return out;
    for (const QByteArray &line : f.read(16384).split('\n'))
        if (line.startsWith("nameserver ")) out << QString::fromLatin1(line.mid(11).trimmed());
    return out.mid(0, 3);
}

QByteArray question(quint16 id, const QByteArray &name, quint16 type)
{
    QByteArray q;
    const auto put = [&q](quint16 v) { q += char(v >> 8); q += char(v & 0xff); };
    put(id); put(0x0100); put(1); put(0); put(0); put(0);
    for (const QByteArray &label : name.split('.')) {
        if (label.isEmpty() || label.size() > 63) return {};
        q += char(label.size());
        q += label;
    }
    q += '\0';
    put(type); put(1);
    return q;
}

// Over a name in an answer: labels, or a pointer (which ends it)
int skipName(const QByteArray &m, int at)
{
    while (at < m.size()) {
        const uchar n = uchar(m[at]);
        if (n == 0) return at + 1;
        if ((n & 0xc0) == 0xc0) return at + 2;
        at += n + 1;
    }
    return m.size();
}

QString answer(const QByteArray &m, quint16 id, quint16 type)
{
    const auto word = [&m](int at) { return at + 1 < m.size() ? quint16(uchar(m[at]) << 8 | uchar(m[at + 1])) : quint16(0); };
    if (m.size() < 12 || word(0) != id || !(uchar(m[2]) & 0x80) || (uchar(m[3]) & 0x0f)) return {};
    int at = 12;
    for (int i = 0; i < word(4); ++i) at = skipName(m, at) + 4;
    for (int i = 0; i < word(6) && at < m.size(); ++i) {
        at = skipName(m, at);
        const quint16 t = word(at), len = word(at + 8);
        at += 10;
        if (at + len > m.size()) return {};
        if (t == type && type == 1 && len == 4)
            return QStringLiteral("%1.%2.%3.%4").arg(uchar(m[at])).arg(uchar(m[at + 1])).arg(uchar(m[at + 2])).arg(uchar(m[at + 3]));
        if (t == type && type == 28 && len == 16) return QHostAddress(reinterpret_cast<const quint8 *>(m.constData() + at)).toString();
        at += len;
    }
    return {};
}

QString ask(const QString &server, const QByteArray &name, quint16 type, const std::function<void(int)> &mark)
{
    const QHostAddress a(server);
    const bool six = a.protocol() == QAbstractSocket::IPv6Protocol;
    const int s = ::socket(six ? AF_INET6 : AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (s < 0) return {};
    mark(s);
    int r;
    if (six) {
        sockaddr_in6 to{};
        to.sin6_family = AF_INET6;
        to.sin6_port = htons(53);
        const Q_IPV6ADDR v = a.toIPv6Address();
        std::copy(v.c, v.c + 16, to.sin6_addr.s6_addr);
        r = ::connect(s, reinterpret_cast<sockaddr *>(&to), sizeof to);
    } else {
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(53);
        to.sin_addr.s_addr = htonl(a.toIPv4Address());
        r = ::connect(s, reinterpret_cast<sockaddr *>(&to), sizeof to);
    }
    quint16 id = 0;
    QString found;
    if (r == 0 && ::getrandom(&id, sizeof id, 0) == sizeof id) {
        const QByteArray q = question(id, name, type);
        if (!q.isEmpty() && ::send(s, q.constData(), q.size(), MSG_NOSIGNAL) == q.size()) {
            pollfd p{s, POLLIN, 0};
            if (::poll(&p, 1, 2000) == 1) {
                QByteArray m(4096, Qt::Uninitialized);
                const ssize_t n = ::recv(s, m.data(), m.size(), 0);
                if (n > 0) found = answer(m.left(n), id, type);
            }
        }
    }
    ::close(s);
    return found;
}

}   // namespace

QString lookUp(const QString &name, const std::function<void(int)> &mark)
{
    if (!QHostAddress(name).isNull()) return name;
    const QByteArray ace = QUrl::toAce(name);
    if (ace.isEmpty() || ace.size() > 253) return {};
    for (const quint16 type : {quint16(1), quint16(28)})
        for (const QString &server : servers()) {
            const QString ip = ask(server, ace, type, mark);
            if (!ip.isEmpty()) return ip;
        }
    return {};
}

}   // namespace vpnnames
