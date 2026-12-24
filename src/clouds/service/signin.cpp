// Signing in to a cloud drive (Control Panel › Accounts › Files):
// - any WebDAV server with an app password (checked by asking it);
// - Nextcloud and ownCloud by Login Flow v2: the server's own page opens in
//   Firefox, the person grants access there, and the server hands Zirah an
//   app password made for it (the account password never passes through);
// - iCloud Drive (experimental): the Apple ID password and Apple's
//   two-factor approval, which Apple asks for again every 30 days;
// - Google Drive, OneDrive and Dropbox on their own pages in Firefox (OAuth
//   with PKCE, no secret in Zirah), once Zirah has its registrations with
//   them (/etc/zirah/mail-oauth.conf, shared with Mail and Calendar).
//   Google and Microsoft take any port on 127.0.0.1 for the answer; Dropbox
//   wants the exact address, port and all, so for Dropbox Files listens on
//   one of the ports registered in Zirah's Dropbox app (kDropboxPorts).
#include "service.h"
#include "accounts.h"
#include "oauth.h"
#include "cloudswire.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QHostAddress>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

namespace
{
// The answer addresses registered in Zirah's Dropbox app, tried in turn in case
// one is taken: http://127.0.0.1:28741/, :28742/ and :28743/. Below Linux's
// range for outgoing ports (32768 and up), so a connection rarely holds one.
constexpr quint16 kDropboxPorts[] = {28741, 28742, 28743};

qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

QString flowId()
{
    return QString::number(QRandomGenerator::system()->generate64(), 36);
}

// Plain http only to this computer or the local network (a NAS); anything
// else must be https
QString checkAddress(const QUrl &url)
{
    if (!url.isValid() || url.host().isEmpty()) return QObject::tr("That isn’t a server address.");
    if (url.scheme() == QLatin1String("https")) return QString();
    if (url.scheme() != QLatin1String("http")) return QObject::tr("The address must start with https://.");
    const QString host = url.host();
    QHostAddress a(host);
    const bool local = host == QLatin1String("localhost") || host.endsWith(QLatin1String(".local")) || host.endsWith(QLatin1String(".test"))
                       || a.isLoopback() || a.isPrivateUse() || a.isLinkLocal();
    return local ? QString() : QObject::tr("This server must be reached with https:// (http would send your files and password unencrypted).");
}

// An address a server's answer names (Login Flow v2's poll endpoint, the
// server the app password is for): it must be the server the person typed,
// same host, and never plain http where they typed https. Its poll token and
// the app password it hands out would otherwise go wherever the answer says.
bool sameServer(const QUrl &typed, const QUrl &named)
{
    if (!named.isValid() || named.host().compare(typed.host(), Qt::CaseInsensitive) != 0 || !checkAddress(named).isEmpty()) return false;
    if (typed.scheme() == QLatin1String("https") && named.scheme() != QLatin1String("https")) return false;
    // The same scheme keeps the port the person typed (https in place of http is fine)
    const int usual = named.scheme() == QLatin1String("https") ? 443 : 80;
    if (named.scheme() == typed.scheme() && named.port(usual) != typed.port(usual)) return false;
    return true;
}

QUrl normalServer(QString s)
{
    s = s.trimmed();
    if (!s.contains(QLatin1String("://"))) s.prepend(QStringLiteral("https://"));
    while (s.endsWith(u'/')) s.chop(1);
    // People paste the files page or the WebDAV address; the server is before those
    for (const char *cut : {"/index.php", "/remote.php", "/apps/files"}) {
        const int at = s.indexOf(QLatin1String(cut));
        if (at > 0) s = s.left(at);
    }
    return QUrl(s);
}

struct Registration
{
    QString clientId, clientSecret, tenant;
};

Registration registration(const QString &kind)
{
    Registration r;
    if (kind == QLatin1String("dropbox")) {
        QSettings s(qEnvironmentVariable("ZIRAH_MAIL_OAUTH_CONF", QStringLiteral("/etc/zirah/mail-oauth.conf")), QSettings::IniFormat);
        r.clientId = s.value(QStringLiteral("dropbox/client_id")).toString().trimmed();
        return r;
    }
    const mail::OAuthClient c = mail::oauthClient(kind);
    r.clientId = c.clientId;
    r.clientSecret = c.clientSecret;
    r.tenant = c.tenant.isEmpty() ? QStringLiteral("common") : c.tenant;
    return r;
}

// One sign-in on the service's page: a listener on 127.0.0.1 for the code
class OAuthSignIn : public QObject
{
  public:
    using Done = std::function<void(const QJsonObject &token, const QString &error)>;
    OAuthSignIn(const QString &kind, const QString &email, Done done, QObject *parent) : QObject(parent), m_kind(kind), m_done(std::move(done))
    {
        m_reg = registration(kind);
        m_verifier = mail::pkceVerifier();
        m_state = mail::pkceVerifier().left(24);
        connect(&m_server, &QTcpServer::newConnection, this, [this] { onConnection(); });
        m_timeout.setSingleShot(true);
        m_timeout.setInterval(10 * 60 * 1000);
        connect(&m_timeout, &QTimer::timeout, this, [this] { finish({}, tr("Signing in took too long; try again.")); });
        m_email = email;
    }
    QString start()
    {
        if (m_kind == QLatin1String("dropbox")) {
            bool listening = false;
            for (quint16 port : kDropboxPorts)
                if ((listening = m_server.listen(QHostAddress::LocalHost, port))) break;
            if (!listening)
                return tr("Files couldn’t wait for Dropbox’s answer: ports %1, %2 and %3 are all in use. Close the app using them and try again.")
                    .arg(kDropboxPorts[0]).arg(kDropboxPorts[1]).arg(kDropboxPorts[2]);
        } else if (!m_server.listen(QHostAddress::LocalHost, 0)) {
            return tr("Files couldn’t wait for the browser (%1).").arg(m_server.errorString());
        }
        m_redirect = QStringLiteral("http://127.0.0.1:%1/").arg(m_server.serverPort());
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("client_id"), m_reg.clientId);
        q.addQueryItem(QStringLiteral("redirect_uri"), m_redirect);
        q.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
        q.addQueryItem(QStringLiteral("code_challenge"), mail::pkceChallenge(m_verifier));
        q.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
        q.addQueryItem(QStringLiteral("state"), m_state);
        QUrl url;
        if (m_kind == QLatin1String("google")) {
            url = QUrl(QStringLiteral("https://accounts.google.com/o/oauth2/v2/auth"));
            q.addQueryItem(QStringLiteral("scope"), QStringLiteral("https://www.googleapis.com/auth/drive"));
            q.addQueryItem(QStringLiteral("access_type"), QStringLiteral("offline"));
            q.addQueryItem(QStringLiteral("prompt"), QStringLiteral("consent"));
            if (!m_email.isEmpty()) q.addQueryItem(QStringLiteral("login_hint"), m_email);
        } else if (m_kind == QLatin1String("microsoft")) {
            url = QUrl(QStringLiteral("https://login.microsoftonline.com/%1/oauth2/v2.0/authorize").arg(m_reg.tenant));
            q.addQueryItem(QStringLiteral("scope"), QStringLiteral("offline_access Files.ReadWrite.All User.Read"));
            if (!m_email.isEmpty()) q.addQueryItem(QStringLiteral("login_hint"), m_email);
            // Its page goes on with the account the browser has, whatever login_hint says: always ask which
            q.addQueryItem(QStringLiteral("prompt"), QStringLiteral("select_account"));
        } else {
            url = QUrl(QStringLiteral("https://www.dropbox.com/oauth2/authorize"));
            q.addQueryItem(QStringLiteral("token_access_type"), QStringLiteral("offline"));
            q.addQueryItem(QStringLiteral("scope"), QStringLiteral("account_info.read files.metadata.read files.content.read files.content.write sharing.read sharing.write"));
        }
        url.setQuery(q);
        m_timeout.start();
        if (!mail::openInBrowser(url.toString(QUrl::FullyEncoded))) return tr("Firefox couldn’t be started for signing in.");
        return QString();
    }

