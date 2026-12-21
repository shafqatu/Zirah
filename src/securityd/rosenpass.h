// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Post-quantum keys for a WireGuard VPN (Control Panel › Network › VPN › the
// VPN; the canvas board "Rosenpass", decided 4 Dec 2026). Rosenpass 0.2.3
// (Classic McEliece 460896 and Kyber-512) runs beside the tunnel as
// zirah-rosenpass@ID.service, as its own user without admin rights, and
// makes a new key with the server's Rosenpass about every two minutes. This
// service puts each key into WireGuard as its pre-shared key, so whoever
// wants the traffic has to break WireGuard's own key exchange and Rosenpass's.
//
// - Keys: /var/lib/zirah-rosenpass/ID/pqsk and pqpk, this computer's (made
//   with `rosenpass gen-keys`; only zirah-rosenpass reads the secret one),
//   and server.pqpk, the server's public key (opened in Control Panel). A
//   public key is 524,160 bytes: it travels as a file.
// - Rosenpass's settings: /run/zirah-rosenpass/ID.toml. It writes each key
//   to /run/zirah-rosenpass/ID/osk and says so on its output ("output-key …
//   exchanged" or "… stale"), which systemd appends to
//   /run/zirah-rosenpass/ID.events; this reads that.
// - WireGuard's pre-shared key while post-quantum is on: /etc/zirah/vpn/
//   ID.pq-psk, which networkd reads too (so a reload keeps the key in use),
//   set at once with `wg set`.
// - No key for 3 minutes, or none at all 90 seconds after starting (the
//   server doesn't answer): "plain" (the user's default, 4 Dec) puts
//   WireGuard's own pre-shared key back (none, or the one from its file) and
//   says so; "wait" puts a random one in, so nothing goes through until
//   Rosenpass answers. A key that went stale is never used.
// - Its packets get the tunnel's own mark (nft table inet zirah_rosenpass,
//   by its user), so they go beside the tunnel and the kill switch lets them
//   out.
#include <QJsonObject>
#include <QList>
#include <QObject>

class Rosenpass : public QObject
{
    Q_OBJECT
public:
    // What the person chose for a VPN
    struct Choice {
        bool on = false;
        QString mode = QStringLiteral("plain");   // plain | wait
        QString server;                           // where its Rosenpass answers ("" = the VPN's server)
        int port = 9999;
    };

    explicit Rosenpass(QObject *parent = nullptr);
    static bool installed();
    static constexpr qint64 kPublicKeySize = 524160;

    // This computer's keys for a VPN ("" or why not); again: new ones
    QString makeKeys(const QString &vpn, bool again);
    QByteArray publicKey(const QString &vpn) const;
    // The server's public key
    QString setPeer(const QString &vpn, const QByteArray &key);
    void forget(const QString &vpn);
    // {on, mode, server, port, own: {made, print, size, madeAt}, peer: {added, print, size}, ready}
    QJsonObject describe(const QString &vpn, const Choice &c, const QString &vpnServer) const;
    bool ready(const QString &vpn) const;
    QString pskFile(const QString &vpn) const;

    // Before the tunnel is made: the key it starts with (random to wait,
    // else WireGuard's own: fallback, base64, "" for none)
    void prepare(const QString &vpn, const Choice &c, const QByteArray &fallback);
    // The tunnel is there: Rosenpass starts ("" or why not)
    QString start(const QString &vpn, const QString &name, const Choice &c, const QString &serverIp, const QString &wgPeer);
    void stop();
    void retry();
    void tick();
    // {state: off|starting|on|plain|waiting, lastKey, next, keys[], since, error}
    QJsonObject live() const;
    QString activeVpn() const { return m_vpn; }

signals:
    void changed();
    void note(const QString &kind, const QJsonObject &what);
    void logged(const QString &kind, const QString &text);

private:
    void readEvents();
    void useKey(const QByteArray &b64);
    void fallBack(const QString &why);
    void setState(const QString &state);
    void markTable(bool on);
    void writePsk(const QByteArray &b64);

    QString m_vpn, m_name, m_mode = QStringLiteral("plain"), m_wgPeer;
    QString m_state = QStringLiteral("off"), m_error;
    QByteArray m_fallback;                  // WireGuard's own pre-shared key (base64), "" for none
    qint64 m_started = 0, m_lastKey = 0, m_since = 0, m_eventsAt = 0;
    QList<qint64> m_keys;                   // when each key came, today
    int m_ticks = 0;
    bool m_told = false;                    // the shell was told it stopped (vpn-pq-stopped), not yet that it's back
};
