#include "dav.h"

#include <QCryptographicHash>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSslCertificate>
#include <QSslError>
#include <QXmlStreamReader>

namespace pim
{
namespace
{
const QString kDav = QStringLiteral("DAV:");
const QString kCal = QStringLiteral("urn:ietf:params:xml:ns:caldav");
const QString kCard = QStringLiteral("urn:ietf:params:xml:ns:carddav");
const QString kCs = QStringLiteral("http://calendarserver.org/ns/");
const QString kApple = QStringLiteral("http://apple.com/ns/ical/");
constexpr qint64 kMaxReply = 64LL * 1024 * 1024;

// A small tree of the server's XML
struct Node
{
    QString ns, name, text;
    QHash<QString, QString> attrs;
    QList<Node> kids;
    const Node *child(const QString &n, const QString &l) const
    {
        for (const Node &k : kids)
            if (k.ns == n && k.name == l) return &k;
        return nullptr;
    }
    QList<const Node *> children(const QString &n, const QString &l) const
    {
        QList<const Node *> out;
        for (const Node &k : kids)
            if (k.ns == n && k.name == l) out << &k;
        return out;
    }
};

Node parseXml(const QByteArray &xml)
{
    Node root;
    QList<Node *> stack{&root};
    QXmlStreamReader r(xml);
    int depth = 0;
    while (!r.atEnd()) {
        r.readNext();
        if (r.isStartElement()) {
            if (++depth > 40) break;
            Node n;
            n.ns = r.namespaceUri().toString();
            n.name = r.name().toString();
            for (const QXmlStreamAttribute &a : r.attributes()) n.attrs.insert(a.name().toString(), a.value().toString());
            stack.last()->kids << n;
            stack << &stack.last()->kids.last();
        } else if (r.isEndElement()) {
            --depth;
            if (stack.size() > 1) stack.removeLast();
        } else if (r.isCharacters() && stack.size() > 1) {
            stack.last()->text += r.text();
        }
    }
    return root;
}

struct Response
{
    QString href;
    int status = 200;               // the response's own status (404: gone, in sync reports)
    QHash<QString, const Node *> props;   // "ns|name" → the property (200 propstat only)
    std::shared_ptr<const Node> tree;     // what props point into, kept alive with them
};

int statusCode(const QString &line)
{
    // "HTTP/1.1 404 Not Found"
    const QStringList w = line.simplified().split(' ');
    return w.size() >= 2 ? w.at(1).toInt() : 0;
}

// The responses of a multistatus. Their props point into `root`: with a
// tree parsed on the spot (responses(parseXml(…))), the Node&& overload keeps
// the tree alive with them; it used to be freed at the end of the expression.
QList<Response> responses(const Node &root)
{
    QList<Response> out;
    const Node *ms = root.child(kDav, "multistatus");
    if (!ms) return out;
    for (const Node *r : ms->children(kDav, "response")) {
        Response x;
        if (const Node *h = r->child(kDav, "href")) x.href = h->text.trimmed();
        if (const Node *s = r->child(kDav, "status")) x.status = statusCode(s->text);
        for (const Node *ps : r->children(kDav, "propstat")) {
            const Node *st = ps->child(kDav, "status");
            if (st && statusCode(st->text) != 200) continue;
            if (const Node *p = ps->child(kDav, "prop"))
                for (const Node &k : p->kids) x.props.insert(k.ns + "|" + k.name, &k);
        }
        out << x;
    }
    return out;
}

QList<Response> responses(Node &&root)
{
    auto tree = std::make_shared<const Node>(std::move(root));
    QList<Response> out = responses(*tree);
    for (Response &x : out) x.tree = tree;
    return out;
}

QString hrefIn(const Response &r, const QString &ns, const QString &name)
{
    const Node *p = r.props.value(ns + "|" + name);
    if (!p) return {};
    const Node *h = p->child(kDav, "href");
    return h ? h->text.trimmed() : p->text.trimmed();
}

QString textOf(const Response &r, const QString &ns, const QString &name)
{
    const Node *p = r.props.value(ns + "|" + name);
    return p ? p->text.trimmed() : QString();
}

bool loopback(const QUrl &u)
{
    const QString h = u.host();
    if (h == "localhost") return true;
    QHostAddress a;
    return a.setAddress(h) && a.isLoopback();
}

// Scheme, host and port, with the port filled in when the URL leaves it out
QString originOf(const QUrl &u)
{
    return u.scheme().toLower() + "://" + u.host().toLower() + ":" + QString::number(u.port(u.scheme() == "https" ? 443 : 80));
}

// Whether the account's name and password (or token) may go to `u`: only to
// the account's own server (scheme, host and port), or a name under it over
// HTTPS (example.com sending discovery to dav.example.com), never to a host
// only a server's answer named (an href, a redirect, a home set). iCloud and
// Fastmail keep people on their own numbered hosts, so theirs count as one.
bool ownServer(const DavConfig &c, const QUrl &u)
{
    if (!u.isValid() || u.host().isEmpty()) return false;
    const QString host = u.host().toLower();
    for (const QUrl &own : {c.calendars, c.contacts}) {
        if (!own.isValid() || own.host().isEmpty()) continue;
        if (originOf(u) == originOf(own)) return true;
        if (u.scheme() != "https" || own.scheme() != "https" || u.port(443) != own.port(443)) continue;
        const QString mine = own.host().toLower();
        if (QHostAddress(mine).isNull() && host.endsWith("." + mine)) return true;
        for (const char *family : {"icloud.com", "fastmail.com"}) {
            const QString f = QString::fromLatin1(family);
            if ((mine == f || mine.endsWith("." + f)) && (host == f || host.endsWith("." + f))) return true;
        }
    }
    return false;
}

QString samePath(const QString &href)
{
    QString p = QUrl::fromPercentEncoding(href.toUtf8());
    while (p.endsWith('/')) p.chop(1);
    return p;
}

QByteArray xmlEscape(const QString &s)
{
    return s.toHtmlEscaped().toUtf8();
}

const char *kPropfindHome =
    R"(<?xml version="1.0" encoding="utf-8"?><d:propfind xmlns:d="DAV:" xmlns:c="urn:ietf:params:xml:ns:caldav" xmlns:a="urn:ietf:params:xml:ns:carddav">)"
    R"(<d:prop><d:current-user-principal/><d:resourcetype/><c:calendar-home-set/><a:addressbook-home-set/><c:calendar-user-address-set/></d:prop></d:propfind>)";

const char *kPropfindCollections =
    R"(<?xml version="1.0" encoding="utf-8"?><d:propfind xmlns:d="DAV:" xmlns:c="urn:ietf:params:xml:ns:caldav" xmlns:a="urn:ietf:params:xml:ns:carddav" )"
    R"(xmlns:cs="http://calendarserver.org/ns/" xmlns:ic="http://apple.com/ns/ical/"><d:prop><d:resourcetype/><d:displayname/>)"
    R"(<ic:calendar-color/><c:calendar-description/><a:addressbook-description/><c:supported-calendar-component-set/>)"
    R"(<d:current-user-privilege-set/><cs:getctag/><d:sync-token/></d:prop></d:propfind>)";

const char *kPropfindEtags =
    R"(<?xml version="1.0" encoding="utf-8"?><d:propfind xmlns:d="DAV:" xmlns:cs="http://calendarserver.org/ns/">)"
    R"(<d:prop><d:getetag/><d:resourcetype/><d:sync-token/><cs:getctag/></d:prop></d:propfind>)";
}

Dav::Dav(QNetworkAccessManager *nam, const DavConfig &config, QObject *parent)
    : QObject(parent), m_nam(nam), m_config(config), m_alive(std::make_shared<bool>(true))
{
}

Dav::~Dav()
{
    *m_alive = false;
}

bool Dav::allowedUrl(const QUrl &u)
{
    if (!u.isValid() || u.host().isEmpty()) return false;
    if (u.scheme() == "https") return true;
    return u.scheme() == "http" && loopback(u);
}

QUrl Dav::startUrl(const QString &kind, const QString &serverKind, const QString &server, const QString &email)
{
    Q_UNUSED(email);
    const bool cal = kind == "calendar";
    if (serverKind == "icloud") return QUrl(cal ? "https://caldav.icloud.com/" : "https://contacts.icloud.com/");
    if (serverKind == "fastmail") return QUrl(cal ? "https://caldav.fastmail.com/" : "https://carddav.fastmail.com/");
    if (serverKind == "google") return QUrl(cal ? "https://apidata.googleusercontent.com/caldav/v2/" : "https://www.googleapis.com/.well-known/carddav");
    QString s = server.trimmed();
    if (s.isEmpty()) return {};
    if (!s.contains("://")) s = "https://" + s;
    QUrl u(s);
    if (serverKind == "nextcloud" && (u.path().isEmpty() || u.path() == "/")) u.setPath("/remote.php/dav/");
    if (u.path().isEmpty()) u.setPath("/");
    return u;
}

QString Dav::newHref(const QUrl &collection, const QString &uid, const QString &kind)
{
    QString safe;
    for (const QChar c : uid) safe += (c.isLetterOrNumber() || c == '-' || c == '_' || c == '.') && c.unicode() < 128 ? c : QChar('-');
    if (safe.isEmpty() || safe.size() > 120) safe = QString::fromLatin1(QCryptographicHash::hash(uid.toUtf8(), QCryptographicHash::Sha1).toHex());
    QString path = collection.path();
    if (!path.endsWith('/')) path += '/';
    return path + safe + (kind == "contacts" ? ".vcf" : ".ics");
}

void Dav::send(const QByteArray &verb, const QUrl &url, const QByteArray &body, const QHash<QByteArray, QByteArray> &headers,
               std::function<void(const Reply &)> done, int hops)
{
    if (!allowedUrl(url)) {
        Reply r;
        r.error = tr("Zirah only talks to calendar servers over HTTPS (%1).").arg(url.host());
        done(r);
        return;
    }
    // Every request carries the account's secret, so each one (hrefs, home
    // sets and redirects the server named included) goes to its own server only
    if ((!m_config.bearer.isEmpty() || !m_config.username.isEmpty()) && !ownServer(m_config, url)) {
        Reply r;
        r.error = tr("The server sent Zirah to another site (%1), so it stopped there.").arg(url.host());
        done(r);
        return;
    }
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(60 * 1000);
    req.setHeader(QNetworkRequest::UserAgentHeader, "Zirah-Calendar/1.0");
    if (!m_config.bearer.isEmpty()) req.setRawHeader("Authorization", "Bearer " + m_config.bearer.toUtf8());
    else if (!m_config.username.isEmpty())
        req.setRawHeader("Authorization", "Basic " + (m_config.username.toUtf8() + ":" + m_config.password).toBase64());
    for (auto it = headers.begin(); it != headers.end(); ++it) req.setRawHeader(it.key(), it.value());
    if (!body.isEmpty() && !headers.contains("Content-Type")) req.setRawHeader("Content-Type", "application/xml; charset=utf-8");
    QNetworkReply *reply = m_nam->sendCustomRequest(req, verb, body);
    auto ssl = std::make_shared<Reply>();
    const QString pin = m_config.pin;
    connect(reply, &QNetworkReply::sslErrors, reply, [reply, pin, ssl](const QList<QSslError> &errors) {
        QSslCertificate cert = reply->sslConfiguration().peerCertificate();
        for (const QSslError &e : errors)
            if (!e.certificate().isNull()) { cert = e.certificate(); break; }
        const QString sha = QString::fromLatin1(cert.digest(QCryptographicHash::Sha256).toHex());
        if (!pin.isEmpty() && sha.compare(pin, Qt::CaseInsensitive) == 0) {
            reply->ignoreSslErrors(errors);
            return;
        }
        ssl->sslProblem = errors.isEmpty() ? QString() : errors.first().errorString();
        ssl->certificate = QJsonObject{{"sha256", sha}, {"subject", cert.subjectDisplayName()},
                                       {"issuer", cert.issuerDisplayName()}, {"until", cert.expiryDate().toString(Qt::ISODate)},
                                       {"selfSigned", cert.isSelfSigned()}};
    });
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > kMaxReply) reply->abort();
    });
    std::weak_ptr<bool> alive = m_alive;
    const qint64 sent = body.size();
    connect(reply, &QNetworkReply::finished, this, [this, alive, reply, verb, url, body, headers, done, hops, ssl, sent] {
        reply->deleteLater();
        if (alive.expired()) return;
        Reply r = *ssl;
        r.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        r.body = reply->readAll();
        for (const auto &h : reply->rawHeaderPairs()) r.headers.insert(h.first.toLower(), h.second);
        emit traffic(m_config.account, sent + r.body.size() + 600);
        if (reply->error() != QNetworkReply::NoError && r.status == 0) {
            r.error = r.sslProblem.isEmpty() ? reply->errorString() : tr("The server's certificate isn't one Zirah can check (%1).").arg(r.sslProblem);
            done(r);
            return;
        }
        if ((r.status == 301 || r.status == 302 || r.status == 303 || r.status == 307 || r.status == 308) && hops < 5) {
            const QUrl next = url.resolved(QUrl(QString::fromUtf8(r.headers.value("location"))));
            if (url.scheme() == "https" && next.scheme() != "https" && !loopback(next)) {
                r.error = tr("The server sent Zirah to an address without HTTPS, so it stopped there.");
                done(r);
                return;
            }
            // Credentials go only to the account's own server: send() checks `next` (tokens too)
            send(r.status == 303 ? QByteArray("GET") : verb, next, r.status == 303 ? QByteArray() : body, headers, done, hops + 1);
            return;
        }
        if (r.status == 401) r.error = tr("The server didn't accept the user name and password.");
        else if (r.status == 403) r.error = tr("The server says this account may not do that.");
        else if (r.status >= 500) r.error = tr("The server had a problem (%1). Zirah tries again later.").arg(r.status);
        else if (r.status >= 400 && r.status != 404 && r.status != 412) r.error = tr("The server answered %1.").arg(r.status);
        done(r);
    });
}

