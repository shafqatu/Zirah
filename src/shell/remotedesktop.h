#pragma once
// Remote desktop, the session's side: Zirah Remote (src/remote/CONTRACT.md).
// Control Panel > Remote access turns it on; the security service keeps the
// switch, the end time, the firewall, the apps paired with this computer and
// this computer's keys for it (src/securityd/remote.h).
//
// While it's on for this person, the shell keeps the door: it starts the line
// (zirah-remote-line behind zirah-seal, spec "remote-line": the network and
// nothing else) with this socket on its stdin, and decides everything about
// people there:
//
//   - pairing: Control Panel opens it (administrator password, 5 minutes);
//     the six numbers are made here and shown on this screen's card at the
//     top right, never sent anywhere else. When an app has them right, the
//     same card asks "Pair?" with four words both sides show
//   - signing in: a paired app's password is checked with PAM for this
//     account only (zirah-remote-desktop-check); 3 tries a connection, 5 from
//     one app (its key) and 5 from one address (an IPv6 /64) in ten minutes,
//     then that app and that address are ignored for ten; through the relay
//     none by the address it says, 20 through it in all (remotetries.h)
//   - no question on this screen: a paired app's key skips it (decided on
//     the Zirah Remote boards); the password each time, and Screen shared
//     with Stop in the top bar, always stand
//   - letting in: the screen's program (zirah-remote-desktop, walled, no
//     network) gets one end of a socket pair, the line the other; to see
//     only, or to see and use, never more than the app was paired for
//   - coming back (CONTRACT.md "Coming back"): once in, an app that offers it
//     gets a one-time key; only its SHA-256 stays here, in memory. When the
//     line drops (not when the app leaves), the session is kept for the time
//     chosen in Remote access (10 minutes unless the owner chose 2 minutes to 8
//     hours): the same paired app comes back with the key instead of the
//     password, and gets a new key. Never after the shell restarts
//   - through a relay (CONTRACT.md "Through a relay"; remoterelay.h): with
//     one set, the line starts behind spec "remote-line-relay" and keeps a
//     link to it; another relay, or none, starts the line again
//
// "Screen shared" in the top bar lists who is connected, with Stop.
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "remotetries.h"

class QJSEngine;
class QProcess;
class QQmlEngine;
class QSocketNotifier;
class QTimer;
class RemoteCover;

class RemoteDesktop : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(RemoteDesktop)
    QML_SINGLETON
    Q_PROPERTY(bool on READ on NOTIFY changed)
    // Who is connected now: [{id, address, since, can: use|see, away, until}]
    // (address is the app's name and where it is; away: its line dropped and
    // the session is kept for it until then)
    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY changed)

public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit RemoteDesktop(QObject *parent);
    ~RemoteDesktop() override;
    static RemoteDesktop *instance();
    static RemoteDesktop *create(QQmlEngine *, QJSEngine *);

    bool on() const { return m_on; }
    QVariantList sessions() const;

    // The security service's state for remote desktop (Status().remote)
    void apply(const QVariantMap &remote);
    // Pairing: the Pair question's answer; Stop pairing on the numbers' card
    void pairAnswer(const QString &question, bool ok);
    void closePairing();
    // Control Panel's Try again, for a door whose line stopped too often
    // (m_stopped): started again, nothing else changed
    void tryAgain();
    // Ends one connection, or all of them
    Q_INVOKABLE void stop(const QString &id);
    Q_INVOKABLE void stopAll();
    // The top bar's Turn off: the other computer's microphone, here (remotesound.h)
    Q_INVOKABLE void micOff(const QString &id);

signals:
    void changed();

