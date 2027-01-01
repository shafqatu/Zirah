// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace linerules { struct Fence; }

// The firewall's moving parts (the fixed rules are /etc/nftables.conf)
namespace netfilter {

// Block all network: everything in and out stops, except this computer
// talking to itself. Kept in its own table, so the firewall's rules stay.
bool setOffline(bool on);
// The ports apps may accept connections on, on the network you're on now
bool setOpenPorts(const QList<quint16> &tcp, const QList<quint16> &udp);
// Tailscale: whether the tailnet may reach this computer, and what answers
// there then (tailnet_if, tailnet_tcp, tailnet_udp)
bool setTailnet(bool reach, const QList<quint16> &tcp, const QList<quint16> &udp);
// Zirah Remote for networks without UDP: TCP 443 to this computer goes to the
// line's own TCP port (remote_web, the nat prerouting chain), or doesn't
// (false and *missing: the firewall has no remote_web set, one from before
// 0.9.13; false alone: nft failed this time, so try again)
bool setRemoteWeb(bool on, bool *missing = nullptr);
// Zirah Remote's line, held in the kernel too, in this service's own table
// (inet zirah_line, linerules.h), written only through its own netlink
// socket (the table's owner): the table taken and made as Zirah has it, its
// sets' elements kept (first thing at start, and when a look finds it
// otherwise); only taken (each look: false when another program owns it);
// made again from nothing with these scopes and fence, in one go (when a
// set there has another type); the line's scopes, added to remote_line
// (never emptied first), or remote_line emptied and these put in again
// (gone ones taken out: linerules::rescopedScript); and where it may start
// connections (remote_line4, remote_line6, filled again). Each in one go:
// one scope nft can't take, and it takes none of them
// (whether libnftables, which writes it, could be loaded at all)
bool lineLibraryLoaded();
bool makeLineTable();
bool takeLineTable();
bool remakeLineTable(const QStringList &scopes, const linerules::Fence &fence);
bool addRemoteLineScopes(const QStringList &scopes);
bool setRemoteLineScopes(const QStringList &scopes);
bool setRemoteLineFence(const linerules::Fence &fence);
// Whether this scope (a path below /sys/fs/cgroup, there now) is in
// remote_line: nft asked for that element, by the cgroup's number, not by
// how it prints the set
bool remoteLineHas(const QString &scope);
// A chain of the line's table as nft lists it (text; empty if it isn't there)
QByteArray listLineChain(const QString &name);
// A set of the line's table as nft -j lists it (empty if it isn't there)
QByteArray listLineSet(const QString &name);
// The firewall's table's number (nft's handle: a new one each time the
// firewall is loaded again, as nftables.conf empties the whole ruleset
// first); -1 if it isn't there or nft didn't say
qint64 firewallTable();
// Cast: these screens may reach these ports, and only they (cast_peers)
bool setCastPeers(const QList<QPair<QString, quint16>> &peers);
// New connections from outside the firewall blocked since it started
qint64 blockedIn();
// Count each connection's bytes (/proc/net/nf_conntrack), for Network Monitor
void enableAccounting();
// Read /proc/net/nf_conntrack; one line per connection
QList<QByteArray> conntrack();

}   // namespace netfilter
