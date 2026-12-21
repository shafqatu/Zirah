#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// What the kernel says by itself, so the desktop needn't look every few
// seconds: the charger coming or going and the battery's state
// ("power_supply"), the screen's brightness ("backlight"), and a network
// connection going up or down ("net"). Called with one of those words, once
// for a burst of them. The kernel's word only (nobody else can send on these
// sockets to an ordinary program unnoticed: the sender's port is checked).
#include <QObject>
#include <QSet>
#include <QSocketNotifier>
#include <QString>
#include <QTimer>

#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>
#include <functional>
#include <string_view>

namespace zirah
{
class KernelNews
{
public:
    KernelNews() = default;
    KernelNews(const KernelNews &) = delete;
    KernelNews &operator=(const KernelNews &) = delete;
    ~KernelNews()
    {
        if (m_devices >= 0) ::close(m_devices);
        if (m_links >= 0) ::close(m_links);
    }

    // False when a socket couldn't be opened: keep looking by yourself then
    bool start(QObject *owner, std::function<void(const QString &)> heard)
    {
        m_heard = std::move(heard);
        m_soon.setSingleShot(true);
        m_soon.setInterval(150);
        QObject::connect(&m_soon, &QTimer::timeout, owner, [this] {
            const QSet<QString> all = std::exchange(m_words, {});
            for (const QString &w : all) m_heard(w);
        });
        m_devices = open(NETLINK_KOBJECT_UEVENT, 1);
        m_links = open(NETLINK_ROUTE, RTMGRP_LINK | RTMGRP_IPV4_IFADDR);
        if (m_devices >= 0) {
            auto *n = new QSocketNotifier(m_devices, QSocketNotifier::Read, owner);
            QObject::connect(n, &QSocketNotifier::activated, owner, [this] {
                read(m_devices, [this](std::string_view message) {
                    // "change@/devices/…\0ACTION=change\0…\0SUBSYSTEM=power_supply\0…"
                    for (const char *what : {"power_supply", "backlight"}) {
                        const std::string line = std::string(1, '\0') + "SUBSYSTEM=" + what + std::string(1, '\0');
                        if (message.find(line) != std::string_view::npos) say(QString::fromLatin1(what));
                    }
                });
            });
        }
        if (m_links >= 0) {
            auto *n = new QSocketNotifier(m_links, QSocketNotifier::Read, owner);
            QObject::connect(n, &QSocketNotifier::activated, owner, [this] { read(m_links, [this](std::string_view) { say(QStringLiteral("net")); }); });
        }
        return m_devices >= 0 && m_links >= 0;
    }

private:
    static int open(int protocol, unsigned groups)
    {
        const int fd = ::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, protocol);
        if (fd < 0) return -1;
        sockaddr_nl a{};
        a.nl_family = AF_NETLINK;
        a.nl_groups = groups;
        if (::bind(fd, reinterpret_cast<sockaddr *>(&a), sizeof a) == 0) return fd;
        ::close(fd);
        return -1;
    }
    void read(int fd, const std::function<void(std::string_view)> &each)
    {
        char buf[16384];
        for (int i = 0; i < 64; ++i) {
            sockaddr_nl from{};
            socklen_t len = sizeof from;
            const ssize_t n = ::recvfrom(fd, buf, sizeof buf, MSG_DONTWAIT, reinterpret_cast<sockaddr *>(&from), &len);
            if (n < 0 && errno == ENOBUFS) { say(QStringLiteral("power_supply")); say(QStringLiteral("net")); continue; }   // some were lost: look
            if (n <= 0) return;
            if (from.nl_pid == 0) each(std::string_view(buf, size_t(n)));   // 0: the kernel
        }
    }
    void say(const QString &word)
    {
        m_words.insert(word);
        if (!m_soon.isActive()) m_soon.start();
    }

    int m_devices = -1, m_links = -1;
    QSet<QString> m_words;
    QTimer m_soon;
    std::function<void(const QString &)> m_heard;
};
}
