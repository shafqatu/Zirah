#include "registry.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSysInfo>
#include <QUrlQuery>

namespace lockers
{
QString ImageRef::full() const
{
    return registry + '/' + repo + (tag.startsWith("sha256:") ? '@' + tag : ':' + tag);
}

ImageRef ImageRef::parse(const QString &text)
{
    ImageRef r;
    QString s = text.trimmed();
    if (s.startsWith("docker://")) s = s.mid(9);
    QString rest = s;
    const int slash = s.indexOf('/');
    const QString first = slash > 0 ? s.left(slash) : QString();
    if (!first.isEmpty() && (first.contains('.') || first.contains(':') || first == "localhost")) {
        r.registry = first;
        rest = s.mid(slash + 1);
    } else {
        r.registry = QStringLiteral("docker.io");
    }
    const int at = rest.indexOf('@');
    if (at > 0) { r.tag = rest.mid(at + 1); rest = rest.left(at); }
    else {
        const int colon = rest.lastIndexOf(':');
        if (colon > 0 && !rest.mid(colon).contains('/')) { r.tag = rest.mid(colon + 1); rest = rest.left(colon); }
    }
    if (r.tag.isEmpty()) r.tag = QStringLiteral("latest");
    if (r.registry == "docker.io" && !rest.contains('/')) rest = "library/" + rest;
    r.repo = rest;
    return r;
}

Registry::Registry(QObject *parent) : QObject(parent) {}

QString Registry::arch()
{
    const QString cpu = QSysInfo::currentCpuArchitecture();
    if (cpu == "arm64" || cpu.startsWith("aarch64")) return QStringLiteral("arm64");
    if (cpu == "x86_64") return QStringLiteral("amd64");
    return cpu;
}

static QString apiHost(const QString &registry)
{
    return registry == "docker.io" ? QStringLiteral("registry-1.docker.io") : registry;
}

void Registry::fetchToken(const QString &challenge, std::function<void(QString)> done)
{
    // WWW-Authenticate: Bearer realm="…",service="…",scope="…"
    QUrl url;
    QUrlQuery q;
    static const QRegularExpression kv(QStringLiteral("(\\w+)=\"([^\"]*)\""));
    for (auto it = kv.globalMatch(challenge); it.hasNext();) {
        const auto m = it.next();
        if (m.captured(1) == "realm") url = QUrl(m.captured(2));
        else q.addQueryItem(m.captured(1), m.captured(2));
    }
    if (!url.isValid() || url.scheme() != "https") { done({}); return; }
    url.setQuery(q);
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    req.setHeader(QNetworkRequest::UserAgentHeader, "zirah-lockers");
    req.setTransferTimeout(15000);
    QNetworkReply *reply = m_net.get(req);
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
        done(o.value("token").toString(o.value("access_token").toString()));
    });
}

void Registry::fetch(const ImageRef &ref, const QString &reference, const QString &bearer, int tries,
                     std::function<void(int, QByteArray, QString, QString, QString)> done, const QString &kind)
{
    QNetworkRequest req(QUrl("https://" + apiHost(ref.registry) + "/v2/" + ref.repo + '/' + kind + '/' + reference));
    req.setHeader(QNetworkRequest::UserAgentHeader, "zirah-lockers");
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    req.setRawHeader("Accept", "application/vnd.oci.image.index.v1+json, application/vnd.docker.distribution.manifest.list.v2+json, "
                               "application/vnd.oci.image.manifest.v1+json, application/vnd.docker.distribution.manifest.v2+json");
    if (!bearer.isEmpty()) req.setRawHeader("Authorization", "Bearer " + bearer.toUtf8());
    // Blobs are usually sent on to a storage service's signed address, which
    // refuses a second way of signing in: follow that step by hand, without
    // the registry's token
    const bool blob = kind == QLatin1String("blobs");
    if (blob) req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(15000);
    QNetworkReply *reply = m_net.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, ref, reference, tries, done, kind, blob] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString auth = QString::fromUtf8(reply->rawHeader("WWW-Authenticate"));
        if (status == 401 && tries > 0 && auth.startsWith("Bearer", Qt::CaseInsensitive)) {
            fetchToken(auth, [this, ref, reference, tries, done, kind](QString t) {
                if (t.isEmpty()) { done(401, {}, {}, {}, {}); return; }
                fetch(ref, reference, t, tries - 1, done, kind);
            });
            return;
        }
        // Keep the token for the next request: it is in the request we sent
        const QString sent = QString::fromUtf8(reply->request().rawHeader("Authorization")).mid(7);
        const QUrl location = reply->header(QNetworkRequest::LocationHeader).toUrl();
        const QUrl onward = reply->url().resolved(location);
        if (blob && status >= 301 && status <= 308 && location.isValid() && onward.scheme() == "https") {
            QNetworkRequest next(onward);
            next.setHeader(QNetworkRequest::UserAgentHeader, "zirah-lockers");
            next.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
            next.setTransferTimeout(15000);
            QNetworkReply *r2 = m_net.get(next);
            connect(r2, &QNetworkReply::finished, this, [r2, done, sent] {
                r2->deleteLater();
                const int st = r2->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                done(st ? st : -1, r2->readAll(), {}, r2->header(QNetworkRequest::ContentTypeHeader).toString(), sent);
            });
            return;
        }
        const QString digest = QString::fromUtf8(reply->rawHeader("Docker-Content-Digest"));
        const QString type = reply->header(QNetworkRequest::ContentTypeHeader).toString();
        done(status ? status : -1, reply->readAll(), digest, type, sent);
    });
}

