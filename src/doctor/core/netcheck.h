// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  Internet, sound and printers (board DoctorAround › Internet): Doctor walks
    the chain link by link, stops where it breaks, and says which one is stuck.

      link      /sys/class/net/IFACE (wireless/, carrier, operstate), nl80211 (the signal:
                src/common/wifisignal.h; tests give a /proc/net/wireless),
                /run/zirah-net/network.json (the network's name, from the security service)
      router    the default route's gateway (/proc/net/route, /proc/net/ipv6_route), and
                whether it answers: its ARP entry (/proc/net/arp), a knock on port 53 or 80
      internet  a knock on a well-known address by number (no name needed)
      names     the system's resolver (systemd-resolved) asked for zirah.org
      VPN       Security1.Net() "vpn", when one is in use

    The knocking and the asking are app/internet.cpp's (a worker thread, only
    while the page shows or the check-up runs); here are the reading and the
    verdict, so tests feed made-up files and answers. Sound and printers are
    read the same way: what AudioControl lists, what `lpstat` prints.
*/
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace doctor::net
{
// ---- reading ----------------------------------------------------------------------------

struct Route
{
    QString iface, gateway;   // gateway "192.168.1.1" or "fe80::1"; "" for a route with none (a point-to-point link)
    int metric = 0;
    bool found = false;
};
/** "0101A8C0" (as /proc/net/route writes it) → "192.168.1.1" */
QString hexIp(const QString &hex);
/** The default IPv4 route with the lowest metric, from /proc/net/route. */
Route defaultRoute(const QString &routeText);
/** The default IPv6 route, from /proc/net/ipv6_route. */
Route defaultRoute6(const QString &routeText);
/** The router's hardware address from /proc/net/arp when its entry is complete; "" otherwise. */
QString macFor(const QString &arpText, const QString &ip);
/** A Wi-Fi card's signal in dBm from /proc/net/wireless text (the tests' made-up root); 0 when not known. */
int wifiSignal(const QString &wirelessText, const QString &iface);
/** "strong" "good" "weak" "very weak" */
QString signalWords(int dBm);

struct Link
{
    QString iface;
    QString kind = QStringLiteral("none");   // wifi | cable | none
    bool up = false;                         // operstate up (Wi-Fi: joined a network)
    bool carrier = false;                    // a cable: something's at its other end
    QString name;                            // the network's name (Wi-Fi), from the security service
    bool metered = false;
    int signal = 0;                          // dBm
};
/** The computer's link to the network under `root`: the default route's card, else the first
 *  real card that's up (Wi-Fi before cable), else the first real card at all. Tunnels, bridges,
 *  containers' and VMs' cards are left out. `networkJson` is /run/zirah-net/network.json's text. */
Link readLink(const QString &root, const QString &routeIface, const QByteArray &networkJson);

// ---- the verdict ------------------------------------------------------------------------

struct Probe
{
    int state = -1;           // -1 not tried, 0 no answer, 1 answered
    int ms = -1;
    QString where;            // what was asked ("192.168.1.1:53", "zirah.org")
    QString why;              // what came back when it failed
};
struct Facts
{
    Link link;
    QString gateway, gatewayMac;
    Probe router, internet, names;
    QStringList addresses;    // what the name came back as
    // The VPN, from the security service: off on connecting trying signin blocked …
    bool serviceAnswered = false;
    QString vpnState = QStringLiteral("off");
    QString vpnName, vpnError;
    bool vpnBlocked = false;  // its kill switch holds everything back
    // The app firewall at Strict asks even about Zirah's own programs, Doctor's knocks too
    bool strict = false;
};

struct Node
{
    QString key, icon, name, note;
    QString tone;             // ok | warn | bad | none (not checked, or not in use)
};
struct Verdict
{
    QList<Node> nodes;        // this computer, Wi-Fi or cable, router, VPN (when in use), internet, names, websites
    QString stuck;            // the node where it breaks, "" when all answer
    QString tone, title, text;
    QStringList lines;        // what was asked and what came back, as shown in small type
    QString action, button;   // where it's put right, when somewhere is
};
Verdict judge(const Facts &facts);
QVariantList nodes(const Verdict &v);
/** The check-up's finding (a broken link), or nothing when the internet works. */
QVariantList findings(const Verdict &v);
QVariantList fine(const Verdict &v);
/** The home page's tile: { tone, toneText, foot, chain: [{icon, ok}], line }; ok is true, false or
 *  null (not checked yet). */
QVariantMap glance(const Verdict &v);

// ---- sound ------------------------------------------------------------------------------

/** AudioControl's outputs and inputs ([{name, desc, current, volume, muted}]) in words:
 *  { tone, pill, text, mic, micMuted, output, volume, muted } */
QVariantMap soundWords(const QVariantList &outputs, const QVariantList &inputs);

// ---- printers ---------------------------------------------------------------------------

struct Printer
{
    QString queue, name;      // "Hall_printer", "Hall printer"
    QString state;            // idle | printing | paused
    QString since;            // as lpstat says it
    QString reason;           // the line under a paused one
    bool isDefault = false;
    int jobs = 0;
};
/** `LC_ALL=C lpstat -p -d` and `lpstat -o` */
QList<Printer> readPrinters(const QString &lpstatP, const QString &lpstatO);
/** { tone, pill, text, name, printers: [{name, state, jobs, isDefault}] }; tone none with no printer */
QVariantMap printerWords(const QList<Printer> &printers);
QVariantList printerFindings(const QList<Printer> &printers);
}
