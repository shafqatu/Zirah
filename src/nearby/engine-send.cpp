// Nearby Share's engine: sending, and asking devices who they are.
#include "engine.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMimeDatabase>
#include <QNetworkInterface>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQueue>
#include <QStandardPaths>
#include <QUuid>

#include <functional>
#include <memory>

namespace
{
qint64 now() { return QDateTime::currentSecsSinceEpoch(); }
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
constexpr qint64 kMessagePreview = 16 * 1024;   // longer text goes as a .txt file, as LocalSend does

QUrl apiUrl(const QHostAddress &address, quint16 port, const QString &what, const QUrlQuery &query = {})
{
    QUrl u;
    u.setScheme(QStringLiteral("https"));
    u.setHost(address.toString());
    u.setPort(port);
    u.setPath(QString::fromLatin1(localsend::kApi) + what);
    if (!query.isEmpty()) u.setQuery(query);
    return u;
}
}

// ---- Asking a device who it is (/register) ---------------------------------

// The key it shows over TLS must be the one it announced (expect); a device
// added by its address has none yet, and is then shown as not checked
// Why a device couldn't be reached, in words people can act on
static QString reachWords(QNetworkReply *reply, const QString &who)
{
    const QString err = reply->errorString();
    switch (reply->error()) {
    case QNetworkReply::ConnectionRefusedError:
        return QStringLiteral("%1 isn’t answering. Is LocalSend open on it? Phones stop listening while LocalSend is in the background.").arg(who);
    case QNetworkReply::SslHandshakeFailedError:
        // LocalSend with its Encryption setting off answers in plain HTTP
        if (err.contains(QLatin1String("wrong version number"), Qt::CaseInsensitive) || err.contains(QLatin1String("packet length too long"), Qt::CaseInsensitive))
            return QStringLiteral("%1 has LocalSend’s Encryption turned off. Turn it on in LocalSend’s settings there: Nearby Share only sends encrypted.").arg(who);
        return QStringLiteral("%1’s key couldn’t be checked, so nothing was sent.").arg(who);
    case QNetworkReply::TimeoutError:
    case QNetworkReply::OperationCanceledError:
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::NetworkSessionFailedError:
    case QNetworkReply::UnknownNetworkError:
        return QStringLiteral("No answer from %1. Is it on this network, with LocalSend open?").arg(who);
    default:
        return QStringLiteral("%1 can’t be reached (%2).").arg(who, err);
    }
}

namespace {
// A device's answer to /register or /info is its name card, a few hundred
// bytes: one that keeps going is cut off (its body would otherwise sit in
// memory, however long, and any device on the network can be asked)
void capReply(QNetworkReply *reply, qint64 most)
{
    QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply, most](qint64 received, qint64) {
        if (received > most) reply->abort();
    });
}
}