void Dav::discover(const QString &kind, std::function<void(const DavFound &)> done)
{
    auto found = std::make_shared<DavFound>();
    auto self = QPointer<Dav>(this);
    // One kind at a time: its start → principal → home → the collections in it
    struct Part
    {
        QString kind;
        QUrl start;
    };
    QList<Part> parts;
    if (kind != "contacts" && m_config.calendars.isValid()) parts << Part{"calendar", m_config.calendars};
    if (kind != "calendar" && m_config.contacts.isValid()) parts << Part{"contacts", m_config.contacts};
    auto next = std::make_shared<std::function<void(int)>>();
    std::weak_ptr<std::function<void(int)>> weakNext = next;   // the pending callbacks hold it; the function itself doesn't
    *next = [this, self, parts, found, done, weakNext](int i) {
        auto next = weakNext.lock();
        if (!next) return;
        if (!self) return;
        if (i >= parts.size()) {
            found->ok = found->error.isEmpty() || !found->collections.isEmpty();
            if (found->ok) found->error.clear();
            done(*found);
            return;
        }
        const Part part = parts.at(i);
        const QString homeProp = part.kind == "calendar" ? "calendar-home-set" : "addressbook-home-set";
        const QString homeNs = part.kind == "calendar" ? kCal : kCard;
        // The collections in a home
        auto list = [this, self, part, found, next, i](const QUrl &home) {
            found->trustedByAuthority = found->certificate.isEmpty();
            if (part.kind == "calendar") found->calendarHome = home; else found->contactsHome = home;
            send("PROPFIND", home, kPropfindCollections, {{"Depth", "1"}}, [this, self, part, found, next, i, home](const Reply &r) {
                if (!self) return;
                if (r.status != 207) {
                    found->error = r.error.isEmpty() ? tr("The server didn't list its calendars (%1).").arg(r.status) : r.error;
                    (*next)(i + 1);
                    return;
                }
                for (const Response &x : responses(parseXml(r.body))) {
                    const Node *type = x.props.value(kDav + "|resourcetype");
                    if (!type) continue;
                    const bool isCal = type->child(kCal, "calendar") != nullptr;
                    const bool isBook = type->child(kCard, "addressbook") != nullptr;
                    if ((part.kind == "calendar" && !isCal) || (part.kind == "contacts" && !isBook)) continue;
                    DavCollection c;
                    c.url = home.resolved(QUrl(x.href));
                    c.kind = part.kind;
                    c.name = textOf(x, kDav, "displayname");
                    if (c.name.isEmpty()) c.name = samePath(x.href).section('/', -1);
                    c.color = textOf(x, kApple, "calendar-color").left(7);
                    c.description = textOf(x, part.kind == "calendar" ? kCal : kCard, part.kind == "calendar" ? "calendar-description" : "addressbook-description");
                    c.ctag = textOf(x, kCs, "getctag");
                    c.syncToken = textOf(x, kDav, "sync-token");
                    if (const Node *comps = x.props.value(kCal + "|supported-calendar-component-set")) {
                        bool events = false;
                        for (const Node *k : comps->children(kCal, "comp"))
                            if (k->attrs.value("name").compare("VEVENT", Qt::CaseInsensitive) == 0) events = true;
                        c.events = events || comps->kids.isEmpty();
                    }
                    if (const Node *priv = x.props.value(kDav + "|current-user-privilege-set")) {
                        bool write = false;
                        for (const Node *p : priv->children(kDav, "privilege"))
                            if (p->child(kDav, "write") || p->child(kDav, "write-content") || p->child(kDav, "all") || p->child(kDav, "bind")) write = true;
                        c.readOnly = !write;
                    }
                    found->collections << c;
                }
                if (part.kind == "calendar") {
                    // Does the server send invitations and answers itself?
                    send("OPTIONS", home, {}, {}, [self, found, next, i](const Reply &o) {
                        if (!self) return;
                        found->scheduling = o.headers.value("dav").contains("calendar-auto-schedule");
                        (*next)(i + 1);
                    });
                } else {
                    (*next)(i + 1);
                }
            });
        };
        // The principal's home
        auto fromPrincipal = [this, self, part, found, next, i, homeProp, homeNs, list](const QUrl &principal) {
            send("PROPFIND", principal, kPropfindHome, {{"Depth", "0"}}, [self, part, found, next, i, homeProp, homeNs, list, principal](const Reply &r) {
                if (!self) return;
                const QList<Response> rs = responses(parseXml(r.body));
                QString home = rs.isEmpty() ? QString() : hrefIn(rs.first(), homeNs, homeProp);
                if (!rs.isEmpty() && found->principalEmail.isEmpty()) {
                    if (const Node *set = rs.first().props.value(kCal + "|calendar-user-address-set"))
                        for (const Node *h : set->children(kDav, "href"))
                            if (h->text.trimmed().startsWith("mailto:", Qt::CaseInsensitive)) {
                                found->principalEmail = h->text.trimmed().mid(7);
                                break;
                            }
                }
                if (home.isEmpty()) {
                    if (found->error.isEmpty()) found->error = r.error.isEmpty() ? QObject::tr("The server didn't say where its %1 are.").arg(part.kind == "calendar" ? QObject::tr("calendars") : QObject::tr("address books")) : r.error;
                    (*next)(i + 1);
                    return;
                }
                list(principal.resolved(QUrl(home)));
            });
        };
        // The start (and then .well-known), for the principal
        auto candidates = std::make_shared<QList<QUrl>>();
        *candidates << part.start;
        QUrl wk = part.start;
        wk.setPath(part.kind == "calendar" ? "/.well-known/caldav" : "/.well-known/carddav");
        if (wk != part.start) *candidates << wk;
        auto tryNext = std::make_shared<std::function<void(int)>>();
        std::weak_ptr<std::function<void(int)>> weakTry = tryNext;   // held by the request in flight, not by itself
        *tryNext = [this, self, candidates, found, next, i, fromPrincipal, list, homeProp, homeNs, weakTry](int c) {
            auto tryNext = weakTry.lock();
            if (!self || !tryNext) return;
            if (c >= candidates->size()) {
                (*next)(i + 1);
                return;
            }
            const QUrl url = candidates->at(c);
            send("PROPFIND", url, kPropfindHome, {{"Depth", "0"}}, [self, url, c, candidates, found, next, i, fromPrincipal, list, homeProp, homeNs, tryNext](const Reply &r) {
                if (!self) return;
                if (!r.sslProblem.isEmpty()) {
                    found->certificate = r.certificate.value("sha256").toString();
                    found->certificateInfo = r.certificate;
                    found->error = r.error;
                    // A home-made certificate: shown first, nothing more asked of the server
                    (*next)(99);
                    return;
                }
                if (r.status == 401) {
                    found->error = r.error;
                    (*next)(99);
                    return;
                }
                const QList<Response> rs = r.status == 207 ? responses(parseXml(r.body)) : QList<Response>();
                if (rs.isEmpty()) {
                    if (found->error.isEmpty() && !r.error.isEmpty()) found->error = r.error;
                    (*tryNext)(c + 1);
                    return;
                }
                const QString principal = hrefIn(rs.first(), kDav, "current-user-principal");
                const QString home = hrefIn(rs.first(), homeNs, homeProp);
                if (!home.isEmpty()) list(url.resolved(QUrl(home)));
                else if (!principal.isEmpty()) fromPrincipal(url.resolved(QUrl(principal)));
                else (*tryNext)(c + 1);
            });
        };
        (*tryNext)(0);
    };
    (*next)(0);
}

