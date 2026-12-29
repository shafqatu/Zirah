#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// How strongly a Wi-Fi card hears the network it's connected to, in dBm
// (about -30 is very strong, -90 very weak; 0 when not known), as
// `iw dev wlan0 link` reads it: nl80211's list of the card's stations
// (NL80211_CMD_GET_STATION), which anyone may read. Two short questions to
// Linux over generic netlink, each given 250 ms at most, so the top bar can
// ask on its 5-second tick.
//
// Not /proc/net/wireless: that's Linux's old "wireless extensions". Linux
// warns at its first use ("`zirah-shell' uses wireless extensions which will
// stop working for Wi-Fi 7 hardware; use nl80211": the Acer's Console,
// 29 Dec 2026), and for Wi-Fi 7 cards (MLO) it no longer answers, so their
// bars would have stayed empty.
#include <QByteArray>
#include <QString>

#include <cstring>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <net/if.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace zirah::wifi
{
namespace detail
{
// An attribute: its header, the bytes, padding to 4
inline void put(QByteArray &to, quint16 type, const QByteArray &value)
{
    nlattr a{};
    a.nla_len = quint16(NLA_HDRLEN + value.size());
    a.nla_type = type;
    to.append(reinterpret_cast<const char *>(&a), sizeof a);
    to.append(value);
    to.append(QByteArray(NLA_ALIGN(a.nla_len) - a.nla_len, '\0'));
}

// Each attribute in p[0..n): f(type, bytes, length); stops at one that doesn't fit
template <typename F>
void each(const char *p, int n, F f)
{
    while (n >= int(NLA_HDRLEN)) {
        nlattr a{};
        std::memcpy(&a, p, sizeof a);
        if (a.nla_len < NLA_HDRLEN || int(a.nla_len) > n) return;
        f(a.nla_type & NLA_TYPE_MASK, p + NLA_HDRLEN, int(a.nla_len) - int(NLA_HDRLEN));
        const int step = int(NLA_ALIGN(a.nla_len));
        p += step;
        n -= step;
    }
}

class Genl
{
public:
    Genl() : m_fd(::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC)) {}
    ~Genl()
    {
        if (m_fd >= 0) ::close(m_fd);
    }
    Genl(const Genl &) = delete;
    Genl &operator=(const Genl &) = delete;
    bool ok() const { return m_fd >= 0; }

    // One request; f(attributes, length) for each answer. False on an error,
    // or when no full answer came within 250 ms.
    template <typename F>
    bool ask(quint16 family, quint8 cmd, const QByteArray &attrs, quint16 flags, F f)
    {
        const quint32 seq = ++m_seq;
        QByteArray msg(int(NLMSG_HDRLEN + GENL_HDRLEN), '\0');
        msg += attrs;
        nlmsghdr h{};
        h.nlmsg_len = quint32(msg.size());
        h.nlmsg_type = family;
        h.nlmsg_flags = quint16(NLM_F_REQUEST | flags);
        h.nlmsg_seq = seq;
        std::memcpy(msg.data(), &h, sizeof h);
        genlmsghdr g{};
        g.cmd = cmd;
        g.version = 1;
        std::memcpy(msg.data() + NLMSG_HDRLEN, &g, sizeof g);
        sockaddr_nl to{};
        to.nl_family = AF_NETLINK;
        if (::sendto(m_fd, msg.constData(), size_t(msg.size()), 0, reinterpret_cast<const sockaddr *>(&to), sizeof to) < 0) return false;
        alignas(nlmsghdr) char buf[32768];
        for (;;) {
            pollfd p{m_fd, POLLIN, 0};
            if (::poll(&p, 1, 250) <= 0) return false;
            const ssize_t got = ::recv(m_fd, buf, sizeof buf, 0);
            if (got <= 0) return false;
            int left = int(got);
            for (auto *m = reinterpret_cast<nlmsghdr *>(buf); NLMSG_OK(m, left); m = NLMSG_NEXT(m, left)) {
                if (m->nlmsg_seq != seq) continue;
                if (m->nlmsg_type == NLMSG_DONE) return true;
                if (m->nlmsg_type == NLMSG_ERROR) {
                    nlmsgerr e{};
                    if (m->nlmsg_len >= NLMSG_LENGTH(sizeof e)) std::memcpy(&e, NLMSG_DATA(m), sizeof e);
                    return e.error == 0;
                }
                if (m->nlmsg_len < NLMSG_HDRLEN + GENL_HDRLEN) continue;
                f(static_cast<const char *>(NLMSG_DATA(m)) + GENL_HDRLEN, int(m->nlmsg_len - NLMSG_HDRLEN - GENL_HDRLEN));
                if (!(m->nlmsg_flags & NLM_F_MULTI)) return true;
            }
        }
    }

private:
    int m_fd;
    quint32 m_seq = 0;
};

// A station's signal in dBm (its last frame's; else the average), 0 when it has none
inline int stationSignal(const char *info, int n)
{
    int last = 0, average = 0;
    each(info, n, [&](int type, const char *v, int len) {
        if (len < 1) return;
        const int dBm = int(static_cast<signed char>(v[0]));
        if (dBm >= 0 || dBm <= -120) return;
        if (type == NL80211_STA_INFO_SIGNAL) last = dBm;
        else if (type == NL80211_STA_INFO_SIGNAL_AVG) average = dBm;
    });
    return last ? last : average;
}

// The strongest signal in one NL80211_CMD_NEW_STATION answer: its station's,
// or its links' (a Wi-Fi 7 card's, where Linux gives them per link); 0 if none
inline int answerSignal(const char *p, int n)
{
    int best = 0;
    const auto take = [&best](int dBm) {
        if (dBm != 0 && (best == 0 || dBm > best)) best = dBm;
    };
    each(p, n, [&](int type, const char *v, int len) {
        if (type == NL80211_ATTR_STA_INFO) {
            take(stationSignal(v, len));
        } else if (type == NL80211_ATTR_MLO_LINKS) {
            each(v, len, [&](int, const char *link, int linkLen) {
                each(link, linkLen, [&](int t, const char *x, int l) {
                    if (t == NL80211_ATTR_STA_INFO) take(stationSignal(x, l));
                });
            });
        }
    });
    return best;
}
}

