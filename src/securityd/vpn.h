// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// VPNs (Control Panel › Network › VPN, the canvas board "VPN"): WireGuard
// set up by systemd-networkd, OpenVPN files run as ferrix-vpn@ID.service,
// every other kind as ferrix-vpn-run@ID.service (vpnrun/), one VPN on at a
// time, a kill switch and names (DNS) through the tunnel.
//
// - WireGuard: the tunnel is the kernel's (wireguard.ko); this writes
//   /run/systemd/network/60-ferrix-vpn.{netdev,network} and has networkd
//   reload. A VPN that carries everything routes through table 51820 with the
//   tunnel's own packets marked (FirewallMark), as wg-quick does. The private
//   key is /etc/ferrix/vpn/ID.key, readable by root and systemd-network only.
// - OpenVPN: the file is kept as given, less anything that would run a
//   program (up/down scripts, plugins…) or choose files; Ferrix adds its
//   own: the device name, the mark, the names script, and the management
//   socket through which the shell is asked for the sign-in.
// - Company gateways (Cisco AnyConnect, GlobalProtect, FortiGate, Ivanti, F5,
//   Juniper), IKEv2, L2TP with IPsec and SSTP: ferrix-vpn-run makes the
//   tunnel and speaks OpenVPN's management language, with a few words of its
//   own (vpnrun/runner.h), so they're watched the same way here.
// - Signing in on a web page (a company's own, Google's or Microsoft's): the
//   shell opens it in the person's browser; Ferrix's add-on there hands back
//   only what this service says it may, from the gateway's own pages
//   (webWatch). The kill switch steps aside while the page is open.
// - A VPN with many places (a provider's .zip): one VPN here, its files in
//   ID.places.json, and the one in use written out when it's chosen.
// - A sign-in the person asked to keep: ID.login, readable by root only,
//   like a VPN's keys, so a VPN can start before anyone has signed in.
// - Commands inside VPN files (WireGuard's PostUp and the like) never run.
// - Kill switch: the nftables table inet ferrix_vpn, checked before
//   OpenSnitch asks about an app. Outside the tunnel only the tunnel's own
//   packets (the mark), getting an address, and (if allowed) the local
//   network get out; names (DNS) outside the tunnel are refused.
// - Server names are looked up when there's still a way to (through
//   systemd-resolved) and remembered, so a VPN can start with the kill
//   switch already on.
// - Post-quantum keys for a WireGuard VPN (Rosenpass, rosenpass.h): per VPN,
//   off until turned on; its keys become the tunnel's pre-shared key.
// - An exit node (Tailscale, tailscale.h) carries everything too: only one of
//   them at a time (the service turns the other off), and the kill switch
//   covers an exit node as it does a VPN (setExitNode).
#include "rosenpass.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QStringList>

class Vpns : public QObject
{
    Q_OBJECT
public:
    explicit Vpns(QObject *parent = nullptr);
    void load();
    void start();
    void stop();   // securityd stopping: the tunnel stays as it is