  private:
    void onConnection()
    {
        QTcpSocket *s = m_server.nextPendingConnection();
        if (!s) return;
        connect(s, &QTcpSocket::readyRead, this, [this, s] {
            const QByteArray head = s->readAll();
            const QByteArray line = head.left(head.indexOf('\r'));
            const QUrl url(QStringLiteral("http://127.0.0.1") + QString::fromLatin1(line.split(' ').value(1)));
            const QUrlQuery q(url);
            auto answer = [s](const QString &words) {
                const QByteArray body = "<!doctype html><meta charset=utf-8><title>Zirah Files</title><p style=\"font:16px sans-serif;margin:3em\">"
                                        + words.toHtmlEscaped().toUtf8() + "</p>";
                s->write("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                s->disconnectFromHost();
            };
            if (q.queryItemValue(QStringLiteral("state")) != m_state) { answer(tr("This page isn’t part of Zirah’s sign-in.")); return; }
            const QString code = q.queryItemValue(QStringLiteral("code"));
            if (code.isEmpty()) {
                answer(tr("Signing in was cancelled. You can close this tab."));
                finish({}, tr("Signing in was cancelled."));
                return;
            }
            answer(tr("Signed in. You can close this tab and go back to Zirah."));
            exchange(code);
        });
    }
    void exchange(const QString &code)
    {
        QUrl tokenUrl = m_kind == QLatin1String("google") ? QUrl(QStringLiteral("https://oauth2.googleapis.com/token"))
                      : m_kind == QLatin1String("microsoft") ? QUrl(QStringLiteral("https://login.microsoftonline.com/%1/oauth2/v2.0/token").arg(m_reg.tenant))
                                                             : QUrl(QStringLiteral("https://api.dropboxapi.com/oauth2/token"));
        QUrlQuery f;
        f.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("authorization_code"));
        f.addQueryItem(QStringLiteral("code"), code);
        f.addQueryItem(QStringLiteral("redirect_uri"), m_redirect);
        f.addQueryItem(QStringLiteral("client_id"), m_reg.clientId);
        f.addQueryItem(QStringLiteral("code_verifier"), m_verifier);
        if (!m_reg.clientSecret.isEmpty()) f.addQueryItem(QStringLiteral("client_secret"), m_reg.clientSecret);
        QNetworkRequest r(tokenUrl);
        r.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
        r.setTransferTimeout(30000);
        QNetworkReply *reply = m_net.post(r, f.toString(QUrl::FullyEncoded).toUtf8());
        connect(reply, &QNetworkReply::finished, this, [this, reply] {
            reply->deleteLater();
            const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
            const QString access = o.value(QLatin1String("access_token")).toString();
            if (access.isEmpty()) {
                finish({}, tr("The service didn’t sign you in: %1").arg(o.value(QLatin1String("error_description")).toString(o.value(QLatin1String("error")).toString(reply->errorString()))));
                return;
            }
            // rclone's token form
            const qint64 expires = o.value(QLatin1String("expires_in")).toInteger(3600);
            finish(QJsonObject{{"access_token", access}, {"token_type", o.value(QLatin1String("token_type")).toString(QStringLiteral("Bearer"))},
                               {"refresh_token", o.value(QLatin1String("refresh_token"))},
                               {"expiry", QDateTime::currentDateTimeUtc().addSecs(expires).toString(Qt::ISODateWithMs)}},
                   QString());
        });
    }
    void finish(const QJsonObject &token, const QString &error)
    {
        if (m_finished) return;
        m_finished = true;
        m_server.close();
        m_timeout.stop();
        if (m_done) m_done(token, error);
        deleteLater();
    }
    QString m_kind, m_email, m_verifier, m_state, m_redirect;
    Registration m_reg;
    QTcpServer m_server;
    QTimer m_timeout;
    QNetworkAccessManager m_net;
    Done m_done;
    bool m_finished = false;
};
}

