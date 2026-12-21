#pragma once
// The session's polkit authentication agent: when a program asks to do
// something as an administrator (pkexec, the Software helper, Flatpak…),
// polkit asks the agent of the session, and Zirah's shell shows the password
// prompt in the desktop's own look (AdminPrompt.qml).
//
// The Uninstall dialog collects the password itself, in the same card as the
// question; it hands it over with prepare() before it starts the helper, and
// the agent answers that one request without showing a second prompt.
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

typedef struct _PolkitAgentListener PolkitAgentListener;
typedef struct _PolkitAgentSession PolkitAgentSession;
typedef struct _PolkitIdentity PolkitIdentity;
typedef struct _GTask GTask;
typedef struct _GCancellable GCancellable;
typedef struct _GList GList;

class AdminAgent : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Admin)
    QML_SINGLETON
    // A request for the generic prompt: {message, action, user, program}; empty when none.
    // sudo (run0) adds what is being approved, read from the process polkit names as
    // the one asking (describeAsker() in polkitagent.cpp): {app, command, asUser,
    // shell, doubt}
    Q_PROPERTY(QVariantMap request READ request NOTIFY requestChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY checkingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool registered READ registered CONSTANT)
    // Fingerprint login: "", waiting, retry, missed, matched, password (the
    // finger broker's word for this question, src/securityd/fingerbroker.h)
    Q_PROPERTY(QString finger READ finger NOTIFY fingerChanged)
    Q_PROPERTY(int fingerTries READ fingerTries NOTIFY fingerChanged)
  public:
    explicit AdminAgent(QObject *parent = nullptr);
    ~AdminAgent() override;
    static AdminAgent *instance();

    QVariantMap request() const;
    // Checking a typed password or a finger (not while the card waits for either)
    bool checking() const { return m_session != nullptr && !m_promptWaiting; }
    QString finger() const { return m_finger; }
    int fingerTries() const { return m_fingerTries; }
    QString error() const { return m_error; }
    bool registered() const { return m_handle != nullptr; }

    /** The prompt's answer. */
    Q_INVOKABLE void respond(const QString &password);
    Q_INVOKABLE void cancel();

    /** Answer the next request for this action with this password, without a prompt. */
    void prepare(const QString &actionId, const QString &password);
    void unprepare();
    /** The prepared request is still waiting (a wrong password); try this one. */
    bool retryPrepared(const QString &password);

    // Called from the listener (GObject side)
    void begin(GTask *task, const QString &actionId, const QString &message, const QVariantMap &details,
               const QString &cookie, GList *identities, GCancellable *cancellable);

  signals:
    void requestChanged();
    void checkingChanged();
    void errorChanged();
    /** The prepared password was wrong; the request waits for another. */
    void preparedFailed(const QString &why);
    /** The prepared request was answered and accepted. */
    void preparedAccepted();
    void fingerChanged();

  private slots:
    void fingerState(const QString &token, const QString &state, const QString &json);

  private:
    struct Pending;
    /** The PAM conversation for the first request; an empty password waits for the person (or a finger). */
    void startSession(const QString &password);
    void setFinger(const QString &state, int tries = 0);
    static void onSessionInfo(PolkitAgentSession *session, const char *text, void *self);
    void finish(bool ok, bool cancelled);
    void setError(const QString &e);
    static void onSessionRequest(PolkitAgentSession *session, const char *request, int echoOn, void *self);
    static void onSessionCompleted(PolkitAgentSession *session, int gained, void *self);
    static void onSessionError(PolkitAgentSession *session, const char *text, void *self);
    static void onCancelled(GCancellable *cancellable, void *self);

    void *m_listener = nullptr;
    void *m_handle = nullptr;
    QList<Pending *> m_queue;          // the first one is being asked
    PolkitAgentSession *m_session = nullptr;
    QByteArray m_password;             // for the running session only
    QString m_preparedAction;
    QByteArray m_preparedPassword;
    QString m_error;
    QString m_sessionError;
    bool m_promptWaiting = false;      // PAM asked; the card waits for the password or a finger
    bool m_haveAnswer = false;         // m_password holds the answer for the next question
    bool m_lastWasFinger = false;
    QString m_fingerToken, m_finger;
    int m_fingerTries = 0;
    QVariantMap m_demo;                // a made-up question for pictures
};
