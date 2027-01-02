// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "hotspot.h"
#include "identity.h"
#include "netuse.h"
#include "remote.h"
#include "remotelog.h"
#include "snitch.h"
#include "traffic.h"
#include "tailscale.h"
#include "vpn.h"

#include "../travel/locks/locks.h"

#include <QDBusContext>
#include <QDBusMessage>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QTimer>

#include <functional>

namespace linerules { struct Want; }

// Zirah's security service, on the system bus as org.zirah.Security.
//
// - Answers OpenSnitch's engine: apps that came with Zirah go online without
//   a question at the Standard level; anything else is asked about in the
//   session of the person running it (the shell draws the question, see
//   src/shell/security.cpp) and the answer becomes a rule file in
//   /etc/opensnitchd/rules (500-zirah-*), which the engine reloads.
// - Notices when an allowed app's file changes and asks again.
// - Keeps the switches: the level (Standard or Strict), Block all network,
//   Quiet mode, the blocklists.
// - Asks when an app wants to accept connections, and opens its port in the
//   firewall on the networks you allowed.
// - Counts what each app sent and received, for Network Monitor.
// - Remote access: remote login and remote desktop (remote.h).
// - The network's extras: VPNs and their kill switch (vpn.h), the hotspot
//   (hotspot.h), metered networks and data used (netuse.h).
//
// Every method checks the caller with polkit (org.zirah.security.policy).
// People see only their own apps and the system's.
class Service : public QObject, protected QDBusContext, public snitch::Handler
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Security1")

public:
    explicit Service(QObject *parent = nullptr);
    ~Service() override;
    bool start();
    void stop();
    // The finger broker (fingerbroker.h) reads the level and hears when it changes
    QString level() const { return m_level; }
    // Someone sees this screen through Zirah Remote now (the finger broker asks)
    bool remoteViewing() const { return m_remote.viewing(); }
    std::function<void()> onLevelChanged;
    // Travel mode: this person's finger isn't taken while they're away
    bool fingerRests(uint uid) const { return m_travel.has(uid, QStringLiteral("finger")); }

    // snitch::Handler, called on gRPC's threads
    std::future<snitch::Verdict> ask(const snitch::Connection &c) override;
    void events(std::vector<snitch::Event> events) override;
    void engineSeen(const QString &version) override;

