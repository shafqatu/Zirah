#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// The network people nearby reach this computer on, with or without a way to
// the internet (0.9.13).
//
// Network() is the default route's network, known by its interface and its
// router ("wlan0/<the router's MAC>"): the networks a person trusts are
// those, and every door goes by it (remote access, Nearby Share, phone
// scanning, Zirah Phone, Help from a friend). It stays so. Without a default
// route there's no router to know a network by and it says "none": a home
// Wi-Fi whose router hands out no way out, a hotspot this computer makes
// with nothing behind it, a cable between two computers. Ludo's waiting room
// stayed shut there (0.9.13's check, 31 Dec 2026), yet a game nearby needs
// only an address on the same Wi-Fi or wire. LocalNetwork() is Network()
// when there is a default route, else the network choose() finds here, and
// Ludo's door goes by it (its rules as before, ludodoor.h: a network nobody
// trusted opens only after "Open here for this game", on that network only).
#include <QList>
#include <QPair>
#include <QString>
#include <QtGlobal>

namespace zirah::localnet
{
// One of the computer's links, as the kernel shows it
struct Link
{
    QString name;
    bool up = false;     // up, with a carrier (IFF_UP and IFF_RUNNING), not loopback or point-to-point
    bool card = false;   // a Wi-Fi or Ethernet card (a device behind it, ARPHRD_ETHER): not a bridge, VPN, tailnet or container's
    QList<QPair<quint32, int>> v4;   // its IPv4 addresses (host order) and their prefix lengths
};

// 169.254.x.x: an address the computer gave itself, with no DHCP server there
inline bool selfGiven(quint32 a) { return (a >> 16) == 0xA9FEu; }

// An address others on the link can reach: not 0.0.0.0, loopback, multicast or reserved
inline bool usable(quint32 a) { return a != 0 && (a >> 24) != 127 && (a >> 28) < 14; }

// The local network when there's no default route: the first card that's up
// with a usable address, one a DHCP server gave or set by hand before one the
// computer gave itself, as "<interface>/local-<network>-<prefix length>"
// ("wlan0/local-192.168.4.0-24"; never like Network()'s, so never a network
// someone trusted). With no router to tell them apart, another network on the
// same card with the same addresses is the same one to it. "" when there's none.
inline QString choose(const QList<Link> &links)
{
    for (const bool own : {false, true})
        for (const Link &l : links) {
            if (!l.up || !l.card || l.name.isEmpty()) continue;
            for (const auto &[a, prefix] : l.v4) {
                if (!usable(a) || selfGiven(a) != own || prefix < 1 || prefix > 31) continue;   // (a /32 has nobody beside it)
                const quint32 net = a & (~quint32(0) << (32 - prefix));
                return QStringLiteral("%1/local-%2.%3.%4.%5-%6").arg(l.name).arg(net >> 24).arg((net >> 16) & 0xff).arg((net >> 8) & 0xff).arg(net & 0xff).arg(prefix);
            }
        }
    return {};
}
} // namespace zirah::localnet