// Words for the Accounts page when Zirah has no registration with a
// service yet ("" when it has one)
QString CloudsService::registrationProblem(const QString &kind) const
{
    if (!registration(kind).clientId.isEmpty()) return QString();
    const QString who = kind == QLatin1String("google") ? QStringLiteral("Google") : kind == QLatin1String("microsoft") ? QStringLiteral("Microsoft") : QStringLiteral("Dropbox");
    return tr("Zirah isn’t registered with %1 yet, so its drive can’t be signed in to on this version. The registration comes before Zirah’s release.").arg(who);
}

void CloudsService::addWebdav(const QJsonObject &req, Reply reply)
{
    const QString kind = req.value(QLatin1String("kind")).toString(QStringLiteral("webdav"));
    const QString user = req.value(QLatin1String("user")).toString().trimmed();
    const QString password = req.value(QLatin1String("password")).toString();
    QUrl url;
    Drive d;
    d.kind = kind == QLatin1String("nextcloud") ? QStringLiteral("nextcloud") : QStringLiteral("webdav");
    if (d.kind == QLatin1String("nextcloud")) {
        const QUrl server = normalServer(req.value(QLatin1String("url")).toString());
        url = QUrl(server.toString() + QStringLiteral("/remote.php/dav/files/") + QString::fromUtf8(QUrl::toPercentEncoding(user)));
        d.server = server.toString();
    } else {
        QString s = req.value(QLatin1String("url")).toString().trimmed();
        if (!s.contains(QLatin1String("://"))) s.prepend(QStringLiteral("https://"));
        url = QUrl(s);
        d.server = url.toString();
    }
    if (const QString why = checkAddress(url); !why.isEmpty()) { reply({{"error", why}}); return; }
    if (user.isEmpty() || password.isEmpty()) { reply({{"error", tr("Type the name and the app password.")}}); return; }
    // The firewall lets this server in while it's checked (the drive keeps it)
    Flow pending;
    pending.kind = d.kind;
    pending.server = d.server;
    pending.started = now();
    m_flows.insert(QStringLiteral("pending:") + url.host(), pending);
    updateFirewall();
    const QString pendingKey = QStringLiteral("pending:") + url.host();
    const Reply inner = reply;
    reply = [this, pendingKey, inner](const QJsonObject &answer) { m_flows.remove(pendingKey); updateFirewall(); inner(answer); };
    d.user = user;
    d.name = req.value(QLatin1String("name")).toString().trimmed();
    if (d.name.isEmpty()) d.name = d.kind == QLatin1String("nextcloud") ? QStringLiteral("Nextcloud") : url.host();
    d.account = req.value(QLatin1String("account")).toString();
    const QJsonObject params{{"type", "webdav"},
                             {"parameters", QJsonObject{{"url", url.toString()}, {"vendor", d.kind == QLatin1String("nextcloud") ? "nextcloud" : "other"},
                                                        {"user", user}, {"pass", password}}}};
    createDrive(d, params, password, reply);
}

