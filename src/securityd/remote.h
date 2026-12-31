// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QHash>
#include <QObject>
#include <QString>

// Remote access, as Control Panel > Sharing shows it (the canvas board
// "Remote access"): remote login with OpenSSH, and remote desktop by Zirah
// Remote (src/remote/CONTRACT.md), which the shell serves in the session of
// the person who turned it on: only to apps paired with this computer, behind
// the account's password and a question for each connection.
//
// Both are off until someone turns them on with the administrator password,
// can't be on at the Strict level, turn themselves off at the time chosen
// (after 1 or 4 hours, or never), and can be reached only on the networks
// chosen: the firewall opens TCP port 22 (remote login) and UDP port 4741
// (Zirah Remote) there and nowhere else. Turning off, forgetting an app, and
// disconnecting someone need no password: anyone at the computer can do that.
//
// Zirah Remote's trust lives here, not in the person's home, where any of
// their programs could write: the apps paired with this computer (their
// public keys, for the shell's door) and this computer's own keys for it.
// Pairing an app opens with the administrator password for 5 minutes; the
// six numbers are made and shown by the shell (its card at the top right),
// never sent here or to Control Panel.
class RemoteAccess : public QObject
{
    Q_OBJECT

public:
    explicit RemoteAccess(QObject *parent = nullptr);

    void load(const QJsonObject &saved);
    QJsonObject saved() const;
    // At start: remote login running only if it's on (and not past its time)
    void applyAtStart(bool strict);

    // For Control Panel, the shell and Security Center. networkId and
    // networkName are the network the computer is on now.
    QJsonObject status(const QString &networkId, const QString &networkName) const;

    // On or off; "" or why not. choices: {who: me|admins, keys: bool (keys
    // only), where: trusted|any, hours: 1|4|0 (never)} for remote login;
    // {ask: bool, can: use|see, where, hours} for remote desktop.
    QString setLogin(bool on, const QJsonObject &choices, uint uid, const QString &networkId, const QString &networkName, bool strict);
    QString setDesktop(bool on, const QJsonObject &choices, uint uid, const QString &networkId, const QString &networkName, bool strict);
    // "Keep on longer": as long again as first chosen
    void keepOn(const QString &which);
    // Zirah Remote: how long a session whose line dropped is kept for its app
    // to come back with its one-time key (CONTRACT.md "Coming back"), in
    // seconds: 2 minutes to 8 hours, 10 minutes unless the owner chose
    static constexpr int kComeBackLeast = 120, kComeBackMost = 8 * 3600, kComeBackDefault = 600;
    int comeBack() const { return m_comeBack; }
    void setComeBack(int seconds);
    // Strict, or anything else that ends all remote access at once
    void allOff(const QString &why);
    // Travel mode: all of it off, and back as it was when the trip is over (what
    // would have ended by itself meanwhile stays off)
    void hold(bool on, bool strict);
    bool held() const { return !m_held.isEmpty(); }
    // Ends one remote login (a logind session id); false if it isn't one
    bool disconnect(const QString &session);

    // The ports to open on this network: TCP (remote login), UDP (Zirah Remote)
    QList<quint16> ports(const QString &networkId) const;
    QList<quint16> portsUdp(const QString &networkId) const;
    // The same, on a network counted as trusted (a tailnet the person let in)
    QList<quint16> portsTrusted() const;
    QList<quint16> portsTrustedUdp() const;

    // Zirah Remote. Pairing: open for 5 minutes (may: use|see, what the app
    // may do), closed by the shell when it paired or gave up, or by anyone
    QString openPairing(uint uid, const QString &may);
    void closePairing(const QString &why);
    // The shell paired an app while pairing was open: saved; "" or why not
    QString paired(uint uid, const QJsonObject &app);
    // Forget an app, or change what it may do (see needs no password, use does)
    bool forgetApp(const QString &key);
    bool setAppMay(const QString &key, const QString &may);
    // This computer's keys for it (the shell's, made by its door the first time)
    QByteArray keys(uint uid) const;
    bool saveKeys(uint uid, const QByteArray &json);
    // What the shell's door says now: {print, sessions: [{name, system, address, since, can}]}
    void doorState(uint uid, const QJsonObject &state);
    // A line for Security Center from the shell's door
    void doorLog(uint uid, const QString &text);
    // Someone is connected through Zirah Remote now (as the shell's door says)
    bool viewing() const { return m_desktop.on && !m_door.value(QLatin1String("sessions")).toArray().isEmpty(); }
    // The apps paired for this person, with their ML-DSA keys (the door's)
    QJsonArray apps(uint uid) const { return appsOf(uid); }
    // Every 2 seconds: turns off at the time chosen, notices logins
    void tick();

    // Networks you trust (Control Panel > Network > a network's details, or
    // turning remote access on "only on networks you trust"): remote access
    // can be reached there. {id: name}
    bool trusted(const QString &networkId) const { return m_trusted.contains(networkId); }
    void setTrusted(const QString &networkId, const QString &name, bool on);

signals:
    void changed();
    void logged(const QString &kind, const QString &text);

private:
    struct Part {
        bool on = false;
        uint owner = 0;           // who turned it on
        qint64 until = 0;         // 0: never
        int hours = 4;
        QString where = QStringLiteral("trusted");
        QJsonArray networks;      // the networks it may be reached on (where = trusted)
        QJsonObject choices;
    };
    struct Session { QString id, user, from; qint64 since = 0; };

    bool reachable(const Part &p, const QString &networkId) const;
    void stopLogin(const QString &why);
    void writeSshChoices();
    void refreshSessions();
    QString fingerprint() const;
    static Part partFrom(const QJsonObject &choices, uint uid, const QString &networkId);
    static QString describe(const Part &p, const QString &networkName);
    static QJsonArray publicApps(const QJsonArray &apps);
    void forgetUnused(qint64 t);

    QJsonArray appsOf(uint uid) const { return m_apps.value(QString::number(uid)).toArray(); }

    Part m_login, m_desktop;
    QJsonObject m_apps;           // uid → [{ed25519, mldsa, name, system, may, since}]: apps paired for Zirah Remote
    qint64 m_pairUntil = 0;       // pairing is open until then (not saved: ends with the service)
    QString m_pairMay;
    QJsonObject m_door;           // the shell's door now (not saved)
    QJsonObject m_held;           // {login, desktop}: what was on when travelling began
    QJsonObject m_trusted;        // network id → its name
    int m_comeBack = kComeBackDefault;   // seconds a dropped Zirah Remote session is kept
    QList<Session> m_sessions;    // remote logins now (logind sessions of sshd)
    QHash<QString, qint64> m_since;
    mutable QString m_fingerprint;
};