    // Everything for Control Panel and the shell
    QJsonObject status() const;
    // What a file (or a QR code's text) would add, in plain words, without adding it
    QJsonObject read(const QString &text, const QString &fileName) const;
    // Adds it; "" or why not. id gets the new VPN's id.
    QString add(const QString &text, const QString &fileName, const QString &name, QString *id);
    // A key pair made here, for a VPN typed in: {token, public}
    QJsonObject newKey();
    // A WireGuard VPN typed in: {token, name, server, serverKey, address, dns, domains, routes: "all" | "a/b, c/d", keepalive, psk}
    QString create(const QJsonObject &o, QString *id);
    QString connectTo(const QString &id);
    void disconnect(bool byHand = true);
    QString remove(const QString &id);
    // name, killSwitch (never|drop|always), names, local, startWith ("" | "any" | a network id),
    // atStart: when this computer starts ("" as it was | "always" | "never")
    QString set(const QString &id, const QJsonObject &o);
    // The sign-in the shell was asked for: {user, password, code} or {cancel: true}
    void answer(const QString &askId, const QJsonObject &o);
    QString askId() const { return m_askId; }
    void askAgain();   // the question that's waiting, once more (its card was closed, or the desktop started again)
    // Signing in on a web page: what Ferrix's add-on in the browser may look
    // for ({host, cookies, headers}; {} for a sign-in that isn't waiting), and
    // what it found ({url, cookies, headers, page})
    QJsonObject webWatch(const QString &token);
    void webResult(const QString &token, const QJsonObject &o);
    // A VPN with many places: [{i, name, cc, city, host}], and choosing one
    QJsonArray places(const QString &id) const;
    QString place(const QString &id, int index);
    // Every couple of seconds; network = the network this computer is on (id)
    // Travel mode's "VPN first": on Wi-Fi without a password, nothing but a VPN's
    // tunnel goes out, whatever the VPN's own kill switch says, and it goes on by itself
    void setOpenFirst(bool on, bool openWifi);
    int wholeOnes() const;             // how many carry everything (0.0.0.0/0): the lock needs one
    void tick(const QString &network);
    bool blocking() const { return m_killOn; }
    QString tunnelIface() const;
    // The VPN on now carries everything (and its name)
    bool fullTunnelOn() const;
    QString activeName() const;

    // Post-quantum keys (Rosenpass) for a WireGuard VPN
    QString pqKeys(const QString &id, bool again);
    QByteArray pqPublic(const QString &id) const;
    QString pqPeer(const QString &id, const QByteArray &key);
    void pqRetry();

    // Tailscale's exit node: on, the local network still reachable, and
    // whether the kill switch holds traffic when it drops
    void setExitNode(bool on, bool local, bool kill);
    /** Whether the exit node answers: with its kill switch on, the internet is blocked only while it doesn't. */
    void setExitUp(bool up);

signals:
    void changed();
    void saveMe();
    void logged(const QString &kind, const QString &text);
    void ask(const QString &id, const QJsonObject &question);
    void askDone(const QString &id);
    // For the shell's notes: vpn-pq-stopped, vpn-pq-back
    void note(const QString &kind, const QJsonObject &what);
    // A VPN that carries everything is about to connect (an exit node gives way)
    void fullTunnelStarting(const QString &name);

private:
    struct Profile {
        QString id, name, kind;            // wireguard | openvpn | openconnect | ikev2 | l2tp | sstp
        QString server, endpointIp, proto; // host as written; its address last looked up; udp | tcp,
                                           // for openconnect: anyconnect | gp | fortinet | pulse | f5 | nc
        int port = 0;
        QString serverKey;                 // WireGuard: the server's public key
        QString ownKey;                    // WireGuard: this computer's public key (for the server's settings)
        bool psk = false;
        QStringList addresses, dns, domains, allowedIps;
        int keepalive = 0, mtu = 0;
        QString killSwitch = QStringLiteral("drop"), startWith, atStart;
        bool names = true, local = true, signIn = false, lastOn = false;
        QString challenge;                 // OpenVPN's static challenge, if it asks for a code
        // Post-quantum (Rosenpass, WireGuard only): on, plain | wait, where
        // the server's Rosenpass answers ("" = the VPN's server) and its address
        bool pq = false;
        QString pqMode = QStringLiteral("plain"), pqServer, pqIp;
        int pqPort = 9999;
        QStringList warnings;
        qint64 added = 0;
        // Company gateways and IKEv2: the page or realm in the address, the
        // server's and this computer's names for themselves, how to sign in
        // (eap | psk | cert | eap-tls), the group and user name last used, a
        // certificate trusted by hand, signing in on the gateway's own page
        QString path, identity, localId, auth, group, user, pin;
        bool web = false;
        QString provider;                  // who it's from, by the Control Panel's list
        int places = 0, place = -1;        // how many, and the one in use
        QString placeName, placeCc;
        bool run() const { return kind != QLatin1String("wireguard") && kind != QLatin1String("openvpn"); }
        bool all() const;                  // carries everything (0.0.0.0/0)
        QJsonObject toJson() const;
        static Profile fromJson(const QJsonObject &o);
    };
    struct Parsed {
        Profile p;
        QByteArray privateKey, presharedKey, ovpn;   // ovpn: the file, cleaned
        QByteArray p12, p12pass, ca, secret;         // a certificate with its key, its password, the server's authority, a shared key
        QString password;                            // given with the file or typed with the VPN
        QString error;
    };
    Parsed parse(const QString &text, const QString &fileName) const;
    Parsed parseWireGuard(const QString &text) const;
    Parsed parseOpenVpn(const QString &text) const;
    Parsed parseApple(const QString &text) const;        // .mobileconfig
    Parsed parseStrongSwan(const QString &text) const;   // .sswan
    QString keep(Parsed &r, QString *id);                // writes a read VPN away
    QString check(Parsed &r) const;
    QString usePlace(Profile &p, int index);
    QString createPlaces(const QJsonObject &o, QString *id);
    bool login(const QString &id, QString *user, QString *password) const;
    void askPerson(QJsonObject question);
    void askOver();
    QJsonObject describe(const Profile &p) const;
    Profile *find(const QString &id);
    const Profile *wholeOne() const;   // one that carries everything: the last used
    QString lookUp(const QString &host) const;   // the first address, through systemd-resolved
    QString bringUp(Profile &p);
    void bringDown();
    void applyKillSwitch();
    void readWireGuard();
    // Tunnels Ferrix didn't make (Tailscale, ZeroTier, NetBird, Nebula, other
    // WireGuard or OpenVPN): shown, never changed; the kill switch lets
    // them through
    void readOthers();
    void openManagement();
    void managementLine(const QByteArray &line);
    void sendManagement(const QByteArray &cmd);
    void setState(const QString &state, const QString &error = QString());
    Rosenpass::Choice pqChoice(const Profile &p) const;
    void startPq(Profile &p);
    void save();

