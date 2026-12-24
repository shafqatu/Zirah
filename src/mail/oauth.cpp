#include "oauth.h"
#include "askopener.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QStringList>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>

namespace mail
{
namespace
{
QByteArray base64url(const QByteArray &b)
{
    return b.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QByteArray randomBytes(int n)
{
    QByteArray b(n, 0);
    for (char &c : b) c = char(QRandomGenerator::system()->bounded(256));
    return b;
}

// Form bodies by hand: QUrlQuery leaves "+" alone, which servers read as a space.
QByteArray formBody(const QList<QPair<QString, QString>> &fields)
{
    QByteArray out;
    for (const auto &f : fields) {
        if (f.second.isEmpty()) continue;
        if (!out.isEmpty()) out += '&';
        out += QUrl::toPercentEncoding(f.first) + '=' + QUrl::toPercentEncoding(f.second);
    }
    return out;
}

bool isAddress(const QString &s) { return s.count('@') == 1 && !s.startsWith('@') && !s.endsWith('@') && !s.contains(' '); }

// Microsoft's OpenID scopes (for the id_token): asked when signing in, never
// when renewing, which may ask only for what the first sign-in asked
QString withoutOpenIdScopes(const QString &scope)
{
    QStringList kept;
    for (const QString &s : scope.split(' ', Qt::SkipEmptyParts))
        if (s != "openid" && s != "profile" && s != "email") kept << s;
    return kept.join(' ');
}

Tokens readTokens(QNetworkReply *reply)
{
    Tokens t;
    const QByteArray body = reply->readAll();
    const QJsonObject o = QJsonDocument::fromJson(body).object();
    if (reply->error() != QNetworkReply::NoError && o.isEmpty()) {
        t.error = QObject::tr("Couldn't reach the sign-in service (%1).").arg(reply->errorString());
        return t;
    }
    if (o.contains("error")) {
        const QString code = o.value("error").toString();
        t.serverWords = (code + " " + o.value("error_description").toString()).simplified().left(300);
        t.signInAgain = code == "invalid_grant" || code == "unauthorized_client" || code == "invalid_client";
        t.error = t.signInAgain ? QObject::tr("The sign-in has expired or was withdrawn. Sign in again.")
                                : QObject::tr("The sign-in service said no (%1).").arg(code);
        return t;
    }
    t.access = o.value("access_token").toString();
    t.refresh = o.value("refresh_token").toString();
    t.scope = o.value("scope").toString();
    t.signedInAs = idTokenName(o.value("id_token").toString());
    t.expiresAt = QDateTime::currentSecsSinceEpoch() + qMax(60, o.value("expires_in").toInt(3600)) - 60;
    if (t.access.isEmpty()) t.error = QObject::tr("The sign-in service sent no access token.");
    return t;
}
}

QString idTokenName(const QString &idToken)
{
    const QStringList parts = idToken.split('.');
    if (parts.size() != 3) return QString();
    const QJsonObject claims = QJsonDocument::fromJson(QByteArray::fromBase64(parts.at(1).toLatin1(), QByteArray::Base64UrlEncoding)).object();
    for (const char *claim : {"preferred_username", "email"}) {
        const QString name = claims.value(claim).toString().trimmed();
        if (isAddress(name)) return name;
    }
    return QString();
}

QString pkceVerifier() { return QString::fromLatin1(base64url(randomBytes(48))); }

QString pkceChallenge(const QString &verifier)
{
    return QString::fromLatin1(base64url(QCryptographicHash::hash(verifier.toLatin1(), QCryptographicHash::Sha256)));
}

bool openInBrowser(const QString &url, bool fromNewSender)
{
    const QUrl u(url);
    if (!u.isValid() || (u.scheme() != "https" && u.scheme() != "http")) return false;
    // The person's web browser, started by zirah-open (Mail's profile lets it
    // run that and nothing else)
    return zirah::askOpener({fromNewSender ? QStringLiteral("url-from-new-sender") : QStringLiteral("url"), url}).isEmpty();
}

OAuthFlow::OAuthFlow(const OAuthClient &client, const QString &email, QObject *parent)
    : QObject(parent), m_client(client), m_email(email)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(10 * 60 * 1000);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        Tokens t;
        t.error = tr("Sign-in took too long, so Mail stopped waiting.");
        finish(t);
    });
    connect(&m_server, &QTcpServer::newConnection, this, &OAuthFlow::onConnection);
}

