// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Looking up a gateway's name while the kill switch refuses names outside the
// tunnel: one question straight to the network's own names server, from a
// socket that carries the tunnel's mark. Only for names a gateway sends this
// computer on to; the VPN's own server was looked up before (vpn.cpp).
#include <QString>

#include <functional>

namespace vpnnames {
// An IPv4 address, else an IPv6 one, else ""
QString lookUp(const QString &name, const std::function<void(int)> &mark);
}