public slots:
    QString Status();
    void SetLevel(const QString &level);
    void SetOffline(bool on);
    void SetQuiet(uint minutes);
    // Answer, AnswerCamera, AnswerUsb, Hold and VpnAnswer are the person's
    // answers, given in the shell's cards: only the kernel-protected shell
    // (src/capture/trust.hpp) or root may call them (fromShell())
    void Answer(const QString &id, const QString &json);
    // A USB device's card: allow or block it (and remember that), through
    // USBGuard as root. For the shell to use in place of calling USBGuard
    // itself, so no other program of the person's can let a device in.
    void AnswerUsb(uint device, bool allow, bool remember);
    // USB devices plugged in and blocked that nobody has answered for yet:
    // plugged in at the sign-in screen, or while another person's session
    // was in front. The shell asks about them once its session is in front
    // and unlocked (0.9.9). [{id, rule, attributes, typing}]; the shell at the seat only.
    // typing: let in meanwhile, as the only keyboard (onlykeyboard.h).
    QString UsbWaiting();
    // The shell's screen is locked and this device, just plugged in and
    // blocked, waits for its unlocking: if it's nothing but a keyboard and no
    // other keyboard is there, it's let in for now, so the password can be
    // typed with it; its card still asks after unlocking (onlykeyboard.h).
    // True when it was let in. The protected shell at the seat only, and only
    // while the protected lock screen is up in the session in front (the
    // service checks that itself: lockedInFront in service.cpp).
    bool UsbOnlyKeyboard(uint device);
    // The camera's card at Strict (camerastrict.h): the shell's answer for a camera stream
    // (WirePlumber's question ask.<node>), written into the caller's PipeWire as root,
    // since at Strict no program of theirs may write it (so none can answer itself)
    void AnswerCamera(const QString &node, bool allow);
    // Explain this request: the person reads an explanation, so the question's
    // 24 seconds stop; it still ends 40 seconds after it was asked (the engine
    // waits 45 for an answer). Only the person it's for; outgoing questions only.
    void Hold(const QString &id);
    QString Questions();
    QString Monitor(const QString &range);
    // One past day's sums ("2026-12-22"), for the professor's weekly report
    // (src/report/CONTRACT.md): the caller's own apps and the system's only
    QString Day(const QString &date);
    // For zirah-diaryd (src/diary), root only: one person's apps in lockers on that day
    QString DiaryDay(uint uid, const QString &date);
    QString Later();
    void DecideLater(const QString &id, const QString &verdict);
    QString Apps();
    void SetAppRule(const QString &key, const QString &verdict);
    void SetSiteRule(const QString &key, const QString &host, const QString &verdict);
    QString Blocklists();
    void SetBlocklist(const QString &id, bool on);
    QString Activity();
    void ClearHistory();
    // Travel mode's stricter locks (src/travel/CONTRACT.md), the caller's own:
    // {away, usb, finger, idle, vpn, hidden}, and for the VPN's row {vpns, openWifi}.
    // Away and stricter: no question. Home (by travel mode's engine, once the trip is
    // unpacked) neither; anybody else, or a switch turned off while away: your password.
    QString Travel();
    void SetTravel(bool away);
    void SetTravelLock(const QString &lock, bool on);
    // Remote access (Control Panel > Remote access)
    QString Remote();
    void SetRemoteLogin(bool on, const QString &choices);
    void SetRemoteDesktop(bool on, const QString &choices);
    void KeepRemoteOn(const QString &which);
    void DisconnectRemote(const QString &session);
    // Zirah Remote (src/remote/CONTRACT.md): pairing an app opens with the
    // administrator password for 5 minutes (may: use|see); closing it,
    // forgetting an app and letting one only see need none; letting one use does
    void OpenRemotePairing(const QString &may);
    void CloseRemotePairing();
    void ForgetRemoteApp(const QString &key);
    void SetRemoteAppMay(const QString &key, const QString &may);
    // Zirah Remote: how long a session whose line dropped is kept for its app to
    // come back (seconds, 120..28800): shorter is anyone's, longer the administrator's
    void SetRemoteComeBack(int seconds);
    // Zirah Remote: sessions end this long after signing in (seconds, 3600..86400,
    // or 0: never): sooner is anyone's at the computer, later or never the administrator's
    void SetRemoteEndAfter(int seconds);
    // Zirah Remote's rules for work (remote.h, CONTRACT.md "Rules"): a change
    // to this Zirah's own, {name: value, …}. Less (a part off, sooner, fewer
    // who may pair) is anyone's at the computer; more, and where the log goes,
    // the administrator's. Rules the company's file sets can't be changed.
    // Errors in plain words (Failed)
    void SetRemoteRules(const QString &json);
    // The company's key for its rules file ("Use a company key…"): 64 hex
    // digits or a PEM public key; "" takes it away. The administrator's
    void SetRemoteCompanyKey(const QString &key);
    // Zirah Remote through a relay a company runs itself (remote.h, CONTRACT.md
    // "Through a relay"): {host, port, key}, checked before anything is asked,
    // then the administrator's password; {} removes it, which anyone at the
    // computer may. Errors in plain words (Failed)
    void SetRemoteRelay(const QString &json);
    // Zirah Remote's second step at sign-in (remote.h): setting one up begins
    // with the administrator (a new secret: {link, key} for the QR code, to the
    // caller only) and is saved by its first six numbers (wrong ones:
    // org.zirah.Security.WrongCode); require: off | old | all, less is the
    // administrator's (it weakens the door); removing it too. The shell's door checks an app's six
    // numbers: "" or wrong, none, too-many
    QString BeginRemoteSecondStep();
    void ConfirmRemoteSecondStep(const QString &code);
    void SetRemoteSecondStep(const QString &require);
    void RemoveRemoteSecondStep();
    QString CheckRemoteCode(const QString &keyId, const QString &code);
    bool RemoteSecondStepAsked(const QString &keyId);
    // The shell's door only (fromShell(), for its own person): {keys, apps}
    // (this computer's keys for it, "" the first time; the paired apps with
    // their ML-DSA keys); the keys its door made the first time; an app it
    // paired while pairing was open; pairing ended (why: time|tries); who is
    // connected now and the key's print; a line for Security Center
    QString RemoteDoor();
    bool SaveRemoteKeys(const QString &json);
    QString RemotePaired(const QString &json);
    // The app paired with this key (Ed25519, 64 hex) showed the shell's door
    // that it holds its pairing's knock secret (CONTRACT.md "A knock of its own")
    bool RemoteKnockHeld(const QString &key);
    void RemotePairingClosed(const QString &why);
    void RemoteDoorState(const QString &json);
    void RemoteDoorLog(const QString &text);
    // The same with what it's about, for the company's log (remotelog.h):
    // in, out, refused, files, send, print, clipboard, sound, mic…
    void RemoteDoorLogAs(const QString &kind, const QString &text);
    // The shell's door only, for the person who turned remote desktop on: its
    // line, started (pid) in its own scope, is held in the kernel's firewall
    // too (linerules.h, its own table's remote_line): to the relay while one
    // is used, else to mDNS and its own sockets. Waits up to 3 s for the
    // scope; "" once it holds, else why not (the shell then doesn't start
    // the line)
    QString FenceRemoteLine(uint pid);
    // The firewall was loaded again (root only: nftables.service says so
    // after it starts and after a reload, usr/lib/systemd/system/
    // nftables.service.d/zirah-security.conf). Its sets came back empty, so
    // they're filled again at once: the line's scopes and where it may go,
    // and the open ports, remote_web, tailnet and cast_peers
    void FirewallLoaded();
    // The network the computer is on now: {id, name, trusted}; trusting it
    // needs the administrator, not trusting it doesn't
    QString Network();
    void SetTrusted(bool on);
    // The network people nearby reach this computer on, internet or not
    // (localnet.h): Network() when there is a default route, else a Wi-Fi or
    // Ethernet card's own address ("wlan0/local-192.168.4.0-24"; nobody's
    // trusted one). {id, name, trusted, local: no default route}. Ludo goes by it.
    QString LocalNetwork();
    // Nearby Share: open its door on this network (not trusted) for a while, for the caller
    void NearbyHere(int seconds);
    // Ludo: open its door on this network (not trusted) for this game, for the
    // caller; only /usr/bin/zirah-ludo, unsteered, while it hosts (ludodoor.h)
    void LudoHere(int seconds);
    // Cast: let this screen (an IPv4 address) reach this port of Cast's, while
    // Cast listens on it; open=false closes it. Only /usr/bin/zirah-cast,
    // unsteered, and only for a port it listens on itself. No password: the
    // person chose the TV in Cast's panel or a TV button.
    void CastDoor(uint port, const QString &peer, bool open);
    // Zirah Phone (src/phone): its engine's door (KDE Connect, TCP 1716–1764
    // and UDP 1716) opens on networks the person trusts, on a linked phone's own
    // hotspot they said yes to (PhoneHotspot, the network it is on now, kept),
    // and on another network for a while (PhoneHere). Only Zirah Phone's
    // bridge (/usr/libexec/zirah-phone-bridge, unsteered) may ask.
    void PhoneHotspot(const QString &network, bool on);
    void PhoneHere(int seconds);
    // Cloud drives (src/clouds): the hosts the cloud engine (zirah-clouds and
    // its rclone) may reach for the caller, {kinds: [google|microsoft|dropbox|
    // icloud], hosts: [the WebDAV and Nextcloud servers' names or addresses]};
    // everything else is refused for them. Only zirah-clouds, unsteered, asks.
    // The services' own hosts are /usr/share/zirah/cloud-hosts.json.
    void CloudHosts(const QString &json);
    // VPN, hotspot, metered networks (Control Panel › Network, Quick settings,
    // the top bar): everything in one JSON object {vpn, hotspot, network}
    QString Net();
    // Data used per network and day, per month, and per app on metered networks
    QString NetData();
    // What a VPN file (or a QR code's text) would add, without adding it
    QString VpnRead(const QString &text, const QString &fileName);
    // Adds it, returns its id; at Strict, an administrator's password first
    QString VpnAdd(const QString &text, const QString &fileName, const QString &name);
    // A WireGuard key pair for a VPN typed in: {token, public}
    QString VpnKey();
    // {token, name, server, serverKey, address, dns, domains, routes, keepalive, psk}; returns its id.
    // Other kinds: {kind: openconnect|ikev2|l2tp|sstp, proto, server, path, name, user, password, web,
    // auth, secret, identity, localId, p12, p12pass, ca (files in base64)}. A provider's .zip with a
    // file for each place: {kind, name, provider, templates, files, place, user, password} (vpn.cpp)
    QString VpnCreate(const QString &json);
    // A VPN with many places: [{i, n, cc, city, host}], and going to one
    QString VpnPlaces(const QString &id);
    void VpnPlace(const QString &id, int index);
    void VpnConnect(const QString &id);
    void VpnDisconnect();
    void VpnRemove(const QString &id);
    // {name, killSwitch: never|drop|always, names, local, startWith, atStart: ""|always|never}
    void VpnSet(const QString &id, const QString &json);
    // The sign-in a VPN asked for (VpnAsk): {user, password, code} or {cancel: true}
    void VpnAnswer(const QString &id, const QString &json);
    // The question that's waiting, asked again
    void VpnAskAgain();
    // Signing in to a VPN on its own web page, in the person's browser. For
    // Zirah's add-on there, by the sign-in's token (32 random digits, in the
    // address the shell opened): what to look for, and what it found
    QString VpnWebWatch(const QString &token);
    void VpnWebResult(const QString &token, const QString &json);
    // Post-quantum keys (Rosenpass) for a WireGuard VPN: this computer's keys
    // (again: new ones), its public key (a file's bytes), the server's public
    // key, and "Try again now". On, off and the rest: VpnSet {pqOn, pqMode,
    // pqServer, pqPort}.
    void VpnPqKeys(const QString &id, bool again);
    QByteArray VpnPqPublic(const QString &id);
    void VpnPqPeer(const QString &id, const QByteArray &key);
    void VpnPqRetry();
    // Tailscale (a Zirah add-on): {authKey, server} to start and sign in;
    // Disconnect; Sign out; {exitNode, allowLan, acceptRoutes, startAtBoot,
    // reach, magicDns, untrustedOnly, killSwitch}
    void TsUp(const QString &json);
    void TsDown();
    void TsLogout();
    void TsSet(const QString &json);
    void HotspotOn();
    void HotspotOff();
    // {ssid, password, band, reach, idleMinutes, batteryPercent, meteredHint, noteOnJoin}
    void HotspotSet(const QString &json);
    QString HotspotPassword();
    void HotspotBlock(const QString &mac, bool on);
    // auto | yes | no, for a network Zirah knows (an id from Net().network.known)
    void SetMetered(const QString &network, const QString &choice);
    // {gb, startDay, warnPercent}; gb 0 removes the plan
    void SetPlan(const QString &network, const QString &json);
    // {downloads, backup, ask}: what waits on metered networks
    void SetMeteredWaits(const QString &json);