// The connected network's signal on `iface` (wlan0 …) in dBm, or 0. With
// several stations (a Wi-Fi 7 card's links), the strongest.
inline int signal(const QString &iface)
{
    const unsigned index = ::if_nametoindex(iface.toLocal8Bit().constData());
    if (index == 0) return 0;
    detail::Genl g;
    if (!g.ok()) return 0;
    // nl80211's number among the generic netlink families
    quint16 family = 0;
    QByteArray ask;
    detail::put(ask, CTRL_ATTR_FAMILY_NAME, QByteArray("nl80211", 8));   // with its NUL
    const bool named = g.ask(GENL_ID_CTRL, CTRL_CMD_GETFAMILY, ask, 0, [&](const char *p, int n) {
        detail::each(p, n, [&](int type, const char *v, int len) {
            if (type == CTRL_ATTR_FAMILY_ID && len >= 2) std::memcpy(&family, v, 2);
        });
    });
    if (!named || family == 0) return 0;
    int best = 0;
    QByteArray which;
    const quint32 i = index;
    detail::put(which, NL80211_ATTR_IFINDEX, QByteArray(reinterpret_cast<const char *>(&i), sizeof i));
    g.ask(family, NL80211_CMD_GET_STATION, which, NLM_F_DUMP, [&best](const char *p, int n) {
        const int dBm = detail::answerSignal(p, n);
        if (dBm != 0 && (best == 0 || dBm > best)) best = dBm;
    });
    return best;
}
}