OAuthFlow::~OAuthFlow() { m_server.close(); }

bool OAuthFlow::start(QString *error)
{
    if (!m_client.configured()) {
        if (error) *error = tr("Zirah isn't registered with this provider yet.");
        return false;
    }
    if (!m_server.listen(QHostAddress::LocalHost, 0)) {
        if (error) *error = tr("Mail couldn't wait for the browser (%1).").arg(m_server.errorString());
        return false;
    }
    m_redirect = QString("http://127.0.0.1:%1/").arg(m_server.serverPort());
    m_verifier = pkceVerifier();
    m_state = QString::fromLatin1(base64url(randomBytes(18)));
    QList<QPair<QString, QString>> params{
        {"client_id", m_client.clientId}, {"redirect_uri", m_redirect}, {"response_type", "code"},
        {"scope", m_client.scope}, {"code_challenge", pkceChallenge(m_verifier)}, {"code_challenge_method", "S256"},
        {"state", m_state}, {"login_hint", m_email}};
    if (m_client.provider == "google") params << qMakePair(QString("access_type"), QString("offline"))
                                              << qMakePair(QString("prompt"), QString("consent"));
    // Microsoft's page goes on with the account signed in already in the
    // browser, whatever login_hint says: always ask which (the mailbox must
    // be the token's, net.h). One prompt only; consent comes up by itself.
    if (m_client.provider == "microsoft") params << qMakePair(QString("prompt"), QString("select_account"));
    m_authUrl = m_client.authUrl + "?" + QString::fromLatin1(formBody(params));
    m_timeout.start();
    if (qEnvironmentVariableIsSet("ZIRAH_MAIL_OAUTH_NO_BROWSER")) return true;   // tests open the page themselves
    if (!openInBrowser(m_authUrl)) {
        if (error) *error = tr("No web browser could be started for signing in.");
        m_server.close();
        return false;
    }
    return true;
}

void OAuthFlow::cancel()
{
    Tokens t;
    t.error = tr("Sign-in was cancelled.");
    finish(t);
}

void OAuthFlow::answer(QTcpSocket *socket, int status, const QString &text)
{
    const QByteArray page = "<!doctype html><meta charset=utf-8><title>Zirah Mail</title>"
                            "<body style=\"font-family:sans-serif;margin:4em auto;max-width:32em\"><p>"
                            + text.toHtmlEscaped().toUtf8() + "</p></body>";
    socket->write("HTTP/1.1 " + QByteArray::number(status) + (status == 200 ? " OK" : " Not Found") + "\r\n"
                  "Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nConnection: close\r\n"
                  "Content-Length: " + QByteArray::number(page.size()) + "\r\n\r\n" + page);
    socket->disconnectFromHost();
}

void OAuthFlow::onConnection()
{
    while (QTcpSocket *socket = m_server.nextPendingConnection()) {
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
            if (!socket->canReadLine()) {
                if (socket->bytesAvailable() > 16384) socket->abort();
                return;
            }
            const QList<QByteArray> request = socket->readLine(8192).trimmed().split(' ');
            if (request.size() < 2 || request[0] != "GET") { answer(socket, 404, tr("Nothing here.")); return; }
            const QUrl target("http://127.0.0.1" + QString::fromLatin1(request[1]));
            const QUrlQuery q(target);
            if (target.path() != "/" || (!q.hasQueryItem("code") && !q.hasQueryItem("error"))) {
                answer(socket, 404, tr("Nothing here."));
                return;
            }
            if (m_done) { answer(socket, 200, tr("You can close this tab.")); return; }
            if (q.queryItemValue("state", QUrl::FullyDecoded) != m_state) {
                answer(socket, 200, tr("This sign-in didn't come from Mail, so it was ignored."));
                return;
            }
            if (q.hasQueryItem("error")) {
                answer(socket, 200, tr("Sign-in didn't finish. You can close this tab and try again in Mail."));
                Tokens t;
                t.error = q.queryItemValue("error") == "access_denied" ? tr("Access wasn't allowed, so the account wasn't added.")
                                                                         : tr("The provider stopped the sign-in (%1).").arg(q.queryItemValue("error"));
                finish(t);
                return;
            }
            answer(socket, 200, tr("Mail is signed in. You can close this tab and go back to Mail."));
            m_server.close();
            exchange(q.queryItemValue("code", QUrl::FullyDecoded));
        });
    }
}

