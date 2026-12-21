// The services' own features Files shows: share links, the service's bin
// ("Recently deleted") and a file's page on the web.
//
// Share links: the service makes the link; Zirah offers only that
// service's choices. Nextcloud/ownCloud through its sharing API (OCS),
// Google Drive, OneDrive and Dropbox through rclone ("operations/publiclink",
// anyone with the link can view). Plain WebDAV and iCloud have none.
// The bin: Nextcloud's trashbin (WebDAV), Google Drive's trash (rclone);
// OneDrive, Dropbox and iCloud keep theirs on their web pages.
#include "service.h"
#include "cloudswire.h"
#include "secrets.h"

#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QUrl>
#include <QUrlQuery>
#include <QXmlStreamReader>

QByteArray CloudsService::secretOf(const Drive &d) const
{
    return mail::SecretStore::instance().read(d.id, QStringLiteral("password"));
}

QNetworkRequest CloudsService::serverRequest(const Drive &d, const QString &path) const
{
    QNetworkRequest r(QUrl(d.server + path));
    r.setRawHeader("Authorization", "Basic " + (d.user.toUtf8() + ':' + secretOf(d)).toBase64());
    r.setRawHeader("OCS-APIRequest", "true");
    r.setRawHeader("Accept", "application/json");
    r.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Zirah Files"));
    r.setTransferTimeout(30000);
    return r;
}

namespace
{
QString ocsError(QNetworkReply *r, const QJsonObject &o)
{
    const QString words = o.value(QLatin1String("ocs")).toObject().value(QLatin1String("meta")).toObject().value(QLatin1String("message")).toString();
    if (!words.isEmpty()) return words;
    return r->errorString();
}

// Nextcloud's paths are the files' paths under the person's folder
QString davPath(const QString &rel) { return u'/' + rel; }
}

void CloudsService::shareLink(const QJsonObject &req, Reply reply)
{
    QString rel;
    Drive *d = driveForPath(req.value(QLatin1String("path")).toString(), &rel);
    if (!d || rel.isEmpty()) { reply({{"error", tr("Only files in a cloud drive can be shared by link.")}}); return; }
    if (d->kind == QLatin1String("webdav") || d->kind == QLatin1String("icloud")) {
        reply({{"error", d->kind == QLatin1String("icloud") ? tr("iCloud Drive makes links only in Apple’s own apps.") : tr("This server has no share links.")}});
        return;
    }
    if (d->kind == QLatin1String("nextcloud")) {
        QUrlQuery f;
        f.addQueryItem(QStringLiteral("path"), davPath(rel));
        f.addQueryItem(QStringLiteral("shareType"), QStringLiteral("3"));   // a public link
        const QString can = req.value(QLatin1String("can")).toString(QStringLiteral("view"));
        f.addQueryItem(QStringLiteral("permissions"), can == QLatin1String("edit") ? QStringLiteral("15") : QStringLiteral("1"));
        if (const QString exp = req.value(QLatin1String("expires")).toString(); !exp.isEmpty()) f.addQueryItem(QStringLiteral("expireDate"), exp);
        if (const QString pw = req.value(QLatin1String("password")).toString(); !pw.isEmpty()) f.addQueryItem(QStringLiteral("password"), pw);
        QNetworkRequest r = serverRequest(*d, QStringLiteral("/ocs/v2.php/apps/files_sharing/api/v1/shares?format=json"));
        r.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
        QNetworkReply *nr = m_net.post(r, f.toString(QUrl::FullyEncoded).toUtf8());
        connect(nr, &QNetworkReply::finished, this, [nr, reply] {
            nr->deleteLater();
            const QJsonObject o = QJsonDocument::fromJson(nr->readAll()).object();
            const QJsonObject data = o.value(QLatin1String("ocs")).toObject().value(QLatin1String("data")).toObject();
            if (data.value(QLatin1String("url")).toString().isEmpty()) { reply({{"error", tr("The server didn’t make a link: %1").arg(ocsError(nr, o))}}); return; }
            reply({{"url", data.value(QLatin1String("url"))}, {"id", QString::number(data.value(QLatin1String("id")).toInteger())},
                   {"expires", data.value(QLatin1String("expiration"))}});
        });
        return;
    }
    QJsonObject p{{"fs", d->remote() + u':'}, {"remote", rel}};
    if (const QString exp = req.value(QLatin1String("expiresIn")).toString(); !exp.isEmpty()) p.insert(QStringLiteral("expire"), exp);
    m_rclone.call(QStringLiteral("operations/publiclink"), p, [reply](const QJsonObject &o, const QString &error) {
        if (!error.isEmpty()) { reply({{"error", tr("The service didn’t make a link: %1").arg(error)}}); return; }
        reply({{"url", o.value(QLatin1String("url"))}, {"id", o.value(QLatin1String("url"))}});
    }, 60000);
}

