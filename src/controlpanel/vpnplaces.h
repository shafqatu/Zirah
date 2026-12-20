// SPDX-License-Identifier: GPL-3.0-or-later
// Where a provider's servers are, as their files' names say it ("us-nyc-wg-301.conf",
// "my_expressvpn_germany_-_frankfurt_udp.ovpn"), and what those files have in common.
// The countries and cities are the time zones' (/usr/share/zoneinfo).
#pragma once
#include <QHash>
#include <QString>
#include <QStringList>

namespace places {
struct Spot { double lat = 0, lon = 0; };
struct World
{
    QHash<QString, QString> countries;          // us → United States
    QHash<QString, QString> byName;             // unitedstates → us
    QHash<QString, Spot> cities;                // us/newyork → where
    QHash<QString, Spot> middle;                // us → its first zone's
};

const World &world();
QString squeeze(const QString &s);              // "New York" → newyork

// "us-nyc-wg-301" → us, New York; both empty when the name says nothing
void whereIs(const QString &name, QString *cc, QString *city);
// A file's lines: what every place shares (with @@0, @@1… where they differ), and this one's own
void takeApart(const QString &text, QString *common, QStringList *own);
}