private:
    // (Numbers: the password was right, the six numbers of its second step
    // are asked for; CheckingNumbers: the security service checks them)
    enum class State { SigningIn, Checking, Numbers, CheckingNumbers, Letting, Live, Away, Ending };
    struct Conn {
        QString address, name, system, key, may, can;   // may: what the app was paired for; can: what it got
        bool overTcp = false;   // the same line over TCP 443, where its network lets no UDP through
        QString path;           // hello's: "" (UDP), tcp, relay or relay-tcp (the app's way to the relay)
        State state = State::SigningIn;
        int wrong = 0;
        qint64 since = 0;
        QProcess *check = nullptr;         // its password, being checked
        QTimer *timer = nullptr;           // ending: gone if the line doesn't say bye
        QProcess *screen = nullptr;        // zirah-remote-desktop, once let in
        int control = -1;                  // the line to it (a SOCK_SEQPACKET pair)
        QSocketNotifier *notifier = nullptr;
        bool comeBack = false;             // the app offered coming back
        bool secondStep = false;           // the app offered the second step (six numbers)
        bool passedSecond = false;         // it typed the six numbers right (for the log)
        bool toldWrong = false;            // the person here was told: the password, without the numbers
        quint64 asking = 0;                // the security service's answer awaited (to this, not an older one)
        bool cameBack = false;             // it came back with its key (since is the first time's)
        bool lineStopped = false;          // the line stopped its screen: the line's bye, a moment later, says why
        QByteArray backHash;               // SHA-256 of the come-back key the app surely has (it said it got it, or came back with it)
        QByteArray nextHash;               // SHA-256 of the newest key, given but not yet confirmed (both work until it is)
        qint64 awayUntil = 0;              // State::Away: kept until then
        qint64 endsAt = 0;                 // the owner's limit ends it then (0: never); a come-back keeps it
        QStringList desk;                  // for work: what the app and the line both do (remotedesk.h)
        QStringList off;                   // the rules' parts off for it: at let-in, and each turned off since (never fewer)
        bool screenLive = false, deskOn = false;
        int sound = -1;                    // see and use: the sound socket's end for the sound helper (remotesound.h), until it starts
        int clip = -1;                     // see and use: the clipboard socket's end (remoteclip.h), until it's live
        bool throughRelay() const { return path.startsWith(QLatin1String("relay")); }
        // whom its wrong tries count against (remotetries.h)
        remotetries::Who who() const;
        // where it came from, for Security Center: through the relay, "… (as the relay says)"
        QString from() const;
        QStringList twins;                 // covered: the twins it was last named (--screens, then "screens")
        QByteArray secret;                 // its password, until the covered screen has had it (remotecover.h)
        bool forService = false;           // its line let go while the security service starts again: kept across (lineAwayForService)
        // For the company's log: copies both ways (text and pictures), told
        // every few minutes while they go and at the session's end, never
        // what they were; its microphone as last said
        int copiesIn = 0, copiesOut = 0, picturesIn = 0, picturesOut = 0;
        int copiesSaid = 0;                // (of those, how many the last line counted)
        qint64 copyBytesIn = 0, copyBytesOut = 0, pictureBytesIn = 0, pictureBytesOut = 0;
        bool micWas = false;
    };
    // (the lines of it: the parts it works with, the copies summed up)
    void logParts(const QString &id);
    void logCopies(Conn &c, bool soFar = false);
    void countCopies();                    // every few minutes while copies go (m_copyCount)

    // the line
    void fetchDoor(bool start);
    void startLine(const QByteArray &keys, const QJsonObject &relay);
    void stopLine(const QString &why, bool atOnce);
    // Another relay, or none: the line stops, and starts again once it's gone
    void restartLine();
    void lineGone();
    void fromLine();
    bool toLine(const char *kind, const QJsonObject &body, int fd = -1, const QByteArray &secret = QByteArray());
    // Through a relay: the security service holds the line to it in the
    // kernel's firewall (FenceRemoteLine), then it gets start and what came
    // meanwhile (m_held); if it can't, the line is stopped, never started
    void fenceLine(QProcess *line);
    void dropHeld();
    bool m_lineHeld = false;               // this line was held, and had start
    bool m_lineLeaving = false;            // sent away for the security service (lineAwayForService)
    // Through a relay, the security service gone: the line goes (SIGTERM: it
    // says "service-away" to the apps first), and the sessions whose apps can
    // come back are kept for the next line, under ids of the shell's own
    // (keepForNewLine: that line's ids start again at remote-1)
    void lineAwayForService();
    void keepForNewLine(const QString &id);
    int m_keptIds = 0;
    // Why the door couldn't open, for Control Panel (RemoteDoorState's
    // "trouble"): user-manager (systemd-run couldn't start the line's scope:
    // the person's own services don't answer), firewall (it couldn't be held
    // there), firewall-library (the library that writes its rules there,
    // libnftables, couldn't be loaded), stopped-often (5 times in 10 minutes,
    // none of them for one of those); "" while it's open or off
    QString m_trouble;
    // Its line stopped too often (linestops, remoterelay.h): not started
    // again till tryAgain, or till it's turned off and on (RemoteDoorState's
    // "stopped"; Control Panel says so, and the top bar's Remote isn't lit)
    bool m_stopped = false;
    void setTrouble(const QString &why);
    void lineSaid(const QByteArray &kind, const QJsonObject &body, QByteArray &rest);
    QJsonArray peers() const;
    // Each pairing's knock secret (CONTRACT.md "A knock of its own"): passed
    // to the line with its app (and whether it holds it), then dropped here;
    // the line's knock-held goes to the security service (RemoteKnockHeld)
    static void addKnock(const QJsonObject &app, QJsonObject &peer);
    void dropKnockSecrets();
    void knockHeld(const QString &key);
    // pairing
    void openPairing();
    void endPairing();
    // people
    void hello(const QJsonObject &body);
    void checkPassword(const QString &id, QByteArray &password);
    void checked(const QString &id, bool ok);
    // Signed in (the password, and the six numbers if asked): let in, the screen
    // unlocked and covered first when it's locked or nobody is here (remotecover.h)
    void admit(const QString &id);
    void letIn(const QString &id, const QString &can);
    void fromScreen(const QString &id);
    void forWork(const QString &id);   // once the line and the screen's program both said live
    void coverQuiet();                 // the cover's word on this Zirah's sound (remotecover.h quiet)
    void end(const QString &id, const QString &why);
    // said: Security Center's line ("" says "disconnected"); quiet: none
    void gone(const QString &id, const QString &said = QString(), bool quiet = false);
    // coming back
    void giveBackKey(const QString &id);
    void keep(const QString &id, const QString &why);
    void armKept(const QString &id, qint64 seconds);
    // Long days (CONTRACT.md): the owner's limit ends sessions; the app is told when
    void limits();
    void tellEnds(const QString &id);
    void comeBack(const QString &id, QByteArray &keyHex, bool leave);
    QStringList screenArgs(const QString &id, const QString &can) const;
    QString mayOf(const QString &keyId) const;
    // the second step (W10): asked of this app now? Then its six numbers, checked by the security service
    bool needsSecondStep(const QString &keyId) const;
    void askSecondStep(const QString &id);
    void secondStepDecided(const QString &id, quint64 asking, bool asked);
    void checkNumbers(const QString &id, QByteArray &code);
    void numbersChecked(const QString &id, quint64 asking, const QString &why);
    void tellWrongNumbers(Conn &c);
    void wrongTry(const QString &id, bool numbers);
    // the security service
    void tellSecurity();
    // A line for Security Center (and the company's log, with what it's
    // about: in, out, refused, dropped, rules, files, send, print, clipboard,
    // sound, mic; the security service's remotelog.h)
    void log(const QString &text, const QString &kind = QStringLiteral("door"));

    bool m_wanted = false, m_on = false, m_fetching = false;
    qint64 m_until = 0;
    // The security service not answering (starting again: an update, a
    // crash): the door stays as it was for this long, then shuts
    QTimer *m_serviceAway = nullptr;
    void serviceAway();
    QString m_can = QStringLiteral("use"), m_network, m_appsSeen, m_print;
    int m_keep = 600;                      // seconds a dropped session is kept (the security service's comeBack)
    int m_endAfter = 0;                    // seconds after sign-in a session ends (endAfter; 0: never)
    // Zirah Remote's rules for work (the security service's desktop.rules,
    // CONTRACT.md "Rules"): the parts off, as the line names them. The line
    // hears them ("start", "rules") and offers none of them; here none of
    // them starts for anyone, and turned off while someone is in, theirs
    // stop at once. A part turned on again is for connections from then
    QStringList m_off;
    void rulesNow(const QStringList &off);
    QTimer *m_limit = nullptr;             // at the next session's end (limits())
    QTimer *m_copyCount = nullptr;         // copies so far, every 5 minutes while any go
    bool m_secondSet = false;              // a second step is set up for this person (the security service's)
    quint64 m_asked = 0;                   // the last asking (Conn::asking)
    uint m_wrongNote = 0;                  // the notice: the password was typed, the six numbers weren't
    bool m_noteHooked = false;
    QString m_secondRequire = QStringLiteral("off");   // off | all | old (apps paired more than 30 days ago)
    QJsonArray m_apps;                     // paired apps, with their ML-DSA keys (the security service's)
    // the line
    QProcess *m_line = nullptr;
    QString m_lineUnit;                    // its scope's unit (killScope)
    int m_lineFd = -1;
    QSocketNotifier *m_lineNotifier = nullptr;
    QList<qint64> m_lineStarts;
    QList<QByteArray> m_held;              // start and what follows it, until the line's fence holds (fenceLine)
    // the relay the line has ({name, addresses, key}; {} none), its word on its
    // link ({state, why, via, address}), and a start again waiting for the old line
    QJsonObject m_relay, m_relayLink;
    // (the relay set, from the status, and the one the line's walls are for)
    QString m_relaySet, m_lineWalls;
    bool m_restarting = false;
    // pairing: open until (the security service's), the six numbers (here only)
    qint64 m_pairUntil = 0;
    QString m_pairMay, m_code;
    QHash<QString, QTimer *> m_pairAsks;   // "remote-pair-<the line's id>" → its 30 seconds
    // people, by the line's id for the connection
    QHash<QString, Conn> m_conns;
    remotetries::Tries m_tries;            // wrong passwords and numbers: by app, by place, through the relay
    QHash<QString, qint64> m_logged;                      // what was said to Security Center → when
    RemoteCover *m_cover;                                 // the covered screen (remotecover.h)
};
