// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The half of ferrix-vpn-run that talks to a company's gateway (Cisco
// AnyConnect, GlobalProtect, FortiGate, Ivanti/Pulse, F5, Juniper), through
// libopenconnect. It runs as the user ferrix-vpn, with no rights: what the
// gateway sends is read here, and everything that needs rights (the tunnel,
// its routes, marking a connection as the tunnel's own) is asked of the other
// half over `sock` (link.h).
int runGateway(int sock);
