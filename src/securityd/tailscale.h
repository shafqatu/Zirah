// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Tailscale (Control Panel › Network › VPN › Tailscale; the canvas board
// "Tailscale", decided 4 Dec 2026): a signed Ferrix add-on made from
// Tailscale's own Debian package, fetched the first time someone asks
// (mkosi/addons/tailscale). This service runs it for the person:
//
// - tailscaled starts only when this service says so: its unit's drop-in
//   (in the add-on) needs /run/ferrix-security/tailscaled.go, made here when
//   someone connects, and at start-up when "Join when Ferrix starts" is on.
//   It writes its firewall rules with nftables, beside Ferrix's own; its own
//   updater, Tailscale SSH and Taildrop stay off.
// - Signing in: `tailscale up` (its sign-in link goes to the screen: Firefox
//   or a phone's camera), an auth key, or another control server (Headscale).
// - Names: tailscaled doesn't touch them (--accept-dns=false); this gives
//   tailscale0 MagicDNS (100.100.100.100) for tailnet names only, through
//   systemd-resolved, or for every name while an exit node carries everything.
// - An exit node and a Ferrix VPN that carries everything don't go together:
//   choosing one turns the other off and says so (exitNodeTakesOver, giveWay).
//   The kill switch holds traffic when the exit node drops, as for a VPN.
// - "Let my tailnet reach this computer" (off unless turned on): the
//   firewall's tailnet sets (nftables.conf); while on, the tailnet counts as
//   a network the person trusts: what they share answers there, nothing else.
//   Every new connection from the tailnet is counted (tailnet_tries4/6), so
//   the page can show who was turned away today.
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>

class Tailscale : public QObject
{
    Q_OBJECT
public:
    explicit Tailscale(QObject *parent = nullptr);
    void load();
    void start();

    // Everything for Control Panel and the shell (netextras.h)
    QJsonObject status() const;
    /** The exit node in use answers (true with none). */
    bool exitUp() const;
    // {authKey, server}: start, and sign in if it must ("" or why not)
    QString up(const QJsonObject &how);
    QString down();
    QString logout();
    // {exitNode, allowLan, acceptRoutes, startAtBoot, reach, magicDns, untrustedOnly, killSwitch}
    QString set(const QJsonObject &o);
    // Every couple of seconds; trusted: the network this computer is on is one the person trusts
    void tick(bool trusted);
    // A Ferrix VPN that carries everything connects: the exit node goes
    void giveWay(const QString &vpnName);
    void setConflict(const QString &vpnName);

    bool present() const { return m_present; }
    bool running() const { return m_running; }
    bool reach() const { return m_reach && m_running; }
    static QString iface() { return QStringLiteral("tailscale0"); }

signals:
    void changed();
    void note(const QString &kind, const QJsonObject &what);
    void logged(const QString &kind, const QString &text);
    // For the kill switch (Vpns::setExitNode)
    void exitNodeChanged(bool on, bool local, bool kill);
    // An exit node was chosen: a VPN that carries everything goes (its name for the note)
    void exitNodeTakesOver(const QString &exitNode);
    // The tailnet may (or may no longer) reach this computer: the firewall again
    void reachChanged();

private:
    void save() const;
    void readStatus();
    void readPrefs();
    void readTurnedAway();
    bool startDaemon();
    void stopDaemon();
    void runUp(const QStringList &args, const QByteArray &authKey);
    void applyExit(bool force = false);
    void applyNames();
    QString peerName(const QString &ip) const;
    QString setPrefs(const QStringList &args);

    // The person's choices (/var/lib/ferrix-security/tailscale.json)
    bool m_magicDns = true, m_allowLan = true, m_acceptRoutes = false, m_startAtBoot = true;
    bool m_reach = false, m_untrustedOnly = false, m_killSwitch = true, m_signedIn = false;
    QString m_exitChoice;                 // the peer chosen as exit node (its ID); "" none

    // What it is now
    bool m_present = false, m_running = false, m_trusted = false;
    QString m_backend, m_authUrl, m_error, m_version, m_user, m_tailnet, m_controlUrl, m_exitNow, m_conflict;
    QJsonObject m_self;
    QJsonArray m_peers, m_turnedAway;
    QString m_namesShape;                 // what systemd-resolved was told for tailscale0
    qint64 m_since = 0, m_bytesTold = 0;
    int m_ticks = 0;
    QProcess *m_up = nullptr;             // `tailscale up` while it waits for the sign-in
    QByteArray m_upOut;
};