void CloudsService::stopSharing(const QJsonObject &req, Reply reply)
{
    QString rel;
    Drive *d = driveForPath(req.value(QLatin1String("path")).toString(), &rel);
    if (!d) { reply({{"error", tr("This isn’t in a cloud drive.")}}); return; }
    if (d->kind == QLatin1String("nextcloud")) {
        const QString id = req.value(QLatin1String("id")).toString();
        QNetworkReply *nr = m_net.deleteResource(serverRequest(*d, QStringLiteral("/ocs/v2.php/apps/files_sharing/api/v1/shares/") + id + QStringLiteral("?format=json")));
        connect(nr, &QNetworkReply::finished, this, [nr, reply] {
            nr->deleteLater();
            if (nr->error() != QNetworkReply::NoError) { reply({{"error", tr("The server didn’t end the link: %1").arg(nr->errorString())}}); return; }
            reply({});
        });
        return;
    }
    m_rclone.call(QStringLiteral("operations/publiclink"), {{"fs", d->remote() + u':'}, {"remote", rel}, {"unlink", true}},
                  [reply](const QJsonObject &, const QString &error) {
                      if (!error.isEmpty()) { reply({{"error", tr("The service didn’t end the link: %1").arg(error)}}); return; }
                      reply({});
                  }, 60000);
}

void CloudsService::listShares(const QJsonObject &req, Reply reply)
{
    QString rel;
    Drive *d = driveForPath(req.value(QLatin1String("path")).toString(), &rel);
    if (!d) { reply({{"error", tr("This isn’t in a cloud drive.")}}); return; }
    if (d->kind != QLatin1String("nextcloud")) { reply({{"shares", QJsonArray{}}, {"canList", false}}); return; }
    QString path = QStringLiteral("/ocs/v2.php/apps/files_sharing/api/v1/shares?format=json");
    if (!rel.isEmpty()) path += QStringLiteral("&path=") + QString::fromUtf8(QUrl::toPercentEncoding(davPath(rel)));
    QNetworkReply *nr = m_net.get(serverRequest(*d, path));
    connect(nr, &QNetworkReply::finished, this, [nr, reply] {
        nr->deleteLater();
        const QJsonObject o = QJsonDocument::fromJson(nr->readAll()).object();
        if (nr->error() != QNetworkReply::NoError) { reply({{"error", ocsError(nr, o)}}); return; }
        QJsonArray out;
        for (const QJsonValue &v : o.value(QLatin1String("ocs")).toObject().value(QLatin1String("data")).toArray()) {
            const QJsonObject s = v.toObject();
            if (s.value(QLatin1String("share_type")).toInt() != 3) continue;
            out.append(QJsonObject{{"id", QString::number(s.value(QLatin1String("id")).toInteger())}, {"url", s.value(QLatin1String("url"))},
                                   {"path", s.value(QLatin1String("path"))}, {"expires", s.value(QLatin1String("expiration"))},
                                   {"edit", (s.value(QLatin1String("permissions")).toInt() & 2) != 0},
                                   {"password", s.value(QLatin1String("has_password")).toBool() || !s.value(QLatin1String("password")).toString().isEmpty()}});
        }
        reply({{"shares", out}, {"canList", true}});
    });
}

// ---- the bin ---------------------------------------------------------------------------------------

