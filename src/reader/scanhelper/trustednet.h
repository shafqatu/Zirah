// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHostAddress>
#include <QObject>
#include <QString>

#include <functional>

// The network this computer is on, as Zirah's security service sees it
// (org.zirah.Security's Network(): {id, name, trusted}). The person marks a
// network as trusted in Control Panel › Network; the service keeps that list
// (src/securityd/remote.h) and opens phone scanning's port only there, so the
// helper asks the same service rather than deciding for itself.
struct NetworkInfo {
    QString error;          // "" when the service answered
    QString id, name;       // "wlan0/aa:bb:…", "Home"; id "none" when not on any network
    bool trusted = false;
    QHostAddress address;   // this computer's address on it (IPv4 when it has one)
};

namespace trustednet {

// Asks without waiting; then() runs on the caller's thread, unless context is gone
void ask(QObject *context, const std::function<void(const NetworkInfo &)> &then);

// This computer's address on the interface a network id names ("iface/…")
QHostAddress addressOn(const QString &networkId);

// What the phone's page calls this computer: "Alex’s computer", from the
// person's own name, or the computer's name when there's none
QString computerName();

}   // namespace trustednet