signals:
    // A question for the person with this uid (json's "uid"); the shell shows it
    void Ask(const QString &id, const QString &json);
    void AskDone(const QString &id);
    void Changed();
    // A VPN asks for its sign-in; the shell draws it and calls VpnAnswer
    void VpnAsk(const QString &id, const QString &json);
    void VpnAskDone(const QString &id);
    // Something for the shell to tell: vpn-dropped, metered, plan, hotspot off-idle | off-battery | off-uplink | joined
    void NetNote(const QString &kind, const QString &json);

private slots:
    void usbPresence(uint id, uint event, uint target, const QString &rule, const QMap<QString, QString> &attributes);
    void usbPolicy(uint id, uint oldTarget, uint newTarget, const QString &rule, uint ruleId, const QMap<QString, QString> &attributes);

private:
    using Promise = std::shared_ptr<std::promise<snitch::Verdict>>;
    struct Question {
        QString id, kind;          // out | in | changed
        Identity who;
        snitch::Connection c;      // outgoing questions
        QString proto;             // incoming: tcp | udp
        quint16 port = 0;
        QJsonObject json;
        std::vector<Promise> waiters;
        QTimer *timer = nullptr;
        bool answering = false;    // the person's answer is on its way (polkit checks them)
    };
    struct UsbWait {
        QString rule;
        QMap<QString, QString> attributes;
        bool typing = false;     // let in meanwhile: the only keyboard (onlykeyboard.h)
        bool ownAllow = false;   // that allow is on its way: USBGuard's news of it isn't an answer
    };
    // The only keyboard, plugged in at the sign-in or lock screen: let in for now (onlykeyboard.h)
    bool letInOnlyKeyboard(uint id, const QString &where, const QString &then);
    QMap<uint, UsbWait> m_usbWaiting;   // USBGuard's device id → what it said (UsbWaiting)
    struct LaterItem {
        QString id, note;
        Identity who;
        snitch::Connection c;
        int tries = 0;
        qint64 first = 0;
    };
    struct Listener {
        QString proto;
        quint16 port = 0;
        uint pid = 0;
        Identity who;
    };
    // Phone scanning in Zirah Scan: its helper's door, open while its code shows
    struct PhoneDoor {
        quint16 port = 0;
        uint uid = 0, pid = 0;
        QString network;
        qint64 since = 0;
    };

    // Asking
    void handleAsk(const snitch::Connection &c, const Promise &p);
    void openQuestion(Question q, const Promise &p);
    void finish(const QString &id, const QString &action);
    // Rules (rule files the engine reads)
    QJsonArray matcher(const Identity &who) const;
    void writeRule(const QString &name, const QString &action, bool enabled, const QJsonArray &ops, const QJsonObject &meta,
                   bool precedence = false);
    QList<QJsonObject> zirahRules() const;
    void decide(const Identity &who, const snitch::Connection &c, const QString &verdict, const QString &scope, const QString &duration);
    void checkChangedApps();
    void dropEndedRules();
    void applyLevel();
    void applyTravel();
    void applyBlocklists();
    // Incoming connections
    void scanListeners();
    bool isPhoneDoor(const Listener &l) const;
    bool isNearbyDoor(const Listener &l) const;
    bool isLudoDoor(const Listener &l) const;
    bool isCastDoor(const Listener &l) const;
    bool isCastProgram(uint pid) const;
    bool isFriendLine(const Listener &l) const;
    bool isRemoteLine(const Listener &l) const;
    // Zirah Remote's line in the app firewall (linerules.h): the relay's
    // addresses (its UDP port and TCP 443) while it's on with a relay and may
    // be reached on this network, mDNS, its mDNS library's own wake-up, and
    // nothing else new out of it, never this computer's loopback otherwise
    // (written when they change)
    linerules::Want lineWant() const;
    void lineRules();
    // Zirah Remote's log: where it goes, as the rules say (rulesChanged), and
    // its sender's rules in the app firewall and the kernel (linerules.h
    // logRules, logfence.h), written when they change
    void remoteRules();
    void logRules();
    QStringList m_logFence;
    bool m_logFenceSet = false;
    quint64 m_logFenceAsked = 0;   // (logfence::set's answers: only the newest's counts)
    qint64 m_logFenceAt = 0;
    // The ports of the line's own UDP sockets on 127.0.0.1 now (its mDNS
    // library wakes its thread with a datagram to one), each socket looked
    // at once (m_lineSelf: socket inode → its port, or 0 for another program's;
    // new ones in one look through /proc, so many at most: socketpids.h)
    QList<quint16> lineSelfPorts();
    QHash<quint64, quint16> m_lineSelf;
    QList<quint16> m_lineSelfPorts;
    // The same in the kernel's firewall for the line, relay or not: where it
    // may go (the script last loaded, so it's loaded only when it changes),
    // and its scope put in remote_line: "" done, "wait" not there yet, or why not
    QByteArray m_lineFence;
    QString fenceLine(uint pid, uint uid, uint shell);
    // The scopes it put in remote_line, while they're there; put back when
    // they aren't in the set (checkFence, refence: a line that can't be held
    // there again is stopped). Only ever added to the set, never emptied
    // first, but by dropGoneScopes: the set emptied and put back without the
    // gone ones, in one go, at each look
    QStringList m_lineScopes;
    void dropGoneScopes(const QStringList &there);
    QStringList lineScopesThere();
    bool holdsLine(const QString &scope) const;
    QStringList holdScopes(const QStringList &scopes);
    QStringList refence();
    // The line's table taken, and as Zirah has it (made so again if it isn't,
    // once a minute at most: m_lineRemadeAt, a steady clock's ms, -1 never;
    // m_lineRemakeWaits, the wait said): "" yes, else why not
    QString lineTableWhy();
    qint64 m_lineRemadeAt = -1;
    bool m_lineRemakeWaits = false;
    void checkFence();
    void stopUnheld(const QStringList &scopes);
    // The firewall loaded again (nftables.service says so; or by hand, nft -f:
    // its table is a new one) or changed (its rules): everything in its sets
    // filled again, and the line's hold looked at. checkFirewall looks, at
    // start, each minute and soon after the kernel says inet zirah changed
    // (watchFirewall, linerules::worthALook); refillFirewall fills, and never looks
    // again itself (a look may fill; a fill never starts another look)
    void watchFirewall();
    void checkFirewall();
    void refillFirewall();
    void refillSets();
    qint64 m_firewallTable = -1;
    QTimer m_firewallLook;
    // The relay's host looked up by resolved, without waiting for it here
    void lookUpRelay(quint64 ask, const QString &host);
    // Zirah Remote's log server's the same way (remotelog.h)
    void lookUpLog(quint64 ask, const QString &host);
    void lookUpName(const QString &host, const std::function<void(const QList<QHostAddress> &, const QString &)> &answer);
    bool isProgram(uint pid, const QString &program) const;
    bool isPhoneLinkDoor(const Listener &l) const;
    bool fromPhoneBridge();
    bool fromCloudService();
    // Why the phone link's door is open for this person on this network: trusted | hotspot | here | ""
    QString phoneLinkWhy(uint uid, const QString &network) const;
    QJsonObject phoneHotspots() const;
    struct CastDoorEntry {
        QString peer;
        quint16 port = 0;
        uint pid = 0;
        qint64 since = 0;
    };
    QPair<QString, QString> currentNetwork() const;   // id, name
    // The network people nearby reach this computer on: net (currentNetwork())
    // when it has a default route, else a Wi-Fi or Ethernet card's own (localnet.h)
    QPair<QString, QString> localNetwork(const QPair<QString, QString> &net) const;
    QString networkName(const QString &iface, const QString &id) const;   // "Home Wi-Fi", "this wired network"
    mutable QString m_wifiId, m_wifiName;             // the last Wi-Fi name iwd gave, for currentNetwork()
    mutable qint64 m_wifiAt = 0;
    mutable bool m_wifiFound = false;
    mutable bool m_wifiOpen = false;                  // and that it has no password of its own
    // Bits
    // (refused, if given, runs when polkit doesn't let the caller through)
    void authorize(const QString &action, const std::function<void()> &then, bool interactive = false,
                   const std::function<void()> &refused = {});
    // The same, where then() can still refuse: "" or why not (the caller's error)
    void authorizeWhy(const QString &action, const std::function<QString()> &then, bool interactive = false,
                      const std::function<void()> &refused = {});
    // The caller's uid, or kNoCaller when the bus can't say (never 0 then)
    static constexpr uint kNoCaller = uint(-1);
    uint callerUid() const;
    bool callerAtSeat() const;
    // The call comes from the person's kernel-protected shell, or from root
    // (or not over D-Bus); otherwise it's refused (an error reply) and false
    bool fromShell();
    // Remote access as remote.h says it, with the caller's own second step in desktop
    QJsonObject remoteStatus(uint caller, const QString &networkId, const QString &networkName) const;
    void log(const QString &kind, const QString &text, qint64 uid = -1);
    void loadState();
    void saveState();
    // (relay-where.json as last written: written again only when it changes)
    QJsonObject m_relayWhereWritten;
    bool quietOn() const;

    snitch::Server m_server{this};
    Identities m_ids;
    Traffic m_traffic;
    RemoteAccess m_remote{this};
    RemoteLog m_remoteLog{this};
    Vpns m_vpns{this};
    Hotspot m_hotspot{this};
    NetUse m_netUse{this};
    Tailscale m_tailscale{this};
    QList<quint16> m_tailTcp, m_tailUdp;    // what answers on the tailnet now
    bool m_tailReach = false, m_tailSet = false;
    // Zirah Remote over TCP 443 (remote_web): sent to the line now; set once;
    // the program that takes TCP 443 itself, so it isn't sent ("" if none)
    bool m_remoteWeb = false, m_remoteWebSet = false;
    QString m_webTakenBy;
    QString m_vpnShown;                     // the VPN state the shell was last told about
    QHash<QString, Question> m_questions;
    QHash<QString, QString> m_openFor;      // who.key|site|uid → question id
    QList<LaterItem> m_later;
    QJsonArray m_activity;
    QJsonArray m_incoming;                  // allowed or refused listeners: {key, uid, proto, port, verdict, networks}
    QHash<QString, Listener> m_listeners;   // proto|port|socket inode → the app listening
    QSet<QString> m_askedListeners;
    QList<quint16> m_openTcp, m_openUdp;
    QHash<quint16, PhoneDoor> m_phoneDoors;  // port → phone scanning's door, open now
    QHash<QString, CastDoorEntry> m_castDoors;   // "peer|port" → what Cast asked for
    QSet<QString> m_castOpen;                // "peer|port" open now in cast_peers
    QSet<uint> m_phoneShut;                  // helpers whose door was closed in Security Center (pid)
    QHash<QString, bool> m_nearbyOpen;       // Nearby Share's door open now: "uid|proto" → only for a while
    bool m_friendOpen = false;               // a friend may come in on this network (src/friend)
    QHash<uint, QPair<QString, qint64>> m_nearbyHere;   // uid → the network opened for a while, until
    QHash<QString, bool> m_ludoOpen;         // Ludo's door open now: "uid|proto" → only for this game
    QHash<uint, QPair<QString, qint64>> m_ludoHere;     // uid → the network opened for this game, until
    QHash<QString, QString> m_phoneLinkOpen;              // Zirah Phone's door open now: "uid|proto" → why
    QHash<uint, QPair<QString, qint64>> m_phoneHere;      // uid → the network opened for a while, until
    QString m_level = QStringLiteral("standard");
    travel::Locks m_travel;
    bool m_offline = false;
    qint64 m_quietUntil = 0;                // 0 off; -1 until turned off
    QJsonObject m_blocklists;               // id → on
    QString m_engineVersion;
    qint64 m_engineSeen = 0;     // (these three in awake() seconds)
    qint64 m_startedAt = 0;      // when start() ran (the engine gets a moment to dial)
    qint64 m_nudgedAt = 0;       // nudgeEngine(): at most every 20 s
    void nudgeEngine();
    qint64 m_blockedIn = -1;
    bool m_firewallOn = false;
    QTimer m_tick;
    int m_ticks = 0;
};
