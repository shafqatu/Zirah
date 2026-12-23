#pragma once
// Control Panel › Accounts: signing in to Google and Microsoft. Their own
// page opens in Firefox (Mail's OAuth code, src/mail/oauth.h: PKCE, a one-off
// listener on 127.0.0.1); Zirah never sees the password. Only the parts
// ticked are asked for (src/pim/core/signin.h), so ticking only Mail never
// asks for calendars. Microsoft's Outlook mail and Graph can't share one
// token, so ticking Mail and Calendar there means two short sign-ins.
//
// Afterwards the tokens go where each part keeps them: Mail's in the keyring
// under Mail's own name (org.zirah.Mail) with a "mail" part written to
// ~/.config/zirah/accounts.json; calendars' and contacts' to zirah-pim
// (op addAccount), which keeps them under its own name.
//
// Until Zirah has its registrations with Google and Microsoft
// (/etc/zirah/mail-oauth.conf has no client ids yet), provider() says so in
// plain words and start() opens nothing.
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QStringList>
#include <QVariantMap>

class PimClient;
namespace mail
{
class OAuthFlow;
struct Tokens;
}

class AccountSignIn : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(AccountSignIn)
    QML_SINGLETON
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // "" (nothing going on), "browser" (waiting for the provider's page), "saving"
    Q_PROPERTY(QString step READ step NOTIFY changed)
    // Which sign-in of how many (Microsoft with Mail and Calendar: 2)
    Q_PROPERTY(int round READ round NOTIFY changed)
    Q_PROPERTY(int rounds READ rounds NOTIFY changed)

  public:
    explicit AccountSignIn(QObject *parent = nullptr);
    ~AccountSignIn() override;

    bool busy() const { return !m_step.isEmpty(); }
    QString step() const { return m_step; }
    int round() const { return m_round; }
    int rounds() const { return m_rounds.size(); }

    /** {configured, why}: whether this computer can sign in to google or microsoft yet. */
    Q_INVOKABLE QVariantMap provider(const QString &kind) const;
    /**
     * Sign in for these parts ("mail", "calendar", "contacts"); `account` is
     * the account being signed in to again, or "". Returns "" or why not.
     */
    Q_INVOKABLE QString start(const QString &kind, const QString &email, const QStringList &parts, const QString &account);
    Q_INVOKABLE void cancel();
    /** Pictures of the sheets (ZIRAH_ACCOUNTS_DEMO set): made-up answers instead of a server's. */
    Q_INVOKABLE bool demo() const { return qEnvironmentVariableIsSet("ZIRAH_ACCOUNTS_DEMO"); }

  signals:
    void changed();
    /** Done: ok, words for the person, and the account's id. */
    void finished(bool ok, const QString &words, const QString &account);

  private:
    void nextRound();
    void roundDone(const mail::Tokens &t);
    void save();
    void finish(bool ok, const QString &words);

    PimClient *m_pim = nullptr;
    QPointer<mail::OAuthFlow> m_flow;
    QString m_step, m_kind, m_email, m_account;
    QStringList m_parts;
    QList<QStringList> m_rounds;
    QStringList m_tokens;      // one refresh token per round
    QString m_signedInAs;      // the account the mail round signed in (Microsoft's id_token): Mail signs in with it
    int m_round = 0;
};