void Engine::registerWith(const QHostAddress &address, quint16 port, const QString &expect, bool byAddress)
{
    // One at a time to each device, and a few at once in all: each announce
    // heard on the network (anyone can send one) asks again
    const QString key = address.toString() + u'|' + QString::number(port);
    if (m_registering.contains(key) || m_registering.size() >= 32) return;
    m_registering.insert(key);
    QNetworkRequest req(apiUrl(address, port, QStringLiteral("register")));
    req.setSslConfiguration(m_id.clientConfig());
    req.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json"));
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    req.setTransferTimeout(byAddress ? 4000 : 6000);
    QNetworkReply *reply = m_net.post(req, QJsonDocument(me().toJson(false)).toJson(QJsonDocument::Compact));
    capReply(reply, 64 * 1024);
    auto shown = std::make_shared<QString>();
    connect(reply, &QNetworkReply::encrypted, this, [reply, shown, expect] {
        *shown = Identity::fingerprintOf(reply->sslConfiguration().peerCertificate());
        if (!expect.isEmpty() && shown->compare(expect, Qt::CaseInsensitive) != 0) reply->abort();   // not the device it says it is
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, shown, address, port, byAddress, key] {
        reply->deleteLater();
        m_registering.remove(key);
        if (reply->error() != QNetworkReply::NoError || shown->isEmpty()) {
            if (qEnvironmentVariableIsSet("ZIRAH_NEARBY_DEBUG"))
                qWarning("zirah-nearby: register with %s:%d: %s (key shown: %s)", qPrintable(address.toString()), port,
                         qPrintable(reply->errorString()), qPrintable(*shown));
            if (byAddress && m_addressCheck.state == QLatin1String("trying") && m_addressCheck.address.isEqual(address) && m_addressCheck.port == port) {
                const QString why = reachWords(reply, QStringLiteral("That device"));
                if (reply->error() != QNetworkReply::SslHandshakeFailedError) { addressDone(address, port, QStringLiteral("failed"), why); return; }
                // Plain HTTP, most likely: ask its name (only its public info) to say whose setting to change
                QNetworkRequest info(QUrl(QStringLiteral("http://%1:%2/api/localsend/v2/info").arg(address.toString()).arg(port)));
                info.setTransferTimeout(3000);
                QNetworkReply *r = m_net.get(info);
                capReply(r, 16 * 1024);
                connect(r, &QNetworkReply::finished, this, [this, r, address, port, why] {
                    r->deleteLater();
                    const QString alias = QJsonDocument::fromJson(r->read(16 * 1024)).object().value(QLatin1String("alias")).toString().left(64);
                    if (r->error() != QNetworkReply::NoError || alias.isEmpty()) { addressDone(address, port, QStringLiteral("failed"), why); return; }
                    addressDone(address, port, QStringLiteral("failed"),
                                QStringLiteral("“%1” has LocalSend’s Encryption turned off. Turn it on in LocalSend’s settings there: Nearby Share only sends encrypted.").arg(alias), alias);
                });
            }
            return;
        }
        localsend::DeviceInfo info = localsend::DeviceInfo::fromJson(QJsonDocument::fromJson(reply->read(64 * 1024)).object());
        if (info.fingerprint.isEmpty()) info.fingerprint = *shown;
        if (!info.valid() || info.fingerprint.compare(m_id.fingerprint(), Qt::CaseInsensitive) == 0) {
            if (byAddress && m_addressCheck.address.isEqual(address) && m_addressCheck.port == port)
                addressDone(address, port, QStringLiteral("failed"), info.valid() ? QStringLiteral("That’s this computer.") : QStringLiteral("Something answered there, but not LocalSend."));
            return;
        }
        info.port = port;
        info.protocol = QStringLiteral("https");
        notePeer(info, address, shown->compare(info.fingerprint, Qt::CaseInsensitive) == 0, byAddress);
        if (byAddress && m_addressCheck.address.isEqual(address) && m_addressCheck.port == port)
            addressDone(address, port, QStringLiteral("found"), {}, info.alias);
    });
}

QString Engine::addAddress(const QString &host)
{
    QString h = host.trimmed();
    quint16 port = localsend::kPort;
    if (const qsizetype colon = h.lastIndexOf(u':'); colon > 0 && !h.contains(u'[') && h.count(u':') == 1) {
        port = quint16(h.mid(colon + 1).toUInt());
        h = h.left(colon);
        if (!port) return QStringLiteral("That port isn’t a number.");
    }
    const QHostAddress a(h);
    if (a.isNull()) return QStringLiteral("Type an address such as 192.168.1.20.");
    m_addressCheck = AddressCheck{a, port, host.trimmed(), QStringLiteral("trying"), {}, {}};
    emit changed();
    registerWith(a, port, {}, true);
    return {};
}

void Engine::addressDone(const QHostAddress &address, quint16 port, const QString &state, const QString &why, const QString &alias)
{
    if (!m_addressCheck.address.isEqual(address) || m_addressCheck.port != port) return;
    m_addressCheck.state = state;
    m_addressCheck.why = why;
    m_addressCheck.alias = alias;
    emit changed();
}

