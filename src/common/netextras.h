#pragma once
// VPNs, the hotspot and metered networks, for Control Panel › Network, Quick
// settings and the top bar (the canvas boards "VPN", "Hotspot" and "Metered
// networks"). All of it is run by Ferrix's security service
// (org.ferrix.Security on the system bus, src/securityd: vpn.h, hotspot.h,
// netuse.h); this is its face for QML, as the singleton NetExtras.
//
//   vpn:     {state: off|connecting|signin|on|trying|failed|blocked, active, error, since,
//             handshakeAgo, rx, tx, rxHist[20], txHist[20] (30 s steps), killSwitch, blocked,
//             iface, asking, lastUsed (the VPN last turned on), liveDns[], liveDomains[] (what the
//             tunnel on now got, "~." = every name), list: [vpn], others: [{iface, program, up, all, addresses, rx, tx}]}
//            vpn = {id, name, kind: wireguard|openvpn, server, port, proto, serverKey, publicKey (this computer's), psk,
//                   addresses[], dns[], domains[], allowedIps[], sends: all|some, keepalive, mtu,
//                   killSwitch: never|drop|always, names, local, startWith ("" | "any" | network id),
//                   signIn, challenge, warnings[] (e.g. "PostUp", "up", "peers"), added, state}
//   hotspot: {on, ssid, password, band: 2.4|5, reach: internet|all, meteredHint: auto|on|off,
//             metered, idleMinutes, batteryPercent, noteOnJoin, since, aloneSince, channel,
//             fellBack (5 GHz refused, 2.4 used), iface, card, canStart,
//             why: ""|no-wifi|no-ap|offline|only-wifi, uplink: {iface, kind: wired|usb|wifi|none, name, speed},
//             country, devices: [{mac, ip, name, since, bytes, blocked}], blocked[], shared, hist[20] (per minute), error}
//   network: {id, name, kind: wifi|wired|usb|mobile|none, metered, guess, why (words), choice: auto|yes|no,
//             since, waits: {downloads, backup, ask}, here: {…known entry…},
//             known: [{id, name, kind, choice, guess, metered, why, lastSeen, used30,
//                      plan: {gb, startDay, warnPercent}, periodStart, periodEnd, used}]}
//   waits:   {updates, downloads, backup, ask}: what waits on metered networks, each kept by
//            its own owner (ferrix-updated, Downloads' settings, the security service)
//
// Post-quantum keys for a WireGuard VPN (Rosenpass, the canvas board
// "Rosenpass") and Tailscale (the board "Tailscale"), decided 4 Dec 2026:
//   vpn.list[i].pq: {on, mode: plain|wait, server, port, own: {made, print, size, madeAt},
//                    peer: {added, print, size}, ready}          (WireGuard VPNs only)
//   vpn.pqLive:     {state: off|starting|on|plain|waiting, lastKey, next, keys[] (today),
//                    since, wgAnswers, error}                    (the VPN that is on)
//   tailscale:      {present, running, state: absent|off|starting|login|on|stopped|error,
//                    authUrl, error, version, user, tailnet, controlServer,
//                    self: {name, dnsName, ips[], os},
//                    peers: [{id, name, dnsName, ips[], os, online, active, direct, relay,
//                             lastSeen, exitNodeOption, exitNode, rx, tx, routes[]}],
//                    exitNode, settings: {magicDns, allowLan, acceptRoutes, startAtBoot,
//                    reach, untrustedOnly}, since, turnedAway: [{first, ip, peer, proto,
//                    port, count}], conflict}
//   tailscaleAddon: {available, state, progress, size, installedSize, error}
//                   (ferrix-updated's add-on "tailscale"; sealed Ferrix only)
//
// Changes are asked for and the answer comes back through `changed`; a
// refusal or failure lands in `error` (plain words).
//
// FERRIX_NET_SAMPLE=file.json (netextras-sample.json) shows that state instead
// of asking the service, for pictures of the pages without one.
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class NetExtras : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(NetExtras)
    QML_SINGLETON
    Q_PROPERTY(bool present READ present NOTIFY changed)
    Q_PROPERTY(QVariantMap vpn READ vpn NOTIFY changed)
    Q_PROPERTY(QVariantMap hotspot READ hotspot NOTIFY changed)
    Q_PROPERTY(QVariantMap network READ network NOTIFY changed)
    Q_PROPERTY(QVariantMap waits READ waits NOTIFY changed)
    Q_PROPERTY(QVariantMap tailscale READ tailscale NOTIFY changed)
    Q_PROPERTY(QVariantMap tailscaleAddon READ tailscaleAddon NOTIFY changed)
    Q_PROPERTY(QString level READ level NOTIFY changed)          // standard | strict
    Q_PROPERTY(QString busy READ busy NOTIFY busyChanged)        // what is being done now, "" if nothing
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit NetExtras(QObject *parent = nullptr);
    static NetExtras *instance();

    bool present() const { return m_present; }
    QVariantMap vpn() const { return m_vpn; }
    QVariantMap hotspot() const { return m_hotspot; }
    QVariantMap network() const { return m_network; }
    QVariantMap waits() const;
    QVariantMap tailscale() const { return m_tailscale; }
    QVariantMap tailscaleAddon() const { return m_tsAddon; }
    QString level() const { return m_level; }
    QString busy() const { return m_busy; }
    QString error() const { return m_error; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void clearError();

    // ---- VPN
    // A file chosen in Control Panel: read here (as you), with an OpenVPN
    // file's certificates and keys from the same folder put inside. Returns
    // {text, fileName, preview: {…vpn…, ok, error}}; the text goes to addVpn.
    Q_INVOKABLE QVariantMap readVpnFile(const QString &path);
    static QString withFiles(const QString &text, const std::function<QByteArray(const QString &)> &file);
    // A QR code's text, or text pasted: the same preview
    Q_INVOKABLE QVariantMap readVpnText(const QString &text, const QString &source = QStringLiteral("qr"));
    Q_INVOKABLE void addVpn(const QString &text, const QString &fileName, const QString &name, bool connectNow = true);
    // This computer's key pair for a VPN typed in: {token, public} or {error}
    Q_INVOKABLE QVariantMap newVpnKey();
    // {token, name, server ("host:port"), serverKey, address, dns, domains, routes ("all" | "10.20.0.0/16, …"), keepalive, psk}
    Q_INVOKABLE void createVpn(const QVariantMap &vpn, bool connectNow = true);
    Q_INVOKABLE void connectVpn(const QString &id);
    Q_INVOKABLE void disconnectVpn();
    Q_INVOKABLE void removeVpn(const QString &id);
    // {name, killSwitch, names, local, startWith}
    Q_INVOKABLE void setVpn(const QString &id, const QVariantMap &changes);
    // The shell's answer to a sign-in (vpnAsk): {user, password, code} or {cancel: true}
    Q_INVOKABLE void answerVpn(const QString &askId, const QVariantMap &answer);
    // Signing in on the VPN's web page: opens it in the person's browser (the
    // kill switch steps aside first). And the question once more, for a page
    // closed too soon.
    Q_INVOKABLE void openVpnPage(const QString &askId, const QString &url);
    Q_INVOKABLE void askVpnAgain();
    // A VPN with many places: [{i, n, cc, city, host}]; going to one
    Q_INVOKABLE QVariantList vpnPlaces(const QString &id);
    Q_INVOKABLE void setVpnPlace(const QString &id, int index);

    // ---- Post-quantum keys (Rosenpass) for a WireGuard VPN
    // This computer's Rosenpass keys for the VPN (again: new ones)
    Q_INVOKABLE void makePqKeys(const QString &id, bool again = false);
    // This computer's public key, written (as you) to path; false (and error) if not
    Q_INVOKABLE bool savePqKey(const QString &id, const QString &path);
    // A key file the person picked: a .rosenpass-public file, any file of
    // exactly a Rosenpass public key's size, or a folder made by Rosenpass's rp
    // tool (its pqpk). {ok, print, size, error}
    Q_INVOKABLE QVariantMap readPqKey(const QString &path);
    // The server's key, from that file
    Q_INVOKABLE void openPqKey(const QString &id, const QString &path);
    // {on, mode: plain|wait, server, port}: any of them
    Q_INVOKABLE void setPq(const QString &id, const QVariantMap &changes);
    // "Try again now"
    Q_INVOKABLE void retryPq();

    // ---- Tailscale (a Ferrix add-on)
    Q_INVOKABLE void installTailscale();
    // {authKey, server}: start and sign in; tailscale.authUrl when it wants a browser
    Q_INVOKABLE void tailscaleUp(const QVariantMap &how = {});
    Q_INVOKABLE void tailscaleDown();
    Q_INVOKABLE void tailscaleLogout();
    // {exitNode, allowLan, acceptRoutes, startAtBoot, reach, magicDns, untrustedOnly}: any of them
    Q_INVOKABLE void setTailscale(const QVariantMap &changes);

    // ---- Hotspot
    Q_INVOKABLE void hotspotOn();
    Q_INVOKABLE void hotspotOff();
    // {ssid, password, band, reach, idleMinutes, batteryPercent, meteredHint, noteOnJoin}
    Q_INVOKABLE void setHotspot(const QVariantMap &changes);
    Q_INVOKABLE QString newHotspotPassword();
    Q_INVOKABLE void blockDevice(const QString &mac, bool block);
    // The text phones scan to join: WIFI:T:WPA;S:…;P:…;;
    Q_INVOKABLE QString joinCode() const;

    // ---- Metered networks
    Q_INVOKABLE void setMetered(const QString &networkId, const QString &choice);   // auto | yes | no
    Q_INVOKABLE void setPlan(const QString &networkId, const QVariantMap &plan);    // {gb, startDay, warnPercent}; gb 0 = none
    // updates | downloads | backup | ask
    Q_INVOKABLE void setWait(const QString &what, bool on);
    // {days: [{date, nets: {id: bytes}}] (60), months: [{month, nets}] (13),
    //  apps: [{name, bytes}] (this month, on metered networks), names: {id: {name, kind}}}
    Q_INVOKABLE QVariantMap dataUse();

signals:
    void changed();
    void busyChanged();
    void errorChanged();
    void vpnAdded(const QString &id);
    // The security service's questions and notes, for the shell
    void vpnAsk(const QString &id, const QVariantMap &question);
    void vpnAskDone(const QString &id);
    void note(const QString &kind, const QVariantMap &what);

private slots:
    void onChanged();
    void onVpnAsk(const QString &id, const QString &json);
    void onVpnAskDone(const QString &id);
    void onNote(const QString &kind, const QString &json);

private:
    void call(const QString &method, const QVariantList &args, const QString &busy, std::function<void(const QVariant &)> done = {});
    void readUpdates();
    void readAddon();
    void setBusy(const QString &b);
    void setError(const QString &e);

    bool m_present = false;
    QVariantMap m_vpn, m_hotspot, m_network, m_tailscale, m_tsAddon;
    QString m_level, m_busy, m_error;
    bool m_updatesWait = true, m_downloadsWait = true;
    QTimer m_debounce;
};
