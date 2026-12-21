#include "store.h"
#include "engine.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace
{
const char *stateName(Download::State s)
{
    switch (s) {
    case Download::Queued: return "queued";
    case Download::Active: return "active";
    case Download::Paused: return "paused";
    case Download::Checking: return "checking";
    case Download::Done: return "done";
    case Download::Failed: return "failed";
    case Download::Mismatch: return "mismatch";
    case Download::Removed: return "removed";
    }
    return "queued";
}

Download::State stateFrom(const QString &s)
{
    if (s == QLatin1String("active")) return Download::Active;
    if (s == QLatin1String("paused")) return Download::Paused;
    if (s == QLatin1String("checking")) return Download::Checking;
    if (s == QLatin1String("done")) return Download::Done;
    if (s == QLatin1String("failed")) return Download::Failed;
    if (s == QLatin1String("mismatch")) return Download::Mismatch;
    return Download::Queued;
}

QString time(const QDateTime &t) { return t.isValid() ? t.toString(Qt::ISODate) : QString(); }
}

namespace store
{
QString folder()
{
    // Tests keep their list apart from the person's
    const QByteArray test = qgetenv("ZIRAH_DOWNLOADS_HOME");
    if (!test.isEmpty()) return QString::fromLocal8Bit(test);
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/downloads");
}

QString path() { return folder() + QStringLiteral("/state.json"); }

QByteArray serialize(const QList<Download *> &list)
{
    QJsonArray items;
    for (const Download *d : list) {
        QJsonArray pieces;
        for (const Piece &p : d->pieces) pieces.append(QJsonArray{double(p.start), double(p.end), double(p.done)});
        QJsonArray cookies;
        for (const QNetworkCookie &c : d->cookies) cookies.append(QString::fromUtf8(c.toRawForm(QNetworkCookie::Full)));
        items.append(QJsonObject{
            {"id", d->id}, {"url", d->url.toString()}, {"name", d->name}, {"nameFixed", d->nameFixed},
            {"folder", d->folder}, {"finalPath", d->finalPath}, {"via", d->via},
            {"page", d->page}, {"referrer", d->referrer}, {"mime", d->mime}, {"userAgent", QString::fromUtf8(d->userAgent)},
            {"cookies", cookies}, {"size", double(d->size)}, {"ranges", d->ranges}, {"probed", d->probed},
            {"etag", QString::fromLatin1(d->etag)}, {"lastModified", QString::fromLatin1(d->lastModified)},
            {"pieces", pieces}, {"state", QLatin1String(stateName(d->state))}, {"error", d->error},
            {"sumAlgo", d->sumAlgo}, {"sumExpected", d->sumExpected}, {"sumSource", d->sumSource},
            {"sumResult", d->sumResult}, {"sumActual", d->sumActual}, {"sumLookupDone", d->sumLookupDone},
            {"added", time(d->added)}, {"started", time(d->started)}, {"finished", time(d->finished)},
            {"startNow", d->startNow}, {"startedOver", d->startedOver}, {"hostLimit", d->hostLimit},
            {"watched", d->watched}, {"watchKey", d->watchKey}, {"appName", d->appName}, {"appIcon", d->appIcon},
            {"appHome", d->appHome}, {"appBadge", d->appBadge}, {"appHue", d->appHue}, {"appKind", d->appKind}});
    }
    return QJsonDocument(QJsonObject{{"version", 1}, {"downloads", items}}).toJson(QJsonDocument::Compact);
}

QList<Download *> load()
{
    QList<Download *> out;
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly) || f.size() > (64 << 20)) return out;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    const QDateTime old = QDateTime::currentDateTime().addDays(-30);
    for (const QJsonValue &v : root.value("downloads").toArray()) {
        const QJsonObject o = v.toObject();
        auto *d = new Download;
        d->id = o.value("id").toString();
        d->url = QUrl(o.value("url").toString());
        d->name = o.value("name").toString();
        d->nameFixed = o.value("nameFixed").toBool();
        d->folder = o.value("folder").toString();
        d->finalPath = o.value("finalPath").toString();
        d->via = o.value("via").toString(QStringLiteral("you"));
        d->page = o.value("page").toString();
        d->referrer = o.value("referrer").toString();
        d->mime = o.value("mime").toString();
        d->userAgent = o.value("userAgent").toString().toUtf8();
        for (const QJsonValue &c : o.value("cookies").toArray()) d->cookies += QNetworkCookie::parseCookies(c.toString().toUtf8());
        d->size = qint64(o.value("size").toDouble(-1));
        d->ranges = o.value("ranges").toBool();
        d->probed = o.value("probed").toBool();
        d->etag = o.value("etag").toString().toLatin1();
        d->lastModified = o.value("lastModified").toString().toLatin1();
        for (const QJsonValue &pv : o.value("pieces").toArray()) {
            const QJsonArray a = pv.toArray();
            Piece p;
            p.start = qint64(a.at(0).toDouble());
            p.end = qint64(a.at(1).toDouble(-1));
            p.done = qint64(a.at(2).toDouble());
            d->pieces.append(p);
        }
        d->state = stateFrom(o.value("state").toString());
        d->error = o.value("error").toString();
        d->sumAlgo = o.value("sumAlgo").toString();
        d->sumExpected = o.value("sumExpected").toString();
        d->sumSource = o.value("sumSource").toString();
        d->sumResult = o.value("sumResult").toString();
        d->sumActual = o.value("sumActual").toString();
        d->sumLookupDone = o.value("sumLookupDone").toBool();
        d->added = QDateTime::fromString(o.value("added").toString(), Qt::ISODate);
        d->started = QDateTime::fromString(o.value("started").toString(), Qt::ISODate);
        d->finished = QDateTime::fromString(o.value("finished").toString(), Qt::ISODate);
        d->startNow = o.value("startNow").toBool();
        d->startedOver = o.value("startedOver").toBool();
        d->hostLimit = o.value("hostLimit").toInt();
        d->watched = o.value("watched").toBool();
        d->watchKey = o.value("watchKey").toString();
        d->appName = o.value("appName").toString();
        d->appIcon = o.value("appIcon").toString();
        d->appHome = o.value("appHome").toString();
        d->appBadge = o.value("appBadge").toString();
        d->appHue = o.value("appHue").toString();
        d->appKind = o.value("appKind").toString();
        const bool expired = d->state == Download::Done && d->finished.isValid() && d->finished < old;
        // Another app's download may come from a site it didn't name: no address
        if (d->id.isEmpty() || (!d->url.isValid() && !d->watched) || d->folder.isEmpty() || expired) {
            delete d;
            continue;
        }
        out.append(d);
    }
    return out;
}

bool write(const QByteArray &json)
{
    QDir().mkpath(folder());
    QFile::setPermissions(folder(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QSaveFile f(path());
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    f.write(json);
    return f.commit();
}

bool anyWork()
{
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly) || f.size() > (64 << 20)) return false;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    for (const QJsonValue &v : root.value("downloads").toArray()) {
        if (v.toObject().value("watched").toBool()) continue;   // other apps' downloads are theirs to carry on
        const QString s = v.toObject().value("state").toString();
        if (s == QLatin1String("queued") || s == QLatin1String("active") || s == QLatin1String("checking")) return true;
    }
    return false;
}
}