void Dav::sync(const QUrl &collection, const QString &kind, const QString &syncToken, const QHash<QString, QString> &knownEtags,
               std::function<void(const DavSync &)> done)
{
    auto self = QPointer<Dav>(this);
    auto full = [this, self, collection, kind, knownEtags, done]() {
        send("PROPFIND", collection, kPropfindEtags, {{"Depth", "1"}}, [this, self, collection, kind, knownEtags, done](const Reply &r) {
            if (!self) return;
            DavSync s;
            s.status = r.status;
            if (r.status != 207) {
                s.error = r.error.isEmpty() ? tr("The server didn't list this calendar (%1).").arg(r.status) : r.error;
                done(s);
                return;
            }
            const QString self_ = samePath(collection.path());
            QStringList fetchList;
            for (const Response &x : responses(parseXml(r.body))) {
                if (samePath(x.href) == self_) {
                    s.syncToken = textOf(x, kDav, "sync-token");
                    s.ctag = textOf(x, kCs, "getctag");
                    continue;
                }
                const Node *type = x.props.value(kDav + "|resourcetype");
                if (type && type->child(kDav, "collection")) continue;
                const QString etag = textOf(x, kDav, "getetag");
                s.etags.insert(x.href, etag);
                if (knownEtags.value(x.href) != etag || etag.isEmpty()) fetchList << x.href;
            }
            s.full = true;
            for (auto it = knownEtags.begin(); it != knownEtags.end(); ++it)
                if (!s.etags.contains(it.key())) s.removed << it.key();
            if (fetchList.isEmpty()) {
                s.ok = true;
                done(s);
                return;
            }
            fetch(collection, kind, fetchList, [s, done](const DavSync &f) mutable {
                s.ok = f.ok;
                s.error = f.error;
                s.changed = f.changed;
                done(s);
            });
        });
    };
    if (syncToken.isEmpty()) {
        full();
        return;
    }
    const QByteArray body = R"(<?xml version="1.0" encoding="utf-8"?><d:sync-collection xmlns:d="DAV:"><d:sync-token>)" + xmlEscape(syncToken)
                            + R"(</d:sync-token><d:sync-level>1</d:sync-level><d:prop><d:getetag/></d:prop></d:sync-collection>)";
    send("REPORT", collection, body, {{"Depth", "0"}}, [this, self, collection, kind, knownEtags, done, full](const Reply &r) {
        if (!self) return;
        if (r.status != 207) {
            // An old token (403/409), or no sync-collection here: list everything
            if (r.status == 401) {
                DavSync s;
                s.status = 401;
                s.error = r.error;
                done(s);
                return;
            }
            full();
            return;
        }
        DavSync s;
        s.status = 207;
        const Node root = parseXml(r.body);
        if (const Node *ms = root.child(kDav, "multistatus"))
            if (const Node *t = ms->child(kDav, "sync-token")) s.syncToken = t->text.trimmed();
        QStringList fetchList;
        for (const Response &x : responses(root)) {
            if (samePath(x.href) == samePath(collection.path())) continue;
            if (x.status == 404) { s.removed << x.href; continue; }
            const QString etag = textOf(x, kDav, "getetag");
            if (knownEtags.value(x.href) != etag || etag.isEmpty()) fetchList << x.href;
        }
        if (fetchList.isEmpty()) {
            s.ok = true;
            done(s);
            return;
        }
        fetch(collection, kind, fetchList, [s, done](const DavSync &f) mutable {
            s.ok = f.ok;
            s.error = f.error;
            s.changed = f.changed;
            done(s);
        });
    });
}