void CloudsService::nextcloudStart(const QJsonObject &req, Reply reply)
{
    const QUrl server = normalServer(req.value(QLatin1String("server")).toString());
    if (const QString why = checkAddress(server); !why.isEmpty()) { reply({{"error", why}}); return; }
    // The firewall lets this server in for the sign-in (a flow kept while it answers)
    {
        Flow pending;
        pending.kind = QStringLiteral("nextcloud");
        pending.server = server.toString();
        pending.started = now();
        m_flows.insert(QStringLiteral("pending:") + server.host(), pending);
        updateFirewall();
    }
    QNetworkRequest r(QUrl(server.toString() + QStringLiteral("/index.php/login/v2")));
    r.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Zirah Files"));
    r.setTransferTimeout(30000);
    QNetworkReply *nr = m_net.post(r, QByteArray());
    const QJsonObject args = req;
    connect(nr, &QNetworkReply::finished, this, [this, nr, server, args, reply] {
        nr->deleteLater();
        const QJsonObject o = QJsonDocument::fromJson(nr->readAll()).object();
        const QString login = o.value(QLatin1String("login")).toString();
        const QJsonObject poll = o.value(QLatin1String("poll")).toObject();
        if (login.isEmpty() || poll.isEmpty()) {
            m_flows.remove(QStringLiteral("pending:") + server.host());
            updateFirewall();
            reply({{"error", nr->error() != QNetworkReply::NoError
                                 ? tr("%1 didn’t answer: %2").arg(server.host(), nr->errorString())
                                 : tr("%1 doesn’t offer Nextcloud’s sign-in page (Nextcloud 16 or newer, or ownCloud). Use “A WebDAV server” with an app password instead.").arg(server.host())}});
            return;
        }
        m_flows.remove(QStringLiteral("pending:") + server.host());
        const QUrl endpoint(poll.value(QLatin1String("endpoint")).toString());
        if (!sameServer(server, endpoint)) {
            updateFirewall();
            reply({{"error", tr("%1 named another address (%2) for signing in, so Zirah stopped there.").arg(server.host(), endpoint.host())}});
            return;
        }
        Flow f;
        f.kind = QStringLiteral("nextcloud");
        f.server = server.toString();
        f.poll = endpoint.toString();
        f.token = poll.value(QLatin1String("token")).toString();
        f.login = login;
        f.req = args;
        f.started = now();
        const QString id = flowId();
        m_flows.insert(id, f);
        if (!args.value(QLatin1String("noBrowser")).toBool()) mail::openInBrowser(login);
        reply({{"flow", id}, {"login", login}});
        QTimer::singleShot(2000, this, [this, id] { pollNextcloud(id); });
    });
}

