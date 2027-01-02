// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QObject>
#include <QString>
#include <QStringList>

#include <algorithm>

#include "remoterules.h"

class QTimer;

// Remote access, as Control Panel > Remote access shows it (the canvas board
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

    // What it keeps: SAVED in state.json, in the shape 0.9.13 reads and
    // writes back (it keeps only the names it knows); WHERE, the relay's
    // where, as kept in a file of its own (whereSaved); and WORK, the rules
    // for work (W9, A13: this Zirah's own rules, the company's log server,
    // the company's file in force and the serials seen), in a file of its
    // own beside it that 0.9.13 never opens: going back to 0.9.13 and
    // forward again loses none of it. No WORK (a first start after 0.9.13):
    // everything on, no company file seen
    void load(const QJsonObject &saved, const QJsonObject &where = {}, const QJsonObject &work = {});
    QJsonObject saved() const;
    // Where the relay is, kept in a file of its own, relay-where.json in the
    // service's folder ({"host", "key", "where", "guessed"?, "mixed"?}; {}
    // for none, or a relay by its numbers): 0.9.13 writes state.json again
    // with only what it knows, and "relay" as it takes it, but never this
    // file, so going back and forth keeps what an administrator said. Used
    // only for the same host and key
    QJsonObject whereSaved() const;
    QJsonObject savedWork() const;
    // WORK's file (the service: remote-work.json beside state.json; "" in the
    // tests: kept in memory only)
    QString workFile;
    // It, as read at start, for load(): {} when there's none (a first start).
    // One that's there but can't be read, or isn't a JSON object, is damaged:
    // moved aside to remote-work.json.damaged (the last one only; nothing
    // writes over it), said once the service is up, and what's returned has
    // every part off, only administrators pairing and no log server, and
    // no serials seen (the company's next signed file is taken), until an
    // administrator sets the rules again (workDamaged). No file but a
    // .damaged one: the same, as the service may have stopped before writing
    QJsonObject readWork();
    // WORK written to its file when it changed; false if it couldn't be (or a
    // damaged one couldn't be moved aside), and it's tried again next time
    bool saveWork();
    bool workDamaged() const { return m_workDamaged > 0; }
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
    int comeBack() const { return companySets(QStringLiteral("comeBack")) ? m_company.file.rules.comeBack : m_comeBack; }
    void setComeBack(int seconds);
    // Zirah Remote: a session ends this long after it signed in (CONTRACT.md
    // "Long days"), in seconds: an hour to a day, or 0, never (the default).
    // A session that came back after a drop keeps its first sign-in's time
    static constexpr int kEndAfterLeast = 3600, kEndAfterMost = 24 * 3600;
    static int endAfterOf(int seconds) { return seconds <= 0 ? 0 : std::clamp(seconds, kEndAfterLeast, kEndAfterMost); }
    // (A ends sessions sooner than B: 0 is never)
    static bool endsSooner(int a, int b) { return a != 0 && (b == 0 || a < b); }
    int endAfter() const { return companySets(QStringLiteral("endAfter")) ? m_company.file.rules.endAfter : m_endAfter; }
    void setEndAfter(int seconds);
    // Zirah Remote's second step at sign-in (secondstep.h), the person's own.
    // Its secret is kept in kKeys/<uid>.second (root's, 0600), written once
    // when it's set up; who it's asked of and the last step used are in this
    // service's settings (saved()). require: off, all (every paired app) or old
    // (apps paired more than 30 days ago). Setting it up: begin (a new secret,
    // waiting 10 minutes for its first six numbers, for the program that began
    // it), then confirm with them, which saves it and asks it of every app
    static constexpr qint64 kOldAfter = 30LL * 24 * 3600;
    // {set, require, made}: a file there that can't be read is set, asked of
    // every app (and its numbers are never right: Remove it)
    QJsonObject secondStep(uint uid) const;
    QString beginSecondStep(uint uid, const QString &caller, QString *link, QString *typed);
    QString confirmSecondStep(uint uid, const QString &caller, const QString &code);
    QString setSecondStepRequire(uint uid, const QString &require);
    bool removeSecondStep(uint uid);
    // Asked of this paired app now (its key id: the first 8 bytes of its
    // Ed25519 key's SHA-256, hex)? The shell's door asks after a right
    // password, so it never decides by an old status
    bool secondStepAsked(uint uid, const QString &keyId) const;
    // The six numbers an app (key id) typed, from the shell's door: "" when
    // right, else why not: wrong, none (nothing set up, or its file can't be
    // read), too-many. 10 wrong within 10 minutes from one app, and none of
    // its own are taken for 10 minutes, then 20, 40… up to a day, until it
    // types right ones; 20 from all apps together, and none at all (the same
    // way). Slow guessing gets nowhere, and the person's other apps still work
    QString checkCode(uint uid, const QString &keyId, const QString &code);
    // off < old < all: asking more of every app
    static bool asksMore(const QString &from, const QString &to);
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
    // Zirah Remote for networks without UDP: whether TCP 443 may be sent to
    // its line's TCP port (4741) here (the firewall's remote_web), as remote
    // desktop is on here. The service does it only for the line itself.
    bool webDoor(const QString &networkId) const;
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
    // A line for Security Center from the shell's door; kind: what it's about
    // (in, out, refused, files, send, print, clipboard, sound, mic…), for the
    // company's log (remotelog.h)
    void doorLog(uint uid, const QString &text, const QString &kind = QStringLiteral("door"));
    // Someone is connected through Zirah Remote now (as the shell's door says)
    bool viewing() const { return m_desktop.on && !m_door.value(QLatin1String("sessions")).toArray().isEmpty(); }
    // The apps paired for this person, with their ML-DSA keys
    QJsonArray apps(uint uid) const { return appsOf(uid); }
    // Each pairing's knock secret (CONTRACT.md "A knock of its own"): 32
    // random bytes, made here when the app is paired (paired() again: a new
    // one) or, for a pairing from before, the first time the door asks; kept
    // in kKeys/<uid>.knock-<its Ed25519 key> (root's, 0600, in the 0700
    // folder) with the "since" of the pairing it was made for, never in
    // saved(); wiped and gone when the app is forgotten (by hand or after 6
    // months unused), and at load() when its app isn't paired; made again for
    // a pairing still "old" that it wasn't made for (paired again on 0.9.13,
    // which keeps the files).
    // An app's "knock" is "old" until the door says it holds it (knockHeld),
    // then "own": the public key no longer knocks for it. The door's apps
    // (RemoteDoor): each with "knockSecret" (64 hex) and "own", without "knock"
    QJsonArray doorApps(uint uid);
    // The shell's door says this paired app holds its knock secret: false if
    // it isn't paired or has none here
    bool knockHeld(uint uid, const QString &key);
    // Every 2 seconds: turns off at the time chosen, notices logins
    void tick();
    uint desktopOwner() const { return m_desktop.owner; }
    bool desktopOn() const { return m_desktop.on; }

    // Zirah Remote through a relay that a company (or the person) runs itself,
    // zirah-relay (CONTRACT.md "Through a relay"): its host (a name or an
    // address), its UDP port (443 unless said; TCP to it is always 443) and
    // its Ed25519 key in full. Setting it takes the administrator's password,
    // removing it doesn't. The line never looks up a name: while remote
    // desktop is on, the host is looked up here (lookUp, which the service
    // answers with lookedUp: each 10 minutes, when the network changes, and
    // each minute while it isn't found), and the firewall lets the line reach
    // exactly those addresses (Service::lineRules). Only where remote desktop
    // may be reached: on a network it isn't on (turned on for trusted
    // networks only), the line has no relay and the name isn't asked there
    struct Relay {
        QString host;   // a name in small letters, or an address (no brackets)
        int port = 443;
        QString key;    // 64 hex digits, small letters
        // A name's: "office" (it leads inside the office) or "internet";
        // "" for numbers, or a name set before Zirah asked (0.9.13) until
        // its first lookup; guessed: taken from that lookup, not yet said
        // by an administrator; mixed: that lookup's answers were of both
        // kinds, so only its internet ones are used till then
        QString where;
        bool guessed = false;
        bool mixed = false;
        bool operator==(const Relay &o) const
        {
            return host == o.host && port == o.port && key == o.key && where == o.where && guessed == o.guessed && mixed == o.mixed;
        }
    };
    static constexpr int kRelayPort = 443;
    // (the line tries the first four: the firewall lets it reach no more)
    static constexpr int kRelayAddresses = 4;
    static constexpr int kRelayLookEvery = 600, kRelayLookAgain = 60;
    // A setting {host, port, key, where?, guessed?} checked: "" (and *out,
    // made plain) or why not
    static QString checkRelay(const QJsonObject &in, Relay *out);
    // The one check (CONTRACT.md "Inside or outside, once"): whether an
    // address the name of the relay with KEY led to is kept, the relay
    // being WHERE ("office" or "internet"): "" yes; else what it is
    // instead, "office" or "internet", or "no" where no relay is (loopback,
    // link-local, this computer's own: linerules::addressKind's "")
    static QString relayKeeps(const QHostAddress &address, const QString &key, const QString &where);
    // The addresses a lookup found that the line may be given: those
    // relayKeeps keeps (IPv4 in IPv6 as IPv4), each once, at most
    // kRelayAddresses; those of KEEP that are among them first (name
    // servers that turn five or more round then give the line the same
    // ones). *KEPT_OUT: the other kind, when some were
    static QList<QHostAddress> usable(const QList<QHostAddress> &found, const QString &where, const QList<QHostAddress> &keep = {},
                                      const QString &key = QString(), QString *keptOut = nullptr);
    // "ip:port" or "[ip6]:port", as the line takes them
    static QString withPort(const QHostAddress &a, int port);
    // {host, port, key}, or {} to remove: "" or why not
    QString setRelay(const QJsonObject &in, uint uid);
    bool hasRelay() const { return !m_relay.host.isEmpty(); }
    Relay relay() const { return m_relay; }
    // The relay's addresses now ("ip:port"), and the same without ports;
    // never one that is this computer's own now (looked at each time)
    QStringList relayAddresses() const;
    QStringList relayIps() const;
    // Whether the line goes through the relay on networkId: a relay, and
    // remote desktop on, on any network (with "none" too: a network with
    // IPv6 alone is "none"), or on for trusted ones and networkId is one
    bool relayUsed(const QString &networkId) const;
    // Whether the line may reach the relay now: used there, and addresses
    bool relayActive(const QString &networkId) const { return relayUsed(networkId) && !relayIps().isEmpty(); }
    // {name, addresses, key}, as the shell starts the line with (RemoteDoor,
    // with relayUsed); {} with none
    QJsonObject relayForLine() const;
    // Every 2 seconds, with the network the computer is on now
    void relayTick(const QString &networkId);
    // lookUp's answer: what it found, or an error's name (resolved's)
    void lookedUp(quint64 ask, const QList<QHostAddress> &found, const QString &error);
    // This computer's own Ed25519 key for Zirah Remote (uid's: its door made
    // it the first time), 64 hex; "" when there's none yet or it can't be read
    QString ownKey(uint uid) const;
    // Its print, as the app shows it when it pairs (the line's keys.rs print_of), from
    // the same saved keys: empty while none were ever made
    QString ownPrint(uint uid) const;

    // ---- Zirah Remote's rules for work (remoterules.h; CONTRACT.md "Rules";
    // remotework.cpp) ----
    // This Zirah's own: clipboard, files, printing, sound, microphone, who may
    // pair, where the log goes (and comeBack, endAfter above); a company's
    // signed file in /etc/zirah/remote sets any of them instead, and what it
    // sets nobody changes here. The rules in force, each the company's or its own:
    remoterules::Rules rules() const;
    remoterules::Rules ownRules() const;
    // Whether the company's file in force sets this one
    bool companySets(const QString &name) const { return m_company.inForce && m_company.file.set.contains(name); }
    // {the rules in force, own: {…}, set: [names the company sets], off: [the
    // parts off, as the line names them], company: {state, why, name, serial,
    // key, unknown, forget, since}, damaged: since when its rules couldn't be
    // read and damagedFile: where that file is kept, only then}; the service
    // adds log: {…} (remotelog.h)
    QJsonObject rulesStatus() const;
    // A change to this Zirah's own rules ({name: value}) checked: "" and *to
    // (its own rules with the change), or why not: a name it doesn't know, a
    // wrong value, or one the company's file sets (refused whole)
    QString checkRules(const QJsonObject &change, remoterules::Rules *to) const;
    // Whether TO asks only less than its own rules now, in all it changes:
    // then anyone at the computer may; else the administrator (remoterules::less)
    bool rulesLess(const remoterules::Rules &to) const;
    // Of those, one that shortens the come-back time or the session limit:
    // it ends sessions others kept, so it takes the person's own password
    bool rulesShorter(const remoterules::Rules &to) const;
    // Made only once WORK is written with it: "" or why not (it couldn't be
    // saved, and the rules in force stay as they were). ADMIN: an
    // administrator's yes (remote-rules), which ends workDamaged
    QString setRules(const remoterules::Rules &to, uint uid, bool admin = true);
    // The company's key from Control Panel ("Use a company key…", the
    // administrator's): written to company.pub as 64 hex digits; "" takes it
    // away (and with it the company's rules). "" or why not
    QString setCompanyKey(const QString &text, uint uid);
    // /etc/zirah/remote looked at again (at start, and each tick: only when
    // a file's size, time or inode changed)
    void readCompany();
    // On the company's forget list: an app (its Ed25519 key, 64 hex) that
    // can't pair or connect while it's listed
    bool forgotten(const QString &ed25519) const;
    // (tests: another folder than /etc/zirah/remote, not root's)
    QString companyDir = remoterules::kDir;
    bool companyRootOnly = true;
    // The door's refused and microphone lines: so many a minute, the rest
    // counted in one line after (review L8; tests: a shorter minute)
    static constexpr int kFoldAfter = 4;
    int foldWindowMs = 60 * 1000;

    // Networks you trust (Control Panel > Network > a network's details, or
    // turning remote access on "only on networks you trust"): remote access
    // can be reached there. {id: name}
    bool trusted(const QString &networkId) const { return m_trusted.contains(networkId); }
    void setTrusted(const QString &networkId, const QString &name, bool on);