    QList<Profile> m_list;
    QHash<QString, QPair<QByteArray, qint64>> m_keys;   // token → private key, made when
    QString m_active, m_state = QStringLiteral("off"), m_error;
    qint64 m_since = 0, m_lastHandshake = 0;
    qint64 m_rx = 0, m_tx = 0;
    QJsonArray m_rxHist, m_txHist;       // 20 samples, 30 seconds apart
    QJsonArray m_others;                 // other programs' tunnels: {iface, program, up, all, addresses, rx, tx}
    QStringList m_liveDns, m_liveDomains;  // the names servers the tunnel got (OpenVPN's are pushed when it connects)
    bool m_tailscale = false;
    qint64 m_histAt = 0, m_histRx = -1, m_histTx = -1;
    bool m_killOn = false, m_killPaused = false;
    QString m_killShape;                 // what the table holds now
    QString m_network, m_offOn;          // the network now; the one it was turned off on by hand
    QString m_lastUsed;                  // the VPN last turned on (Quick settings' tile)
    QLocalSocket m_mgmt;
    QByteArray m_mgmtBuf;
    QString m_askId;                     // the sign-in being asked
    bool m_wrong = false;                // the last sign-in wasn't accepted
    QJsonObject m_web;                   // the web page being signed in on: {token, host, cookies, headers}
    bool m_webOpen = false;              // the kill switch is aside for it
    bool m_webSeen = false;              // Ferrix's add-on in the browser is watching it
    bool m_signedOut = false;            // the person closed the sign-in card
    QJsonObject m_asked;                 // the question itself (a certificate's hash)
    QPair<QString, QString> m_typed;     // the sign-in to keep, once it's accepted
    QJsonObject m_keep;                  // the name, group and way in it was signed in with, kept once that worked
    bool m_keptGiven = false;            // the kept password was given this time
    int m_ticks = 0;
    void lookAgain(Profile *p);
    int m_lookedAt = 0;                  // the tick a fresh look at the server's address was asked for
    qint64 m_lookSince = 0;
    bool m_openFirst = false, m_openWifi = false;   // travelling, "VPN first"; on Wi-Fi without a password now
    Rosenpass m_pq;
    bool m_exitOn = false, m_exitLocal = true, m_exitKill = true;   // Tailscale's exit node
    bool m_exitUp = true, m_killForExit = false;                    // …it answers; the kill switch is on for it
};