void CloudsService::listBin(const QJsonObject &req, Reply reply)
{
    Drive *d = drive(req.value(QLatin1String("drive")).toString());
    if (!d) { reply({{"error", tr("There’s no such drive.")}}); return; }
    if (d->kind == QLatin1String("nextcloud")) {
        QNetworkRequest r = serverRequest(*d, QStringLiteral("/remote.php/dav/trashbin/") + QString::fromUtf8(QUrl::toPercentEncoding(d->user)) + QStringLiteral("/trash"));
        r.setRawHeader("Depth", "1");
        r.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/xml"));
        const QByteArray body = "<?xml version=\"1.0\"?><d:propfind xmlns:d=\"DAV:\" xmlns:nc=\"http://nextcloud.org/ns\"><d:prop>"
                                "<nc:trashbin-filename/><nc:trashbin-original-location/><nc:trashbin-deletion-time/><d:getcontentlength/>"
                                "<d:resourcetype/></d:prop></d:propfind>";
        QNetworkReply *nr = m_net.sendCustomRequest(r, "PROPFIND", body);
        const QString base = r.url().path();
        connect(nr, &QNetworkReply::finished, this, [nr, reply, base] {
            nr->deleteLater();
            if (nr->error() != QNetworkReply::NoError) { reply({{"error", tr("The server’s bin didn’t open: %1").arg(nr->errorString())}}); return; }
            QJsonArray items;
            QXmlStreamReader x(nr->readAll());
            QJsonObject cur;
            QString text;
            while (!x.atEnd()) {
                x.readNext();
                if (x.isStartElement() && x.name() == QLatin1String("response")) cur = {};
                else if (x.isCharacters()) text += x.text();
                else if (x.isStartElement()) text.clear();
                else if (x.isEndElement()) {
                    const auto n = x.name();
                    if (n == QLatin1String("href")) cur.insert(QStringLiteral("href"), QUrl::fromPercentEncoding(text.toUtf8()));
                    else if (n == QLatin1String("trashbin-filename")) cur.insert(QStringLiteral("name"), text);
                    else if (n == QLatin1String("trashbin-original-location")) cur.insert(QStringLiteral("original"), text);
                    else if (n == QLatin1String("trashbin-deletion-time")) cur.insert(QStringLiteral("deleted"), text.toLongLong());
                    else if (n == QLatin1String("getcontentlength")) cur.insert(QStringLiteral("size"), text.toLongLong());
                    else if (n == QLatin1String("response")) {
                        const QString href = cur.value(QLatin1String("href")).toString();
                        const QString item = href.section(u'/', -1, -1, QString::SectionSkipEmpty);
                        if (!cur.value(QLatin1String("name")).toString().isEmpty() && !href.endsWith(base) && !(href + u'/').endsWith(base + u'/')) {
                            cur.insert(QStringLiteral("id"), item);
                            items.append(cur);
                        }
                    }
                    text.clear();
                }
            }
            reply({{"items", items}, {"canRestore", true}, {"keeps", tr("at least 30 days; sooner if the server needs room")}});
        });
        return;
    }
    if (d->kind == QLatin1String("google")) {
        m_rclone.call(QStringLiteral("operations/list"), {{"fs", d->remote() + QStringLiteral(",trashed_only=true:")}, {"remote", ""},
                                                          {"opt", QJsonObject{{"recurse", true}, {"filesOnly", true}}}},
                      [reply](const QJsonObject &o, const QString &error) {
                          if (!error.isEmpty()) { reply({{"error", error}}); return; }
                          QJsonArray items;
                          for (const QJsonValue &v : o.value(QLatin1String("list")).toArray()) {
                              const QJsonObject f = v.toObject();
                              items.append(QJsonObject{{"id", f.value(QLatin1String("Path"))}, {"name", f.value(QLatin1String("Name"))},
                                                       {"original", f.value(QLatin1String("Path"))}, {"size", f.value(QLatin1String("Size"))},
                                                       {"deleted", QDateTime::fromString(f.value(QLatin1String("ModTime")).toString(), Qt::ISODateWithMs).toSecsSinceEpoch()}});
                          }
                          reply({{"items", items}, {"canRestore", true}, {"keeps", tr("30 days")}});
                      }, 120000);
        return;
    }
    if (d->kind == QLatin1String("webdav")) { reply({{"items", QJsonArray{}}, {"canRestore", false}, {"none", true}, {"keeps", tr("nothing: deleting removes at once")}}); return; }
    // OneDrive, Dropbox, iCloud: their bins are on their web pages
    const QString web = d->kind == QLatin1String("microsoft") ? QStringLiteral("https://onedrive.live.com/?v=recyclebin")
                      : d->kind == QLatin1String("dropbox") ? QStringLiteral("https://www.dropbox.com/deleted_files")
                                                            : QStringLiteral("https://www.icloud.com/iclouddrive/recently-deleted");
    reply({{"items", QJsonArray{}}, {"canRestore", false}, {"web", web},
           {"keeps", d->kind == QLatin1String("microsoft") ? tr("30 days (personal), 93 days (work)") : d->kind == QLatin1String("dropbox") ? tr("depends on the plan") : tr("30 days")}});
}