// Every address on this network (up to 1024 of them), a few at a time: for
// networks where announcements don't get through
void Engine::lookHarder()
{
    QNetworkAddressEntry entry;
    for (const QNetworkAddressEntry &e : QNetworkInterface::interfaceFromName(m_netId.section(u'/', 0, 0)).addressEntries())
        if (e.ip().protocol() == QAbstractSocket::IPv4Protocol && !e.ip().isLoopback()) { entry = e; break; }
    if (entry.ip().isNull() || entry.prefixLength() < 22) return;
    const quint32 self = entry.ip().toIPv4Address();
    const quint32 mask = entry.netmask().toIPv4Address();
    const quint32 first = (self & mask) + 1, last = (self | ~mask) - 1;
    auto queue = std::make_shared<QQueue<quint32>>();
    for (quint32 ip = first; ip <= last; ++ip) if (ip != self) queue->enqueue(ip);
    auto pump = std::make_shared<std::function<void()>>();
    *pump = [this, queue, pump] {
        for (int i = 0; i < 24 && !queue->isEmpty(); ++i) registerWith(QHostAddress(queue->dequeue()), localsend::kPort, {}, true);
        if (!queue->isEmpty()) QTimer::singleShot(1500, this, *pump);
    };
    (*pump)();
}

// ---- Sending ---------------------------------------------------------------

QString Engine::send(const QString &peerId, const QStringList &paths, const QString &text)
{
    const auto it = m_peers.constFind(peerId);
    if (it == m_peers.constEnd()) return {};
    auto *j = new Job;
    j->id = newId();
    j->peerId = peerId;
    j->alias = it->info.alias;
    j->model = it->info.deviceModel;
    j->type = it->info.deviceType;
    j->address = it->address;
    j->port = it->info.port;
    // Pinned to the key it announced; one added by address to the key it showed when asked
    j->expectFingerprint = it->info.fingerprint;
    j->started = now();
    j->state = QStringLiteral("asking");
    QMimeDatabase mimes;
    auto addFile = [&](const QString &path, const QString &name) {
        const QFileInfo fi(path);
        if (!fi.isFile() || !fi.isReadable() || j->offers.size() >= 2000) return;
        localsend::FileOffer f;
        f.id = newId();
        f.fileName = name;
        f.size = fi.size();
        f.fileType = mimes.mimeTypeForFile(fi).name();
        f.modified = fi.lastModified().toUTC().toString(Qt::ISODate);
        j->offers.append(f);
        j->paths.insert(f.id, fi.absoluteFilePath());
        j->order.append(f.id);
        j->total += f.size;
    };
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        if (fi.isDir()) {
            // A folder goes with its inside, as "Folder/inside/file"
            const QDir base = fi.absoluteDir();
            QDirIterator dit(fi.absoluteFilePath(), QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (dit.hasNext()) { const QString f = dit.next(); addFile(f, base.relativeFilePath(f)); }
        } else {
            addFile(fi.absoluteFilePath(), fi.fileName());
        }
    }
    if (!text.isEmpty()) {
        const QByteArray utf8 = text.toUtf8();
        if (utf8.size() <= kMessagePreview && j->offers.isEmpty()) {
            localsend::FileOffer f;
            f.id = newId();
            f.fileName = f.id + QStringLiteral(".txt");
            f.size = utf8.size();
            f.fileType = QStringLiteral("text/plain");
            f.preview = text;
            j->offers.append(f);
            j->text = text;
        } else {
            // Long text, or text with files: a .txt file of its own
            const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/nearby-text");
            QDir().mkpath(dir);
            const QString path = dir + u'/' + QStringLiteral("Text %1.txt").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH.mm")));
            QFile t(path);
            if (t.open(QIODevice::WriteOnly)) { t.write(utf8); t.close(); addFile(path, QFileInfo(path).fileName()); }
        }
    }
    if (j->offers.isEmpty()) { delete j; return {}; }
    m_jobs.append(j);
    prepare(j);
    emit changed();
    return j->id;
}

QNetworkReply *Engine::post(Job *job, const QString &path, const QUrlQuery &query, QIODevice *body, const QByteArray &type, qint64 size)
{
    QNetworkRequest req(apiUrl(job->address, job->port, path, query));
    req.setSslConfiguration(m_id.clientConfig());
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    req.setHeader(QNetworkRequest::ContentTypeHeader, type);
    if (size >= 0) req.setHeader(QNetworkRequest::ContentLengthHeader, size);
    // The other side may wait for its person as long as they like; quiet uploads stop after 2 minutes
    req.setTransferTimeout(path == QLatin1String("prepare-upload") ? 0 : 120000);
    QNetworkReply *reply = m_net.post(req, body);
    const QString expect = job->expectFingerprint;
    const QString jobId = job->id;
    connect(reply, &QNetworkReply::encrypted, this, [this, reply, expect, jobId] {
        const QString shown = Identity::fingerprintOf(reply->sslConfiguration().peerCertificate());
        if (!expect.isEmpty() && shown.compare(expect, Qt::CaseInsensitive) != 0) {
            if (Job *j = jobById(jobId)) j->error = QStringLiteral("This isn’t the device it said it was (its key changed).");
            reply->abort();
        }
    });
    return reply;
}

