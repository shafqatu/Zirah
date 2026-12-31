#pragma once
// Remote desktop, the session's side: Zirah Remote (src/remote/CONTRACT.md).
// Control Panel > Sharing turns it on; the security service keeps the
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
//     one address in ten minutes, then that address is ignored for ten
//   - no question on this screen: a paired app's key skips it (decided on
//     the Zirah Remote boards); the password each time, and Screen shared
//     with Stop in the top bar, always stand
//   - letting in: the screen's program (zirah-remote-desktop, walled, no
//     network) gets one end of a socket pair, the line the other; to see
//     only, or to see and use, never more than the app was paired for
//
// "Screen shared" in the top bar lists who is connected, with Stop.
#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QJsonObject;
class QProcess;
class QQmlEngine;
class QSocketNotifier;
class QTimer;

class RemoteDesktop : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(RemoteDesktop)
    QML_SINGLETON
    Q_PROPERTY(bool on READ on NOTIFY changed)
    // Who is connected now: [{id, address, since, can: use|see}] (address
    // is the app's name and where it is)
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
    // Ends one connection, or all of them
    Q_INVOKABLE void stop(const QString &id);
    Q_INVOKABLE void stopAll();
    // The top bar's Turn off: the other computer's microphone, here (remotesound.h)
    Q_INVOKABLE void micOff(const QString &id);

signals:
    void changed();

private:
    enum class State { SigningIn, Checking, Letting, Live, Ending };
    struct Conn {
        QString address, name, system, key, may, can;   // may: what the app was paired for; can: what it got
        State state = State::SigningIn;
        int wrong = 0;
        qint64 since = 0;
        QProcess *check = nullptr;         // its password, being checked
        QTimer *timer = nullptr;           // ending: gone if the line doesn't say bye
        QProcess *screen = nullptr;        // zirah-remote-desktop, once let in
        int control = -1;                  // the line to it (a SOCK_SEQPACKET pair)
        QSocketNotifier *notifier = nullptr;
        QStringList desk;                  // for work: what the app and the line both do (remotedesk.h)
        bool screenLive = false, deskOn = false;
        int sound = -1;                    // see and use: the sound socket's end for the sound helper (remotesound.h), until it starts
        int clip = -1;                     // see and use: the clipboard socket's end (remoteclip.h), until it's live
    };

    // the line
    void fetchDoor(bool start);
    void startLine(const QByteArray &keys);
    void stopLine(const QString &why, bool atOnce);
    void lineGone();
    void fromLine();
    bool toLine(const char *kind, const QJsonObject &body, int fd = -1);
    void lineSaid(const QByteArray &kind, const QJsonObject &body, QByteArray &rest);
    QJsonArray peers() const;
    // pairing
    void openPairing();
    void endPairing();
    // people
    void hello(const QJsonObject &body);
    void checkPassword(const QString &id, QByteArray &password);
    void checked(const QString &id, bool ok);
    void letIn(const QString &id, const QString &can);
    void fromScreen(const QString &id);
    void forWork(const QString &id);   // once the line and the screen's program both said live
    void end(const QString &id, const QString &why);
    void gone(const QString &id);
    bool ignored(const QString &address);
    QStringList screenArgs(const QString &can) const;
    QString mayOf(const QString &keyId) const;
    // the security service
    void tellSecurity();
    void log(const QString &text);

    bool m_wanted = false, m_on = false, m_fetching = false;
    qint64 m_until = 0;
    QString m_can = QStringLiteral("use"), m_network, m_appsSeen, m_print;
    QJsonArray m_apps;                     // paired apps, with their ML-DSA keys (the security service's)
    // the line
    QProcess *m_line = nullptr;
    int m_lineFd = -1;
    QSocketNotifier *m_lineNotifier = nullptr;
    QList<qint64> m_lineStarts;
    // pairing: open until (the security service's), the six numbers (here only)
    qint64 m_pairUntil = 0;
    QString m_pairMay, m_code;
    QHash<QString, QTimer *> m_pairAsks;   // "remote-pair-<the line's id>" → its 30 seconds
    // people, by the line's id for the connection
    QHash<QString, Conn> m_conns;
    QHash<QString, QList<qint64>> m_wrong;   // address → when
    QHash<QString, qint64> m_blocked;                     // address → until
    QHash<QString, qint64> m_logged;                      // what was said to Security Center → when
};
