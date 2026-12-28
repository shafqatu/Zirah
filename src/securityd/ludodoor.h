#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Ludo's door (src/ludo, 0.9.11). /usr/bin/zirah-ludo listens on port 8150
// only while it hosts a game (TCP: the game for Zirah computers, over TLS,
// and the page phones play on; everyone is let in by the host's person) and
// while its Games nearby looks (UDP: what hosts say to find games on this
// network; a joiner only listens). The door opens on a network the person
// trusts; on another one only after "Open here for this game" (LudoHere), and
// only until that game's door closes (Ludo stops listening on TCP) or four
// hours pass, whichever is first, and only on the network it was opened on.
// Never to the tailnet: a game nearby is on this Wi-Fi. service.cpp checks
// that the listener really is Ludo (isLudoDoor: the program, not traced, no
// LD_*).
#include <QPair>
#include <QString>
#include <QtGlobal>

namespace zirah::ludodoor
{
constexpr quint16 kPort = 8150;
// The longest "Open here for this game" lasts, and the shortest
constexpr int kMaxHere = 4 * 3600;
constexpr int kMinHere = 60;

// Ludo's own port: TCP and UDP 8150, nothing else
inline bool isLudoPort(const QString &proto, quint16 port)
{
    return port == kPort && (proto == QLatin1String("tcp") || proto == QLatin1String("udp"));
}

// "Open here for this game": the network it's for, until when (seconds)
using Here = QPair<QString, qint64>;

// Whether Ludo's door opens on this network now: there is a network, and the
// person trusts it, or opened it here for this game (that same network, not
// yet run out)
inline bool opens(const QString &network, bool trusted, const Here &here, qint64 now)
{
    if (network.isEmpty() || network == QLatin1String("none")) return false;
    if (trusted) return true;
    return !here.first.isEmpty() && here.first == network && here.second > now;
}

// How long an "Open here for this game" may last, as asked
inline int hereSeconds(int asked) { return qBound(kMinHere, asked, kMaxHere); }

// Whether a grant stays: Ludo still hosts (listens on TCP) for that person,
// and it hasn't run out. A game that ended took its grant with it, so the
// next game asks again.
inline bool keep(const Here &here, bool hosting, qint64 now) { return hosting && here.second > now; }
} // namespace zirah::ludodoor