void Engine::prepare(Job *job)
{
    QJsonObject files;
    for (const localsend::FileOffer &f : std::as_const(job->offers)) files.insert(f.id, f.toJson());
    const QByteArray body = QJsonDocument(QJsonObject{{"info", me().toJson(false)}, {"files", files}}).toJson(QJsonDocument::Compact);
    QUrlQuery q;
    if (!job->pin.isEmpty()) q.addQueryItem(QStringLiteral("pin"), job->pin);
    auto *buf = new QBuffer;
    buf->setData(body);
    buf->open(QIODevice::ReadOnly);
    job->state = QStringLiteral("asking");
    QNetworkReply *reply = post(job, QStringLiteral("prepare-upload"), q, buf, "application/json", body.size());
    buf->setParent(reply);
    job->reply = reply;
    const QString id = job->id;
    connect(reply, &QNetworkReply::finished, this, [this, reply, id] {
        reply->deleteLater();
        Job *j = jobById(id);
        if (!j || j->state != QLatin1String("asking")) return;
        j->reply = nullptr;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonObject o = QJsonDocument::fromJson(reply->read(1 << 20)).object();
        if (status == 204) { endJob(j, QStringLiteral("done")); return; }
        if (status == 200) {
            j->sessionId = o.value(QLatin1String("sessionId")).toString();
            const QJsonObject tokens = o.value(QLatin1String("files")).toObject();
            QStringList accepted;
            for (const QString &fid : std::as_const(j->order))
                if (tokens.contains(fid)) { j->tokens.insert(fid, tokens.value(fid).toString()); accepted << fid; }
            j->order = accepted;
            if (accepted.isEmpty()) { endJob(j, QStringLiteral("done")); return; }
            j->state = QStringLiteral("sending");
            uploadNext(j);
            emit changed();
            return;
        }
        if (status == 401) {
            // The other device wants its code: the window asks for it
            const bool wrong = !j->pin.isEmpty();
            j->state = QStringLiteral("code");
            j->error = wrong ? QStringLiteral("That code wasn’t right.") : QString();
            emit changed();
            return;
        }
        if (status == 403) { endJob(j, QStringLiteral("declined"), QStringLiteral("%1 said no.").arg(j->alias)); return; }
        if (status == 409) { endJob(j, QStringLiteral("busy"), QStringLiteral("%1 is busy receiving something else.").arg(j->alias)); return; }
        if (status == 429) { endJob(j, QStringLiteral("failed"), QStringLiteral("Too many wrong codes. Try again in a few minutes.")); return; }
        endJob(j, QStringLiteral("failed"), !j->error.isEmpty() ? j->error
               : reply->error() == QNetworkReply::OperationCanceledError ? QStringLiteral("Stopped.")
               : reachWords(reply, j->alias));
    });
}

void Engine::giveCode(const QString &jobId, const QString &code)
{
    Job *j = jobById(jobId);
    if (!j || j->state != QLatin1String("code")) return;
    j->pin = code.trimmed();
    j->error.clear();
    prepare(j);
    emit changed();
}

