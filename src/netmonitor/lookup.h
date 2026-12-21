#pragma once
// What Network Monitor works out by itself, on this computer only. Nothing
// here is ever looked up online:
//  - an address's country, from the tor-geoipdb lists the image copies to
//    /usr/share/zirah/geoip/geoip{,6} (or Debian's /usr/share/tor/geoip{,6});
//  - a country's English name and rough place, from the time zone tables
//    (iso3166.tab; the average of the country's zones in zone.tab);
//  - this computer's place, from its time zone (zone1970.tab, zone.tab);
//  - the company and service behind a site name, from Zirah's own list
//    (data/services.json);
//  - what a port is for, in plain words.
// Places are in the dotted map's units: 760 x 344.8, Miller projection, 78N..56S
// (the same as the design's board and data/world-dots.json).
#include <QPointF>
#include <QString>

namespace netmon
{
constexpr double kMapWidth = 760.0;
constexpr double kMapHeight = 344.8;

/** A latitude and longitude on the dotted map. */
QPointF project(double lat, double lon);

/** "NL"; "" when unknown (or the lists are missing); kThisNetwork for private,
 *  loopback, link-local and multicast addresses. Thread-safe; the lists are
 *  read the first time they're needed. */
inline const QString kThisNetwork = QStringLiteral("LAN");
QString countryOf(const QString &ip);

struct Place
{
    bool known = false;
    QString code;
    QString name;    // in English, as iso3166.tab writes it
    QPointF at;      // on the map
};
/** A country's name and place. */
Place country(const QString &code);
/** This computer's place, from its time zone; not known for UTC and the like. */
Place home();

struct Service
{
    bool known = false;
    QString company;
    QString service;
    QString what;    // a phrase that follows the service's name: "Google’s service for …"
    QString use;     // optional: what the app did with it, %1 = the app's name
};
/** The well-known service a host name belongs to (its own name or a parent domain's). */
Service serviceOf(const QString &host);

/** What a port is for: "secure web", "names (DNS)", "port 5222". */
QString portKind(int port);
/** Whether traffic on this port is encrypted (TLS, SSH, QUIC). */
bool portSecure(int port);

/** Sizes and rates as the design writes them: 0, 2 KB, 2.1 MB, 18 MB, 1.5 GB. */
QString size(double bytes);
QString rate(double bytesPerSecond);
}
