#pragma once
#include "kernelnews.h"
#include "minuteclock.h"
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

// Talks to greetd over $GREETD_SOCK and lists the people who can log in.
// Exposed to QML as the singleton "Greeter".
class Greeter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList users READ users CONSTANT)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)        // idle, busy, error
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)    // what to tell the person
    Q_PROPERTY(QString prompt READ prompt NOTIFY stateChanged)      // current PAM prompt, if not a password
    Q_PROPERTY(QString timeText READ timeText NOTIFY clockChanged)
    Q_PROPERTY(QString dateText READ dateText NOTIFY clockChanged)
    Q_PROPERTY(QVariantMap network READ network NOTIFY factsChanged)
    Q_PROPERTY(QVariantMap battery READ battery NOTIFY factsChanged)
    Q_PROPERTY(QString keyboardLayout READ keyboardLayout CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(bool developmentBuild READ developmentBuild CONSTANT)
    Q_PROPERTY(bool canPower READ canPower CONSTANT)
    Q_PROPERTY(bool accelerated READ accelerated CONSTANT)
    // Fingerprint login: "", waiting, retry, missed, matched, password (the
    // finger broker's word, src/securityd/fingerbroker.h), the misses on this
    // try, and why a finger isn't offered now ("restart", "hours", "misses"…)
    Q_PROPERTY(QString finger READ finger NOTIFY fingerChanged)
    Q_PROPERTY(int fingerTries READ fingerTries NOTIFY fingerChanged)
    Q_PROPERTY(QString fingerNote READ fingerNote NOTIFY fingerChanged)

public:
    explicit Greeter(QObject *parent = nullptr);
    QVariantList users() const { return m_users; }
    QString state() const { return m_state; }
    QString message() const { return m_message; }
    QString prompt() const { return m_prompt; }
    QString timeText() const { return m_timeText; }
    QString dateText() const { return m_dateText; }
    QVariantMap network() const { return m_network; }
    QVariantMap battery() const { return m_battery; }
    QString keyboardLayout() const;
    QString version() const;
    bool developmentBuild() const;
    bool canPower() const { return true; }
    bool accelerated() const { return !qEnvironmentVariableIsSet("QT_QUICK_BACKEND"); }
    QString finger() const { return m_finger; }
    int fingerTries() const { return m_fingerTries; }
    QString fingerNote() const { return m_fingerNote; }

    Q_INVOKABLE void login(const QString &user, const QString &secret);
    /** Open the sign-in for this person before anything is typed, so a finger works at once. */
    Q_INVOKABLE void prepare(const QString &user);
    Q_INVOKABLE void answer(const QString &response);   // to a non-password prompt
    Q_INVOKABLE void cancel();
    // Lend it safely (src/lend/CONTRACT.md), after a restart while it's lent: the
    // two ways in. The borrower carries on with their PIN ("" when they have none)
    // through zirah-lendd, never greetd; the owner's password goes to zirah-lendd
    // first (it ends the lending), then signs them in as usual
    Q_INVOKABLE void continueLent(const QString &pin);
    Q_INVOKABLE void takeBackAndLogin(const QString &user, const QString &password);
    Q_INVOKABLE void restart();
    Q_INVOKABLE void shutDown();

signals:
    void stateChanged();
    void clockChanged();
    void factsChanged();
    void sessionStarted();
    void fingerChanged();

private slots:
    void fingerState(const QString &token, const QString &state, const QString &json);

private:
    // What each request was, so its reply is read as the answer to it:
    // greetd answers every request once, in the order sent.
    enum class Req { Create, Answer, Start, Cancel };
    struct Pending { Req kind; bool dropped; };

    bool ensureConnected();
    void send(const QJsonObject &msg, Req kind);
    void sendCancel();
    void readIncoming();
    void handle(const QJsonObject &reply);
    void setState(const QString &s, const QString &m = {}, const QString &p = {});
    void loadUsers();
    void tick();
    void refreshFacts();

    QLocalSocket m_socket;
    QByteArray m_buffer;
    QList<Pending> m_pending;
    QVariantList m_users;
    QString m_state = "idle", m_message, m_prompt, m_secret, m_user;
    bool m_sessionCreated = false;
    zirah::MinuteClock m_clock;
    zirah::KernelNews m_news;
    QTimer m_facts;
    QString m_timeText, m_dateText;
    QVariantMap m_network, m_battery;
    // Fingerprint login
    void setFinger(const QString &state, int tries = 0, const QString &note = QString());
    bool m_promptPending = false;      // greetd's password prompt waits for an answer
    bool m_lastWasFinger = false;
    bool m_acted = true;               // the person pressed Sign in or touched the reader on this try
    bool m_authedWaiting = false;      // PAM said yes without a question (no password): waits for Sign in
    int m_secretPrompts = 0;           // the first is the password (or a finger); later ones are PAM's own
    QString m_fingerToken, m_finger, m_fingerNote;
    int m_fingerTries = 0;
    QTimer m_again;                    // after a wrong try: open the sign-in again
    // Lend it safely
    bool m_takingBack = false;         // zirah-lendd's answer to the owner's take-back awaited
    bool m_continuing = false;         // zirah-lendd's answer to the borrower's Continue awaited
    QString m_takeBackUser, m_takeBackPassword;
};
