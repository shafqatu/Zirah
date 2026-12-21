#pragma once
// Mail accounts as the person set them up, in ~/.config/zirah/mail.json.
// No passwords or tokens here: those live in the secret store.
#include <QJsonObject>
#include <QList>
#include <QString>

namespace mail
{
struct Server
{
    QString host;
    int port = 0;
    QString security = "tls";      // tls (from the start) or starttls; never plain
    bool valid() const { return !host.isEmpty() && port > 0 && (security == "tls" || security == "starttls"); }
};

struct Account
{
    QString id;
    QString provider;              // google, microsoft, other, demo
    QString name;                  // the person's name, for From
    QString email;
    QString username;              // to sign in; usually the address
    QString auth = "password";     // password or oauth2
    Server imap, smtp;
    bool saveSent = true;          // put a copy in Sent after sending (Gmail does it itself)

    QString label() const;         // Gmail, Outlook, or the domain
    QJsonObject toJson() const;
    static Account fromJson(const QJsonObject &o);
};

QString accountsFile();
QList<Account> loadAccounts();
bool saveAccounts(const QList<Account> &accounts);
QString newAccountId();

/** Settings for a provider, with servers guessed from the address for "other". */
Account preset(const QString &provider, const QString &email);

/** OAuth2 client registration, from /etc/zirah/mail-oauth.conf. */
struct OAuthClient
{
    QString provider, clientId, clientSecret, tenant;
    QString authUrl, tokenUrl, scope;
    bool configured() const { return !clientId.isEmpty(); }
};
OAuthClient oauthClient(const QString &provider);
}