void Dav::fetch(const QUrl &collection, const QString &kind, const QStringList &hrefs, std::function<void(const DavSync &)> done)
{
    auto out = std::make_shared<DavSync>();
    out->ok = true;
    auto self = QPointer<Dav>(this);
    auto batch = std::make_shared<std::function<void(int)>>();
    const bool cal = kind == "calendar";
    std::weak_ptr<std::function<void(int)>> weakBatch = batch;   // held by the request in flight, not by itself
    *batch = [this, self, collection, cal, hrefs, out, done, weakBatch](int from) {
        auto batch = weakBatch.lock();
        if (!self || !batch) return;
        if (from >= hrefs.size()) {
            done(*out);
            return;
        }
        const QStringList part = hrefs.mid(from, 40);
        QByteArray body = cal ? R"(<?xml version="1.0" encoding="utf-8"?><c:calendar-multiget xmlns:d="DAV:" xmlns:c="urn:ietf:params:xml:ns:caldav"><d:prop><d:getetag/><c:calendar-data/></d:prop>)"
                              : R"(<?xml version="1.0" encoding="utf-8"?><a:addressbook-multiget xmlns:d="DAV:" xmlns:a="urn:ietf:params:xml:ns:carddav"><d:prop><d:getetag/><a:address-data/></d:prop>)";
        for (const QString &h : part) body += "<d:href>" + xmlEscape(h) + "</d:href>";
        body += cal ? "</c:calendar-multiget>" : "</a:addressbook-multiget>";
        send("REPORT", collection, body, {{"Depth", "1"}}, [self, cal, part, out, from, batch, collection, this](const Reply &r) {
            if (!self) return;
            if (r.status != 207) {
                // Some servers have no multiget: one GET each
                auto i = std::make_shared<int>(0);
                auto one = std::make_shared<std::function<void()>>();
                std::weak_ptr<std::function<void()>> weakOne = one;
                *one = [this, self, i, part, out, from, batch, collection, weakOne]() {
                    auto one = weakOne.lock();
                    if (!self || !one) return;
                    if (*i >= part.size()) { (*batch)(from + 40); return; }
                    const QString href = part.at((*i)++);
                    send("GET", collection.resolved(QUrl(href)), {}, {}, [self, href, out, one](const Reply &g) {
                        if (!self) return;
                        if (g.status == 200) out->changed << DavItem{href, QString::fromUtf8(g.headers.value("etag")), g.body};
                        else if (g.status != 404) { out->ok = false; out->error = g.error; }
                        (*one)();
                    });
                };
                (*one)();
                return;
            }
            for (const Response &x : responses(parseXml(r.body))) {
                if (x.status == 404) continue;
                const QString data = textOf(x, cal ? kCal : kCard, cal ? "calendar-data" : "address-data");
                if (data.isEmpty()) continue;
                out->changed << DavItem{x.href, textOf(x, kDav, "getetag"), data.toUtf8()};
            }
            (*batch)(from + 40);
        });
    };
    (*batch)(0);
}