void Registry::check(const QString &text, std::function<void(QVariantMap)> done)
{
    const ImageRef ref = ImageRef::parse(text);
    fetch(ref, ref.tag, {}, 2, [this, ref, done](int status, QByteArray body, QString digest, QString, QString tok) {
        if (status != 200) {
            done({{"ok", false}, {"error", status == 404 ? tr("Not found") : status == 401 ? tr("Needs signing in to this registry")
                                                       : tr("The registry didn't answer")}});
            return;
        }
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        const QJsonArray list = o.value("manifests").toArray();
        if (list.isEmpty()) {
            // One image for one chip: its config says which. Taken as fitting
            // until 11 Dec 2026, so Arch Linux's toolbox image (amd64 only) was
            // offered on arm64: 730 MB downloaded, then the box stopped the
            // moment it started.
            qint64 size = 0;
            for (const auto &l : o.value("layers").toArray()) size += qint64(l.toObject().value("size").toDouble());
            auto answer = [size, digest, done](const QString &a) {
                // When the config can't be read, the image is let through as before
                done({{"ok", true}, {"arches", a.isEmpty() ? QStringList{} : QStringList{a}}, {"fits", a.isEmpty() || a == arch()},
                      {"size", size}, {"digest", digest}, {"single", true}});
            };
            if (o.contains("architecture")) { answer(o.value("architecture").toString()); return; }   // the old schema 1
            const QString config = o.value("config").toObject().value("digest").toString();
            if (config.isEmpty()) { answer({}); return; }
            fetch(ref, config, tok, 1, [answer](int st, QByteArray b, QString, QString, QString) {
                answer(st == 200 ? QJsonDocument::fromJson(b).object().value("architecture").toString() : QString());
            }, QStringLiteral("blobs"));
            return;
        }
        QStringList arches;
        QString mine;
        for (const auto &v : list) {
            const QJsonObject m = v.toObject(), p = m.value("platform").toObject();
            const QString a = p.value("architecture").toString();
            if (p.value("os").toString() != "linux" || a.isEmpty() || a == "unknown") continue;
            if (!arches.contains(a)) arches << a;
            if (a == arch() && mine.isEmpty()) mine = m.value("digest").toString();
        }
        if (mine.isEmpty()) {
            done({{"ok", true}, {"arches", arches}, {"fits", false}, {"size", 0}, {"digest", digest}});
            return;
        }
        fetch(ref, mine, tok, 1, [arches, digest, done](int st, QByteArray b, QString, QString, QString) {
            qint64 size = 0;
            const QJsonObject m = QJsonDocument::fromJson(b).object();
            for (const auto &l : m.value("layers").toArray()) size += qint64(l.toObject().value("size").toDouble());
            done({{"ok", st == 200}, {"arches", arches}, {"fits", true}, {"size", size}, {"digest", digest}});
        });
    });
}
}
