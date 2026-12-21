// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QString>
// zirah-vpn-run --probe ADDRESS: which kind of VPN answers there. Run by
// Control Panel as the person (Add a VPN › Work or school), never by the
// system. It asks what each kind's own program asks first, signs in
// nowhere, and prints one line of JSON:
// {host, ip, port, path, found: [{kind, proto, web}], certOk, certWhy, error}
int runProbe(const QString &address);

// zirah-vpn-run --reach URL: whether a page's site answers from this network
// (a provider's page in Add a VPN, before the person goes looking there). It
// opens an encrypted connection as a browser would, signs in nowhere, reads
// nothing, and prints {host, ok, step, ms}. step says where it stopped:
// "address" (not an https address), "name" (no such name), "connect"
// (nothing answered), "secure" (the connection was cut or never finished:
// some networks block sites by name this way), "cert" (whatever answered
// isn't that site), "" when it answered.
int runReach(const QString &url);

// How far servers are: their names on standard input, "name milliseconds" back
int runPing();