signals:
    void changed();
    // Only saved() changed (the second step's last step used): saved, nothing else
    void saveOnly();
    // (uid: only that person sees it in Security Center, and root; -1 anyone)
    void logged(const QString &kind, const QString &text, qint64 uid = -1);
    // Look up the relay's host (off this thread); answer with lookedUp(ask, …)
    void lookUp(quint64 ask, const QString &host);
    // A Zirah Remote line for the company's log (remotelog.h): what it's
    // about (RFC 5424's MSGID), its words, notice or warning
    // A line for the company's log: `door`, the shell's (RemoteDoorLogAs);
    // else this service's own
    void workLine(const QString &kind, const QString &text, bool warning, bool door);
    // The rules in force changed (the line, the shell, the log, the firewall)
    void rulesChanged();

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
    static QJsonArray publicApps(uint uid, const QJsonArray &apps);
    void forgetUnused(qint64 t);

    QJsonArray appsOf(uint uid) const { return m_apps.value(QString::number(uid)).toArray(); }

    // The knock secrets' files (doorApps)
    static QString knockFile(uint uid, const QString &ed25519);
    static QString knockOf(const QJsonObject &app);
    // "<64 hex digits>\n<since>\n": its 64 hex digits (the caller wipes them)
    // and in made the since of the pairing it was made for, or nothing
    static QByteArray readKnock(uint uid, const QString &ed25519, qint64 *made = nullptr);
    static bool knockMissing(uint uid, const QString &ed25519);      // no file at all (not one that can't be read)
    static bool makeKnock(uint uid, const QString &ed25519, qint64 since);
    static void wipeKnock(uint uid, const QString &ed25519);
    void pruneKnocks();

    struct Second {
        QByteArray key;               // wiped when this goes
        qint64 last = -1;             // the last time step used (each code once)
        qint64 made = 0;
        QString require = QStringLiteral("all");
        ~Second();
    };
    // 1: read; 0: no file (not set up); -1: there but unreadable or broken
    int readSecond(uint uid, Second *out) const;
    bool writeSecondKey(uint uid, const QByteArray &key, qint64 made);
    struct Pending { QByteArray key; QString caller; qint64 until = 0; int wrong = 0; };
    struct CodeLock { QList<qint64> wrong; qint64 until = 0; int level = 0; };
    // (true: locked now; a wrong one counted, and locked when there are enough)
    bool locked(CodeLock &lock, qint64 t) const;
    bool countWrong(CodeLock &lock, qint64 t, int enough);
    void prunePending();

    Part m_login, m_desktop;
    QJsonObject m_apps;           // uid → [{ed25519, mldsa, name, system, may, since}]: apps paired for Zirah Remote
    qint64 m_pairUntil = 0;       // pairing is open until then (not saved: ends with the service)
    QString m_pairMay;
    QJsonObject m_door;           // the shell's door now (not saved)
    QSet<QString> m_knockSaid;    // "uid/ed25519/lost" or "…/unread": a secret the log said it lacks, once (not saved)
    QJsonObject m_held;           // {login, desktop}: what was on when travelling began
    QJsonObject m_trusted;        // network id → its name
    int m_comeBack = kComeBackDefault;   // seconds a dropped Zirah Remote session is kept
    int m_endAfter = 0;                  // seconds after signing in a Zirah Remote session ends (0: never)
    QList<Session> m_sessions;    // remote logins now (logind sessions of sshd)
    QHash<uint, Pending> m_pendingSecond;    // a second step being set up (not saved)
    // "uid/key id" and "uid": wrong six numbers lately, and the lock they made
    // (a map: checkCode holds two of them while it adds and removes others)
    QMap<QString, CodeLock> m_wrongCodes;
    QJsonObject m_second;                    // uid → {require, last}: the second step's (saved; its secret isn't)
    QHash<uint, qint64> m_usedStep;          // the last step used, also in memory (a failed write can't let a code in twice)
    QHash<QString, qint64> m_since;
    mutable QString m_fingerprint;

    // The relay (saved), what its lookups found (not saved: looked up again),
    // and its link as the shell's door said (state, why, via, address, since)
    struct RelayLine { QString state, why, via, address; qint64 since = 0; };
    void relayGone();
    void askRelay();
    // The line's word on its link (from the shell's door): true when it changed
    bool relayFromDoor(const QJsonObject &said);
    QString relayShown() const;
    // A relay's name set before Zirah asked where it is: where, by FOUND
    void guessWhere(const QList<QHostAddress> &found);
    Relay m_relay;
    QString m_relayKeptOut;        // the other kind its name's answers were, when some were kept out ("" none)
    QList<QHostAddress> m_relayIps;
    QString m_relayFound;          // "" not yet, yes, no (the name has none), failed (no answer)
    QString m_relayNet;            // the network when last looked at
    quint64 m_relayAsk = 0;        // the question waiting for its answer (0: none)
    quint64 m_relayAsks = 0;
    qint64 m_relayAskedAt = 0, m_relayNext = 0;
    bool m_relayToldFailed = false, m_relayToldUnreachable = false;
    bool m_relayHere = false;      // relayUsed when last looked (each tick)
    QStringList m_relayOwn;        // the relay's addresses that were this computer's own, last looked
    RelayLine m_relayLine;
    // (Security Center's lines on the link: at most kRelayLines an hour of
    // each kind: 0 linked, lost and can't reach, 1 refused, 2 refused as its
    // key isn't the one given, so the warning that someone may be in between
    // is never pushed out by the others)
    static constexpr int kRelayLines = 8;
    qint64 m_relayLinesFrom[3] = {0, 0, 0};
    int m_relayLines[3] = {0, 0, 0};
    bool relayMaySay(const QString &relay, int kind);
    struct OwnKey { qint64 size = -1, mtime = 0; QString key, print; };
    mutable QHash<uint, OwnKey> m_ownKeys;

    // The rules (remotework.cpp). Its own, but comeBack and endAfter (above)
    remoterules::Rules m_own;
    // The company's file: the last look at the folder, the file in force
    // (kept, with its key and signature, so a broken one later leaves it in
    // force, and it's checked again at start), the highest serial taken with
    // each key (key print → {serial, sha256}: an older file can't come back)
    struct Company {
        remoterules::Read look;
        remoterules::File file;
        bool inForce = false;
        QByteArray key, json, sig;
        qint64 since = 0;
        QByteArray stamp;
    };
    Company m_company;
    QJsonObject m_companySeen;
    // WORK's file: since when its rules are all off for a damaged one (0: not
    // damaged), whether it may be written (not while a damaged one couldn't
    // be moved aside), what's in it, and what's said once the service is up
    qint64 m_workDamaged = 0;
    bool m_workWritable = true;
    QJsonObject m_workWritten;
    bool m_workFailSaid = false;
    QJsonObject workJson(const remoterules::Rules &own, qint64 damaged) const;
    bool writeWork(const QJsonObject &work);
    bool m_doorWork = false;   // (a door line: it goes to the company's log with the door's kind)
    void doorLine(const QString &kind, const QString &line, bool door);
    // (refused and microphone lines past kFoldAfter this minute: counted)
    struct Fold
    {
        qint64 since = 0;   // (this minute's start, ms)
        int said = 0, more = 0;
    };
    QHash<QString, Fold> m_fold;   // "refused", "mic"
    QTimer *m_foldTimer = nullptr;
    void foldSay(const QString &kind);
    void startWork();
    void loadWork(const QJsonObject &work);
    void takeCompany(const remoterules::Read &r, bool quiet);
    void companyGone(const QString &why);
    void forgetListed();
    void work(const QString &kind, const QString &text, bool warning = false);
    static qint64 timeNow();
    static QString nameOf(uint uid);
};