void CloudsService::pollNextcloud(const QString &id)
{
    if (!m_flows.contains(id)) return;
    const Flow f = m_flows.value(id);
    if (now() - f.started > 20 * 60) {
        m_flows.remove(id);
        updateFirewall();
        push({{"push", "signin"}, {"flow", id}, {"error", tr("The server’s page waited 20 minutes; start again.")}});
        return;
    }
    QNetworkRequest r{QUrl(f.poll)};
    r.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    r.setTransferTimeout(20000);
    // A redirect elsewhere would carry the poll token (and get the app password)
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    QNetworkReply *nr = m_net.post(r, "token=" + QUrl::toPercentEncoding(f.token));
    connect(nr, &QNetworkReply::finished, this, [this, nr, id] {
        nr->deleteLater();
        if (!m_flows.contains(id)) return;
        const int status = nr->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status != 200) {
            QTimer::singleShot(2000, this, [this, id] { pollNextcloud(id); });
            return;
        }
        const Flow f = m_flows.take(id);
        const QJsonObject o = QJsonDocument::fromJson(nr->readAll()).object();
        const QString server = o.value(QLatin1String("server")).toString(f.server);
        const QString user = o.value(QLatin1String("loginName")).toString();
        const QString password = o.value(QLatin1String("appPassword")).toString();
        // The app password goes only to the server the person typed
        if (!sameServer(QUrl(f.server), QUrl(server))) {
            updateFirewall();
            push({{"push", "signin"}, {"flow", id}, {"error", tr("%1 named another address (%2) for your files, so Zirah stopped there.").arg(QUrl(f.server).host(), QUrl(server).host())}});
            return;
        }
        Drive d;
        d.kind = QStringLiteral("nextcloud");
        d.server = server;
        d.user = user;
        d.name = f.req.value(QLatin1String("name")).toString(QStringLiteral("Nextcloud"));
        d.account = f.req.value(QLatin1String("account")).toString();
        const QString url = server + QStringLiteral("/remote.php/dav/files/") + QString::fromUtf8(QUrl::toPercentEncoding(user));
        const QJsonObject params{{"type", "webdav"},
                                 {"parameters", QJsonObject{{"url", url}, {"vendor", "nextcloud"}, {"user", user}, {"pass", password}}}};
        push({{"push", "signin"}, {"flow", id}, {"stage", "granted"}});
        createDrive(d, params, password, [this, id](const QJsonObject &answer) {
            QJsonObject o = answer;
            o.insert(QStringLiteral("push"), QStringLiteral("signin"));
            o.insert(QStringLiteral("flow"), id);
            push(o);
        });
    });
}

