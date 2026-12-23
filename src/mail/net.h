#pragma once
// Talking to mail servers with vmime: IMAP (folders, the newest headers,
// whole messages, flags, moves, appends) and SMTP. vmime is synchronous, so
// a Session belongs to one worker thread at a time.
//
// TLS: servers on their TLS ports (993, 465) go through Mail's own OpenSSL
// socket, which sends the server name (SNI; Debian's vmime 0.9.2 doesn't)
// and checks the certificate against the system's authorities and the host
// name. STARTTLS (587, 143) goes through vmime's GnuTLS with Mail's OpenSSL
// certificate check. There is no way to accept a bad certificate.
//
// OAuth (Gmail, Outlook): Debian's vmime 0.9.2 has XOAUTH2 but doesn't offer
// it (init() registers it), and on IMAP it still gives up on a server that
// offers XOAUTH2 alone, as Outlook's does ("Unable to suggest SASL
// mechanism": it asks GNU SASL, which doesn't know XOAUTH2). So on IMAP
// Mail's own socket signs in (imapXOAuth2) and hands vmime the connection
// as signed in (IMAP's "PREAUTH" greeting). SMTP servers offer other
// mechanisms too, so vmime signs in there.
//
// Outlook.com may answer a good token with "NO User is authenticated but
// not connected": the token is right but that mailbox won't open. Its usual
// cause is a name that isn't the one the token is for (an alias, or the
// address of another account than the one signed in on Microsoft's page),
// so Mail signs in with the name Microsoft's page signed in (Account's
// username, from the id_token) and tries the address next. The other causes
// are Microsoft's: IMAP turned off in Outlook.com's settings, or the
// mailbox held back for a while; a fresh connection a moment later often
// gets in, so Mail tries twice more before saying what to do.
#include "accounts.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <atomic>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>

namespace mail::net
{
/** A problem in plain words (what the person sees). */
class Error : public std::runtime_error
{
  public:
    explicit Error(const QString &message, bool signIn = false)
        : std::runtime_error(message.toStdString()), m_message(message), m_signIn(signIn) {}
    QString message() const { return m_message; }
    bool needsSignIn() const { return m_signIn; }   // the server refused the password or token

  private:
    QString m_message;
    bool m_signIn;
};

struct Folder
{
    QStringList path;
    QString name;           // what to show
    QString use;            // inbox, sent, drafts, trash, junk, archive, all, flagged, important, or ""
    bool selectable = true;
};

struct SyncResult
{
    quint32 uidValidity = 0;
    int total = 0;
    QVariantList fresh;          // header rows for messages not known before
    QHash<QString, int> flags;   // uid -> flags (bit 0 seen, bit 1 flagged) of every message in range
};

/** The order folders are shown in. */
int folderRank(const QString &use);

class Session
{
  public:
    Session(const Account &account, std::atomic_bool *cancel);
    ~Session();
    /** The password, or an OAuth2 access token when the account signs in that way. */
    void setSecret(const QByteArray &secret);

    void connect();
    void disconnect();
    QList<Folder> folders();
    /** UIDs and flags of the newest `newest` messages, and headers of those not in `known`. */
    SyncResult sync(const QStringList &path, quint32 knownValidity, const QSet<QString> &known, int newest);
    /** A whole message; with peek it stays unread. */
    QByteArray fetch(const QStringList &path, const QString &uid, bool peek = false);
    void setFlags(const QStringList &path, const QStringList &uids, bool seen, bool on);
    void move(const QStringList &path, const QStringList &uids, const QStringList &to);
    void remove(const QStringList &path, const QStringList &uids);
    void append(const QStringList &path, const QByteArray &message, bool seen);

  private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

/** Send a finished message (all bytes, CRLF) to these addresses. */
void send(const Account &account, const QByteArray &secret, const QString &from, const QStringList &recipients,
          const QByteArray &message, std::atomic_bool *cancel);

/** Sending is off for the account on the server's side (Outlook's 5.7.139:
 *  "SmtpClientAuthentication is disabled"), though reading works. */
class SendingHeld : public Error
{
  public:
    using Error::Error;
};

/** Check that the account can sign in to both servers. Returns what the
 *  person should know (sending is held back) or nothing; throws Error. */
QString check(const Account &account, const QByteArray &secret, std::atomic_bool *cancel);

/** The names IMAP is signed in with, in turn, when Outlook's IMAP answers
 *  "authenticated but not connected": the account's sign-in name, its
 *  address if that's another, then the first again (twice, after a wait).
 *  Exposed for the tests. */
QStringList signInTries(const Account &account);

/** Outlook.com, Hotmail, Live and MSN addresses: Microsoft's personal accounts. */
bool personalMicrosoft(const QString &email);

/** Header row for the message list, from a header (IMAP) or a whole message. */
QVariantMap rowFromMessage(const QByteArray &message);

/** Connect with TLS (as for port 993 or 465) and return the server's first line. For tests. */
QString probe(const QString &host, int port);

/** Signing in with XOAUTH2 on a fresh IMAP connection, as Mail's socket does
 *  it. readLine gives the server's next line without its CRLF ("" once the
 *  server closed), write sends bytes. Exposed for the tests. */
struct ImapSignIn
{
    bool tried = false;        // the greeting was "* OK": an AUTHENTICATE was sent
    bool ok = false;           // the server accepted it
    std::string greeting;      // the server's first line
    std::string serverWords;   // what the server said when it refused (never the token)
};
ImapSignIn imapXOAuth2(const std::function<std::string()> &readLine, const std::function<void(const std::string &)> &write,
                       const std::string &user, const std::string &accessToken);

void init();
}
