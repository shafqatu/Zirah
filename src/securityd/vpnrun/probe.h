// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QString>
// ferrix-vpn-run --probe ADDRESS: which kind of VPN answers there. Run by
// Control Panel as the person (Add a VPN › Work or school), never by the
// system. It asks what each kind's own program asks first, signs in
// nowhere, and prints one line of JSON:
// {host, ip, port, path, found: [{kind, proto, web}], certOk, certWhy, error}
int runProbe(const QString &address);

// How far servers are: their names on standard input, "name milliseconds" back
int runPing();