// iCloud Drive (rclone's "iclouddrive", experimental): the Apple ID and its
// password, then the six-digit code Apple shows on the person's iPhone or Mac
void CloudsService::icloudStart(const QJsonObject &req, Reply reply)
{
    const QString appleId = req.value(QLatin1String("appleId")).toString().trimmed();
    const QString password = req.value(QLatin1String("password")).toString();
    if (appleId.isEmpty() || password.isEmpty()) { reply({{"error", tr("Type your Apple ID and its password.")}}); return; }
    ensureEngine();
    if (!m_rclone.running()) { reply({{"error", m_engineProblem.isEmpty() ? tr("The cloud engine is starting; try again in a moment.") : m_engineProblem}}); return; }
    Flow f;
    f.kind = QStringLiteral("icloud");
    f.req = req;
    f.started = now();
    f.draft.id = QString::number(QRandomGenerator::system()->generate64(), 36).left(10);
    f.draft.kind = QStringLiteral("icloud");
    f.draft.email = appleId;
    f.draft.experimental = true;
    f.draft.name = QStringLiteral("iCloud Drive");
    f.draft.account = req.value(QLatin1String("account")).toString();
    const QString id = flowId();
    const QJsonObject create{{"name", f.draft.remote()}, {"type", "iclouddrive"},
                             {"parameters", QJsonObject{{"apple_id", appleId}, {"password", password}}},
                             {"opt", QJsonObject{{"obscure", true}, {"nonInteractive", true}}}};
    m_flows.insert(id, f);
    updateFirewall();   // Apple's hosts, for the sign-in
    m_rclone.call(QStringLiteral("config/create"), create, [this, id, reply](const QJsonObject &out, const QString &error) {
        if (!m_flows.contains(id)) return;
        Flow &f = m_flows[id];
        const QString err = !error.isEmpty() ? error : out.value(QLatin1String("Error")).toString();
        if (!err.isEmpty()) {
            m_rclone.call(QStringLiteral("config/delete"), {{"name", f.draft.remote()}}, [](const QJsonObject &, const QString &) {});
            m_flows.remove(id);
            reply({{"error", err.contains(QLatin1String("401")) || err.contains(QLatin1String("auth"), Qt::CaseInsensitive)
                                 ? tr("Apple didn’t accept that Apple ID and password (app passwords don’t work here).")
                                 : tr("Apple didn’t answer: %1").arg(err)}});
            return;
        }
        f.state = out.value(QLatin1String("State")).toString();
        const QJsonObject option = out.value(QLatin1String("Option")).toObject();
        if (!f.state.isEmpty() && !option.isEmpty()) {
            reply({{"flow", id}, {"question", "code"}, {"help", option.value(QLatin1String("Help")).toString()}});
            return;
        }
        const Drive draft = f.draft;
        m_flows.remove(id);
        createDrive(draft, {{"existing", true}}, QString(), reply);
    }, 120000);
}

void CloudsService::icloudCode(const QJsonObject &req, Reply reply)
{
    const QString id = req.value(QLatin1String("flow")).toString();
    if (!m_flows.contains(id)) { reply({{"error", tr("This sign-in is over; start again.")}}); return; }
    const Flow f = m_flows.value(id);
    const QString code = req.value(QLatin1String("code")).toString().remove(u' ');
    const QJsonObject update{{"name", f.draft.remote()}, {"parameters", QJsonObject{}},
                             {"opt", QJsonObject{{"nonInteractive", true}, {"continue", true}, {"state", f.state}, {"result", code}, {"obscure", true}}}};
    m_rclone.call(QStringLiteral("config/update"), update, [this, id, reply](const QJsonObject &out, const QString &error) {
        if (!m_flows.contains(id)) return;
        Flow &f = m_flows[id];
        const QString err = !error.isEmpty() ? error : out.value(QLatin1String("Error")).toString();
        if (!err.isEmpty()) { reply({{"error", tr("Apple didn’t take that code: %1").arg(err)}, {"flow", id}}); return; }
        f.state = out.value(QLatin1String("State")).toString();
        if (!f.state.isEmpty() && !out.value(QLatin1String("Option")).toObject().isEmpty()) {
            reply({{"flow", id}, {"question", "code"}, {"help", out.value(QLatin1String("Option")).toObject().value(QLatin1String("Help")).toString()}});
            return;
        }
        const Drive draft = f.draft;
        m_flows.remove(id);
        createDrive(draft, {{"existing", true}}, QString(), reply);
    }, 120000);
}

