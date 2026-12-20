// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The tunnel of a VPN that ferrix-vpn-run runs: its address, what goes
// through it, and its names. The same way for every kind, and the same as a
// WireGuard VPN's (vpn.cpp): table 51820 holds what the tunnel carries, and
// everything without the tunnel's own mark asks that table first.
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace tunnel {

inline const QString kIface = QStringLiteral("tunfx");   // vpn.cpp's kTunIf
constexpr int kMark = 0x5846;                            // vpn.cpp's kMark
constexpr int kTable = 51820;                            // vpn.cpp's kTable

struct Settings {
    QStringList addresses;                 // a/b
    QStringList dns, domains, splitDomains;
    QStringList includes, excludes;        // a/b; no includes: everything
    int mtu = 0;
    bool all() const;
};

// "" or why not. names: give the tunnel its names servers
QString apply(const Settings &s, bool names);
void undo();          // everything apply() did; the interface too
int openTun();        // a new tunfx; the descriptor, or -1

// The server's own words are never trusted to be what they should be
bool isNet(const QString &s);             // an address or a/b
QString cidr(const QString &address, const QString &mask);
bool isDomain(const QString &s);

}   // namespace tunnel