void Engine::uploadNext(Job *job)
{
    if (job->next >= job->order.size()) {
        endJob(job, QStringLiteral("done"));
        return;
    }
    const QString fid = job->order.at(job->next);
    auto *file = new QFile(job->paths.value(fid));
    if (!file->open(QIODevice::ReadOnly)) {
        delete file;
        endJob(job, QStringLiteral("failed"), QStringLiteral("Couldn’t read %1.").arg(QFileInfo(job->paths.value(fid)).fileName()));
        return;
    }
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("sessionId"), job->sessionId);
    q.addQueryItem(QStringLiteral("fileId"), fid);
    q.addQueryItem(QStringLiteral("token"), job->tokens.value(fid));
    QNetworkReply *reply = post(job, QStringLiteral("upload"), q, file, "application/octet-stream", file->size());
    file->setParent(reply);
    job->reply = reply;
    const QString id = job->id;
    connect(reply, &QNetworkReply::uploadProgress, this, [this, id](qint64 sent, qint64) {
        if (Job *j = jobById(id)) { j->sent = j->doneBytes + sent; emit changed(); }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, id, fid] {
        reply->deleteLater();
        Job *j = jobById(id);
        if (!j || j->state != QLatin1String("sending")) return;
        j->reply = nullptr;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || status != 200) {
            endJob(j, QStringLiteral("failed"), status == 422 ? QStringLiteral("A file arrived damaged; try again.")
                   : !j->error.isEmpty() ? j->error : QStringLiteral("Stopped part way: %1").arg(reply->errorString()));
            return;
        }
        for (const localsend::FileOffer &f : std::as_const(j->offers)) if (f.id == fid) j->doneBytes += f.size;
        j->sent = j->doneBytes;
        ++j->next;
        uploadNext(j);
        emit changed();
    });
}

void Engine::cancel(const QString &jobId)
{
    Job *j = jobById(jobId);
    if (!j) return;
    if (j->state == QLatin1String("sending") && !j->sessionId.isEmpty()) {
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("sessionId"), j->sessionId);
        auto *empty = new QBuffer;
        empty->open(QIODevice::ReadOnly);
        QNetworkReply *r = post(j, QStringLiteral("cancel"), q, empty, "application/json", 0);
        empty->setParent(r);
        connect(r, &QNetworkReply::finished, r, &QObject::deleteLater);
    }
    if (j->reply) j->reply->abort();
    endJob(j, QStringLiteral("stopped"));
}

void Engine::endJob(Job *job, const QString &state, const QString &error)
{
    if (job->state == QLatin1String("done") || job->state == QLatin1String("failed") || job->state == QLatin1String("declined")
        || job->state == QLatin1String("stopped") || job->state == QLatin1String("busy"))
        return;
    job->state = state;
    if (!error.isEmpty()) job->error = error;
    if (state == QLatin1String("done")) job->sent = job->total;
    const Peer p = m_peers.value(job->peerId);
    QJsonArray items;
    for (const localsend::FileOffer &f : std::as_const(job->offers))
        items.append(QJsonObject{{"name", f.fileName}, {"size", f.size}, {"mime", f.fileType}, {"path", job->paths.value(f.id)}});
    QJsonObject entry{{"id", job->id}, {"dir", "out"}, {"time", job->started}, {"ended", now()},
                      {"peer", deviceJson(p.info, p.info.fingerprint, p.proven)}, {"total", job->total}, {"got", job->sent},
                      {"network", m_netName}, {"status", state}, {"error", job->error}};
    if (!job->text.isEmpty()) entry.insert(QStringLiteral("text"), job->text);
    else entry.insert(QStringLiteral("items"), items);
    m_store.addHistory(entry);
    if (state == QLatin1String("done") && p.proven)
        m_store.seen(QJsonObject{{"fingerprint", p.info.fingerprint}, {"alias", p.info.alias}, {"model", p.info.deviceModel}, {"type", p.info.deviceType}},
                     m_netName, job->total, 0);
    emit changed();
    // Finished sends stay on the device's bubble for a minute
    const QString id = job->id;
    QTimer::singleShot(60000, this, [this, id] {
        for (int i = 0; i < m_jobs.size(); ++i)
            if (m_jobs.at(i)->id == id) { delete m_jobs.takeAt(i); emit changed(); return; }
    });
}

Engine::Job *Engine::jobById(const QString &id)
{
    for (Job *j : std::as_const(m_jobs)) if (j->id == id) return j;
    return nullptr;
}

QJsonObject Engine::jobJson(const Job &j) const
{
    return QJsonObject{{"id", j.id}, {"peer", j.peerId}, {"alias", j.alias}, {"state", j.state}, {"error", j.error},
                       {"count", j.offers.size()}, {"total", j.total}, {"sent", j.sent}, {"text", !j.text.isEmpty()},
                       {"started", j.started}};
}

QJsonArray Engine::jobs() const
{
    QJsonArray out;
    for (const Job *j : std::as_const(m_jobs)) out.append(jobJson(*j));
    return out;
}
