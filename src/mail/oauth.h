#pragma once
// Signing in with Google or Microsoft: OAuth2 authorization code with PKCE.
// The provider's page opens in the browser; it sends the browser back to a
// one-off listener on http://127.0.0.1:<random port>/ with a code, which
// Mail trades for tokens. Mail never sees the password.
#include "accounts.h"

#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QTimer>

class QNetworkAccessManager;

namespace mail
{
struct Tokens
{
    QString access, refresh;
    qint64 expiresAt = 0;          // seconds since the epoch
    QString error;                 // for the person
    bool signInAgain = false;      // the provider refused the refresh token
    QString scope;                 // what the provider says it granted (for the journal)
    QString serverWords;           // the provider's own error and description (for the journal)
    QString signedInAs;            // the account the provider's page signed in, as an address (Microsoft's id_token)
};

/** The address in an OpenID id_token (from the token endpoint, over TLS, so
 *  as the provider sent it): preferred_username, or email when that isn't an
 *  address (a phone number). Empty when there's none. */
QString idTokenName(const QString &idToken);

class OAuthFlow : public QObject
{
    Q_OBJECT

  public:
    OAuthFlow(const OAuthClient &client, const QString &email, QObject *parent = nullptr);
    ~OAuthFlow() override;
    /** Listen and open the provider's page in the browser. */
    bool start(QString *error);
    QString authUrl() const { return m_authUrl; }
    void cancel();

  signals:
    void finished(const mail::Tokens &tokens);

  private:
    void onConnection();
    void answer(QTcpSocket *socket, int status, const QString &text);
    void exchange(const QString &code);
    void finish(const Tokens &t);

    OAuthClient m_client;
    QString m_email, m_verifier, m_state, m_redirect, m_authUrl;
    QTcpServer m_server;
    QTimer m_timeout;
    QNetworkAccessManager *m_nam = nullptr;
    bool m_done = false;
};

/** New access token from a refresh token. Blocks: call from a worker thread. */
Tokens refreshTokens(const OAuthClient &client, const QString &refreshToken);

QString pkceVerifier();
QString pkceChallenge(const QString &verifier);
/** Open a web page in the person's browser (Zirah may ask first about a link from a new sender). */
bool openInBrowser(const QString &url, bool fromNewSender = false);
}