void CloudsService::oauthStart(const QJsonObject &req, Reply reply)
{
    const QString kind = req.value(QLatin1String("kind")).toString();
    if (kind != QLatin1String("google") && kind != QLatin1String("microsoft") && kind != QLatin1String("dropbox")) {
        reply({{"error", QStringLiteral("kind: google, microsoft or dropbox")}});
        return;
    }
    if (const QString why = registrationProblem(kind); !why.isEmpty()) { reply({{"error", why}, {"noRegistration", true}}); return; }
    const QString id = flowId();
    const QJsonObject args = req;
    auto *signIn = new OAuthSignIn(kind, req.value(QLatin1String("email")).toString(), [this, id, kind, args](const QJsonObject &token, const QString &error) {
        m_flows.remove(id);
        auto tell = [this, id](QJsonObject o) {
            o.insert(QStringLiteral("push"), QStringLiteral("signin"));
            o.insert(QStringLiteral("flow"), id);
            push(o);
        };
        if (!error.isEmpty()) { tell({{"error", error}}); return; }
        const Registration reg = registration(kind);
        const QString tokenText = QString::fromUtf8(QJsonDocument(token).toJson(QJsonDocument::Compact));
        Drive d;
        d.kind = kind;
        d.email = args.value(QLatin1String("email")).toString();
        d.account = args.value(QLatin1String("account")).toString();
        d.sharedDrives = args.value(QLatin1String("sharedDrives")).toBool();
        QJsonObject p{{"client_id", reg.clientId}, {"token", tokenText}};
        if (!reg.clientSecret.isEmpty()) p.insert(QStringLiteral("client_secret"), reg.clientSecret);
        QString type;
        if (kind == QLatin1String("google")) {
            type = QStringLiteral("drive");
            p.insert(QStringLiteral("scope"), QStringLiteral("drive"));
            // Docs, Sheets and Slides show as links that open in Firefox
            p.insert(QStringLiteral("export_formats"), QStringLiteral("link.html"));
        } else if (kind == QLatin1String("microsoft")) {
            type = QStringLiteral("onedrive");
            p.insert(QStringLiteral("region"), QStringLiteral("global"));
            if (!reg.tenant.isEmpty() && reg.tenant != QLatin1String("common")) p.insert(QStringLiteral("tenant"), reg.tenant);
        } else {
            type = QStringLiteral("dropbox");
        }
        // OneDrive: which drive is theirs (personal or work), from Microsoft Graph
        if (type == QLatin1String("onedrive")) {
            QNetworkRequest r(QUrl(QStringLiteral("https://graph.microsoft.com/v1.0/me/drive")));
            r.setRawHeader("Authorization", "Bearer " + token.value(QLatin1String("access_token")).toString().toUtf8());
            QNetworkReply *nr = m_net.get(r);
            connect(nr, &QNetworkReply::finished, this, [this, nr, d, p, type, tell]() mutable {
                nr->deleteLater();
                const QJsonObject o = QJsonDocument::fromJson(nr->readAll()).object();
                if (o.value(QLatin1String("id")).toString().isEmpty()) { tell({{"error", tr("Microsoft didn’t say which OneDrive is yours.")}}); return; }
                p.insert(QStringLiteral("drive_id"), o.value(QLatin1String("id")).toString());
                p.insert(QStringLiteral("drive_type"), o.value(QLatin1String("driveType")).toString());
                if (d.email.isEmpty()) d.email = o.value(QLatin1String("owner")).toObject().value(QLatin1String("user")).toObject().value(QLatin1String("email")).toString();
                createDrive(d, {{"type", type}, {"parameters", p}}, QString(), tell);
            });
            return;
        }
        createDrive(d, {{"type", type}, {"parameters", p}}, QString(), tell);
    }, this);
    Flow f;
    f.kind = kind;
    f.started = now();
    m_flows.insert(id, f);
    updateFirewall();   // the service's sign-in and API hosts
    if (const QString why = signIn->start(); !why.isEmpty()) {
        m_flows.remove(id);
        updateFirewall();
        signIn->deleteLater();
        reply({{"error", why}});
        return;
    }
    reply({{"flow", id}});
}