void CloudsService::restoreFromBin(const QJsonObject &req, Reply reply)
{
    Drive *d = drive(req.value(QLatin1String("drive")).toString());
    if (!d) { reply({{"error", tr("There’s no such drive.")}}); return; }
    const QString item = req.value(QLatin1String("item")).toString();
    if (d->kind == QLatin1String("nextcloud")) {
        const QString user = QString::fromUtf8(QUrl::toPercentEncoding(d->user));
        QNetworkRequest r = serverRequest(*d, QStringLiteral("/remote.php/dav/trashbin/") + user + QStringLiteral("/trash/") + QString::fromUtf8(QUrl::toPercentEncoding(item)));
        r.setRawHeader("Destination", (d->server + QStringLiteral("/remote.php/dav/trashbin/") + user + QStringLiteral("/restore/") + QString::fromUtf8(QUrl::toPercentEncoding(item))).toUtf8());
        QNetworkReply *nr = m_net.sendCustomRequest(r, "MOVE");
        const QString id = d->id;
        connect(nr, &QNetworkReply::finished, this, [this, nr, reply, id] {
            nr->deleteLater();
            if (nr->error() != QNetworkReply::NoError) { reply({{"error", tr("The server didn’t put it back: %1").arg(nr->errorString())}}); return; }
            if (Drive *d = drive(id)) refresh(*d, QString());
            reply({});
        });
        return;
    }
    if (d->kind == QLatin1String("google")) {
        // Drive's untrash brings back what's under a path
        m_rclone.call(QStringLiteral("backend/command"), {{"command", "untrash"}, {"fs", d->remote() + u':' + item}},
                      [this, reply, id = d->id](const QJsonObject &, const QString &error) {
                          if (!error.isEmpty()) { reply({{"error", error}}); return; }
                          if (Drive *d = drive(id)) refresh(*d, QString());
                          reply({});
                      }, 120000);
        return;
    }
    reply({{"error", tr("This service puts things back only on its web page.")}});
}

void CloudsService::emptyBin(const QJsonObject &req, Reply reply)
{
    Drive *d = drive(req.value(QLatin1String("drive")).toString());
    if (!d) { reply({{"error", tr("There’s no such drive.")}}); return; }
    if (d->kind == QLatin1String("nextcloud")) {
        QNetworkReply *nr = m_net.deleteResource(serverRequest(*d, QStringLiteral("/remote.php/dav/trashbin/") + QString::fromUtf8(QUrl::toPercentEncoding(d->user)) + QStringLiteral("/trash")));
        connect(nr, &QNetworkReply::finished, this, [nr, reply] {
            nr->deleteLater();
            if (nr->error() != QNetworkReply::NoError) { reply({{"error", nr->errorString()}}); return; }
            reply({});
        });
        return;
    }
    if (d->kind == QLatin1String("google")) {
        m_rclone.call(QStringLiteral("operations/cleanup"), {{"fs", d->remote() + u':'}}, [reply](const QJsonObject &, const QString &error) {
            reply(error.isEmpty() ? QJsonObject{} : QJsonObject{{"error", error}});
        }, 300000);
        return;
    }
    reply({{"error", tr("This service empties its bin only on its web page.")}});
}

// A file's page at the service, for "Open on the web" (and Google Docs,
// which have no file to open)
void CloudsService::webAddress(const QJsonObject &req, Reply reply)
{
    QString rel;
    Drive *d = driveForPath(req.value(QLatin1String("path")).toString(), &rel);
    if (!d) { reply({{"error", tr("This isn’t in a cloud drive.")}}); return; }
    if (d->kind == QLatin1String("nextcloud")) {
        const QString dir = rel.contains(u'/') ? u'/' + rel.section(u'/', 0, -2) : QStringLiteral("/");
        QUrl u(d->server + QStringLiteral("/index.php/apps/files/"));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("dir"), QFileInfo(req.value(QLatin1String("path")).toString()).isDir() ? u'/' + rel : dir);
        if (!QFileInfo(req.value(QLatin1String("path")).toString()).isDir()) q.addQueryItem(QStringLiteral("scrollto"), rel.section(u'/', -1));
        u.setQuery(q);
        reply({{"url", u.toString()}});
        return;
    }
    if (d->kind == QLatin1String("webdav")) { reply({{"url", d->server}}); return; }
    if (d->kind == QLatin1String("icloud")) { reply({{"url", QStringLiteral("https://www.icloud.com/iclouddrive/")}}); return; }
    // The services with ids: ask rclone for the file's id
    m_rclone.call(QStringLiteral("operations/stat"), {{"fs", d->remote() + u':'}, {"remote", rel}, {"opt", QJsonObject{{"showHash", false}}}},
                  [reply, kind = d->kind, rel](const QJsonObject &o, const QString &error) {
                      const QString id = o.value(QLatin1String("item")).toObject().value(QLatin1String("ID")).toString();
                      if (!error.isEmpty() || id.isEmpty()) {
                          const QString home = kind == QLatin1String("google") ? QStringLiteral("https://drive.google.com/")
                                             : kind == QLatin1String("microsoft") ? QStringLiteral("https://onedrive.live.com/")
                                                                                   : QStringLiteral("https://www.dropbox.com/home/") + rel.section(u'/', 0, -2);
                          reply({{"url", home}});
                          return;
                      }
                      if (kind == QLatin1String("google")) reply({{"url", QStringLiteral("https://drive.google.com/open?id=") + id}});
                      else if (kind == QLatin1String("microsoft")) reply({{"url", QStringLiteral("https://onedrive.live.com/?id=") + id}});
                      else reply({{"url", QStringLiteral("https://www.dropbox.com/home/") + rel.section(u'/', 0, -2)}});
                  }, 60000);
}