void OAuthFlow::exchange(const QString &code)
{
    if (!m_nam) m_nam = new QNetworkAccessManager(this);
    QNetworkRequest req{QUrl(m_client.tokenUrl)};
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    req.setTransferTimeout(30000);
    QList<QPair<QString, QString>> fields{{"grant_type", "authorization_code"}, {"code", code},
                                          {"redirect_uri", m_redirect}, {"client_id", m_client.clientId},
                                          {"client_secret", m_client.clientSecret}, {"code_verifier", m_verifier}};
    // Microsoft gives a token for one resource: say which (Outlook's, or Graph's)
    if (m_client.provider == "microsoft") fields << qMakePair(QString("scope"), m_client.scope);
    QNetworkReply *reply = m_nam->post(req, formBody(fields));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        Tokens t = readTokens(reply);
        // The journal: what was granted, or the provider's words (never a token)
        if (t.error.isEmpty()) {
            qInfo().noquote() << "Sign-in with" << m_client.provider << "granted:" << (t.scope.isEmpty() ? QStringLiteral("(it didn't say)") : t.scope);
            // Who signed in, said without the addresses
            if (m_client.provider == "microsoft")
                qInfo().noquote() << "Sign-in with microsoft:"
                                  << (t.signedInAs.isEmpty() ? QStringLiteral("no id_token with an address, so Mail signs in with the address typed")
                                      : t.signedInAs.compare(m_email, Qt::CaseInsensitive) == 0
                                          ? QStringLiteral("Microsoft's page signed in the address typed")
                                          : QStringLiteral("Microsoft's page signed in another name than the address typed (an alias, or another account)"));
        }
        else if (!t.serverWords.isEmpty())
            qWarning().noquote() << "Sign-in with" << m_client.provider << "was refused:" << t.serverWords;
        if (t.error.isEmpty() && t.refresh.isEmpty())
            t.error = tr("The provider gave no lasting sign-in, so Mail would have to ask again within the hour.");
        finish(t);
    });
}

void OAuthFlow::finish(const Tokens &t)
{
    if (m_done) return;
    m_done = true;
    m_timeout.stop();
    m_server.close();
    emit finished(t);
}

Tokens refreshTokens(const OAuthClient &client, const QString &refreshToken)
{
    Tokens t;
    if (!client.configured() || refreshToken.isEmpty()) {
        t.error = QObject::tr("This account needs to be signed in again.");
        t.signInAgain = true;
        return t;
    }
    QNetworkAccessManager nam;
    QNetworkRequest req{QUrl(client.tokenUrl)};
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    req.setTransferTimeout(30000);
    QList<QPair<QString, QString>> fields{{"grant_type", "refresh_token"}, {"refresh_token", refreshToken},
                                          {"client_id", client.clientId}, {"client_secret", client.clientSecret}};
    if (client.provider == "microsoft") fields << qMakePair(QString("scope"), withoutOpenIdScopes(client.scope));
    QNetworkReply *reply = nam.post(req, formBody(fields));
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    t = readTokens(reply);
    delete reply;
    if (!t.serverWords.isEmpty()) qWarning().noquote() << "Renewing the sign-in with" << client.provider << "was refused:" << t.serverWords;
    if (t.refresh.isEmpty() && t.error.isEmpty()) t.refresh = refreshToken;   // Google keeps the old one
    return t;
}
}