void Dav::put(const QUrl &collection, const QString &href, const QString &etag, const QByteArray &data, const QString &kind,
              std::function<void(const DavPut &)> done)
{
    QHash<QByteArray, QByteArray> h{{"Content-Type", kind == "contacts" ? "text/vcard; charset=utf-8" : "text/calendar; charset=utf-8"}};
    if (etag.isEmpty()) h.insert("If-None-Match", "*");
    else h.insert("If-Match", etag.toUtf8());
    send("PUT", collection.resolved(QUrl(href)), data, h, [href, done](const Reply &r) {
        DavPut p;
        p.status = r.status;
        p.href = href;
        p.etag = QString::fromUtf8(r.headers.value("etag"));
        p.ok = r.status >= 200 && r.status < 300;
        p.error = r.status == 412 ? QObject::tr("It changed on the server meanwhile.") : r.error;
        done(p);
    });
}

void Dav::remove(const QUrl &collection, const QString &href, const QString &etag, std::function<void(const DavPut &)> done)
{
    QHash<QByteArray, QByteArray> h;
    if (!etag.isEmpty()) h.insert("If-Match", etag.toUtf8());
    send("DELETE", collection.resolved(QUrl(href)), {}, h, [href, done](const Reply &r) {
        DavPut p;
        p.status = r.status;
        p.href = href;
        p.ok = (r.status >= 200 && r.status < 300) || r.status == 404;
        p.error = r.status == 412 ? QObject::tr("It changed on the server meanwhile.") : r.error;
        done(p);
    });
}

void Dav::download(const QUrl &url, const QString &etag, std::function<void(int, const QByteArray &, const QString &)> done)
{
    QUrl u = url;
    if (u.scheme() == "webcal" || u.scheme() == "webcals") u.setScheme("https");
    QHash<QByteArray, QByteArray> h;
    if (!etag.isEmpty()) h.insert("If-None-Match", etag.toUtf8());
    send("GET", u, {}, h, [done](const Reply &r) { done(r.status, r.body, QString::fromUtf8(r.headers.value("etag"))); });
}
}
