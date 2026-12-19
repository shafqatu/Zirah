// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Help from a friend, the person's settings: ~/.config/ferrix/friend.json
// (CONTRACT.md, "Files"). Read by the desktop, the windows and Control Panel ›
// Sharing, which changes it. What's missing or can't be right has the default.
#include <QString>

namespace friendhelp
{
// Magic Wormhole's public mailbox server, as Debian's magic-wormhole 0.18.0 has
// it (there is no wss address; what passes through is sealed by itself)
inline const QString kMeeting = QStringLiteral("ws://relay.magic-wormhole.io:4000/v1");
// Tells a computer its own internet address (STUN)
inline const QString kFinder = QStringLiteral("stun.cloudflare.com:3478");
// The page with which somebody without Ferrix helps in a browser (website/help.html). Empty as
// long as it isn't published with a meeting point it can reach: then nothing speaks of it. It has
// to use the same meeting point as kMeeting
inline const QString kPage = QString();
// The door for the same network, TCP and UDP (src/securityd knows it too)
constexpr int kPort = 53319;

struct Settings {
    bool apart = true;          // help between two homes
    QString meeting = kMeeting; // where the two computers find each other
    QString finder = kFinder;
    QString page = kPage;       // where a friend without Ferrix helps, or ""
    QString name;               // what the other one reads; the account's name if none was set
};

Settings load();
bool save(const Settings &s);
QString settingsPath();
/** "" or why it can't be a meeting point's address. */
bool goodMeeting(const QString &address);
bool goodFinder(const QString &address);
bool goodPage(const QString &address);
/** The account's own name ("Anna Kern"), at most 40 letters. */
QString accountName();
}
