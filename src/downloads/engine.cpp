#include "engine.h"
#include "once.h"
#include "conditions.h"
#include "httputil.h"
#include "settings.h"
#include "store.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QStorageInfo>
#include <QUuid>
#include <QtConcurrent/QtConcurrentRun>

#include <QThreadPool>

#include <cerrno>
#include <functional>
#include <memory>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace
{
constexpr qint64 kMinSplit = 2 * 1024 * 1024;   // a piece with less left isn't split (each half ≥ 1 MiB)
constexpr qint64 kAlign = 64 * 1024;
constexpr int kMaxFailures = 12;                 // in a row, with nothing arriving: then it's "Needs you"
constexpr int kSaveMs = 4000;
constexpr int kMaxIdleWorkers = 16;
constexpr qint64 kSumFileMax = 256 * 1024;

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

mode_t currentUmask()
{
    const mode_t m = ::umask(0);
    ::umask(m);
    return m;
}
const mode_t kUmask = currentUmask();

void setAttr(const QString &path, const char *name, const QString &value)
{
    if (value.isEmpty()) return;
    const QByteArray v = value.toUtf8();
    ::setxattr(QFile::encodeName(path).constData(), name, v.constData(), size_t(v.size()), 0);
}

QString readAttr(const QString &path, const char *name)
{
    char buf[8192];
    const ssize_t n = ::getxattr(QFile::encodeName(path).constData(), name, buf, sizeof buf);
    return n > 0 ? QString::fromUtf8(buf, int(n)) : QString();
}

// What browsers call a file while it's still coming: shown without it
QString withoutPartial(const QString &name)
{
    for (const QLatin1String ext : {QLatin1String(".crdownload"), QLatin1String(".part"), QLatin1String(".partial"),
                                    QLatin1String(".download"), QLatin1String(".opdownload")})
        if (name.size() > ext.size() && name.endsWith(ext, Qt::CaseInsensitive)) return name.left(name.size() - ext.size());
    return name;
}

// Where another app's file says it came from (browsers write the
// freedesktop.org attributes themselves): web addresses only
QUrl originOf(const QString &path, const char *attr)
{
    const QUrl u(readAttr(path, attr));
    return u.isValid() && (u.scheme() == QLatin1String("https") || u.scheme() == QLatin1String("http")) && !u.host().isEmpty() ? u : QUrl();
}
}

// ---- Download -------------------------------------------------------------------------------

qint64 Download::doneBytes() const
{
    qint64 n = 0;
    for (const Piece &p : pieces) n += p.done;
    return n;
}

QString Download::partPath() const
{
    return folder + QStringLiteral("/.zirah-download-") + id + QStringLiteral(".part");
}

int Download::workers() const
{
    int n = probe ? 1 : 0;
    for (const Piece &p : pieces)
        if (p.worker) ++n;
    return n;
}

// ---- Engine ---------------------------------------------------------------------------------

Engine::Engine(DownloadSettings *settings, Conditions *conditions, QObject *parent)
    : QObject(parent), m_settings(settings), m_conditions(conditions), m_small(new QNetworkAccessManager(this))
{
    m_small->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    m_small->setCookieJar(nullptr);
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &Engine::tick);
    m_tick.start();
    // The speed limit: a bucket refilled ten times a second, holding at most 0.2 s worth
    m_refill.setInterval(100);
    connect(&m_refill, &QTimer::timeout, this, [this] {
        const qint64 limit = m_settings->speedLimitBytes();
        if (limit <= 0) {
            m_tokens = 0;
            m_refill.stop();
        } else {
            m_tokens = qMin(m_tokens + limit / 10, limit / 5);
        }
        const auto waiting = m_throttled;
        m_throttled.clear();
        for (const QPointer<Worker> &w : waiting) {
            if (!w) continue;
            w->throttled = false;
            if (Download *d = m_owner.value(w)) onReadable(d, w);
        }
    });
    connect(settings, &DownloadSettings::changed, this, [this] {
        if (m_settings->speedLimitBytes() > 0 && !m_refill.isActive()) m_refill.start();
        schedule();
    });
    if (m_settings->speedLimitBytes() > 0) m_refill.start();
    connect(conditions, &Conditions::changed, this, [this] {
        if (!m_conditions->metered()) m_anyway = false;
        schedule();
    });
}

Engine::~Engine()
{
    QThreadPool::globalInstance()->waitForDone();   // a save still being written
    for (Download *d : std::as_const(m_list)) {
        suspend(d);
        closePart(d);
    }
    store::write(store::serialize(m_list));
    qDeleteAll(m_list);
}

Download *Engine::find(const QString &id) const
{
    for (Download *d : m_list)
        if (d->id == id) return d;
    return nullptr;
}

void Engine::load()
{
    m_loading = true;
    m_list = store::load();
    for (Download *d : std::as_const(m_list)) {
        // Another app's download being written when Downloads stopped (the
        // session ended): that app carries on or not; Downloads can't know
        if (d->watched) {
            if (d->state == Download::Active) {
                d->state = Download::Failed;
                d->error = tr("%1 hadn’t finished it when the session ended.").arg(d->appName);
            } else if (d->state == Download::Checking) {
                d->settleAt = QDateTime::currentMSecsSinceEpoch();
            }
            continue;
        }
        // Connections don't survive a restart; the redirect target is found again
        if (d->state == Download::Active || d->state == Download::Checking) d->state = Download::Queued;
        d->finalUrl.clear();
        d->sampleDone = d->doneBytes();
    }
    m_loading = false;
    emit changed();   // the list as saved, before anything moves
    schedule();
}

bool Engine::hasUnfinishedWork()
{
    DownloadSettings settings;
    return settings.carryOn() && store::anyWork();
}

QString Engine::add(const NewDownload &n)
{
    if (!n.url.isValid() || (n.url.scheme() != QLatin1String("https") && n.url.scheme() != QLatin1String("http"))) return {};
    auto *d = new Download;
    d->id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    d->url = n.url;
    d->nameFixed = !n.name.trimmed().isEmpty();
    d->name = dl::safeName(d->nameFixed ? n.name : dl::nameFromUrl(n.url));
    d->folder = n.folder.isEmpty() ? m_settings->folderPath() : n.folder;
    d->via = n.via;
    // A Chrome-type browser that handed it over: its name, kept with the
    // download (shown only for "browser:…"; other apps' rows are "watched")
    if (n.via.startsWith(QLatin1String("browser:"))) d->appName = n.viaName.isEmpty() ? n.via.mid(8) : n.viaName;
    d->page = n.page;
    d->referrer = n.referrer;
    d->mime = n.mime;
    d->userAgent = n.userAgent;
    d->cookies = n.cookies;
    d->size = n.size;
    if (!n.checksum.isEmpty()) {
        QString algo;
        const QString hex = dl::normalizeChecksum(n.checksum, &algo);
        if (!hex.isEmpty()) {
            d->sumAlgo = algo;
            d->sumExpected = hex;
            d->sumSource = n.checksumSource.isEmpty() ? QStringLiteral("you") : n.checksumSource;
        }
    }
    d->startNow = n.startNow;
    d->state = n.paused ? Download::Paused : Download::Queued;
    d->added = QDateTime::currentDateTime();
    QDir().mkpath(d->folder);
    m_list.append(d);
    save(true);
    emit changed();
    schedule();
    return d->id;
}

// ---- What runs ------------------------------------------------------------------------------

QString Engine::waitReason(const Download *d) const
{
    if (!d->hasWork() || d->watched) return {};   // another app's: it goes at that app's pace
    if (m_conditions->metered() && m_settings->pauseOnMetered() && !m_anyway && !d->anyway) return QStringLiteral("metered");
    if (m_conditions->batteryLow()) return QStringLiteral("battery");
    if (m_conditions->outsideHours() && !d->startNow) return QStringLiteral("schedule");
    if (d->state == Download::Queued) return QStringLiteral("slot");
    return {};
}

void Engine::schedule()
{
    if (m_loading) return;
    bool moved = false;
    int running = 0;
    for (Download *d : std::as_const(m_list)) {
        if (d->state != Download::Active || d->watched) continue;
        const QString why = waitReason(d);
        if (!why.isEmpty()) {
            suspend(d);
            d->state = Download::Queued;
            moved = true;
        } else {
            ++running;
        }
    }
    for (Download *d : std::as_const(m_list)) {
        if (running >= m_settings->maxFiles()) break;
        if (d->state != Download::Queued || d->watched || waitReason(d) != QLatin1String("slot")) continue;
        startDownload(d);
        ++running;
        moved = true;
    }
    for (Download *d : std::as_const(m_list))
        if (d->state == Download::Active && !d->watched) ensureWorkers(d);
    if (moved) {
        save(true);
        emit changed();
    }
}

void Engine::startDownload(Download *d)
{
    d->state = Download::Active;
    if (!d->started.isValid()) d->started = QDateTime::currentDateTime();
    d->sampleDone = d->doneBytes();
    // Without ranges a stopped download can't carry on: it starts again
    if (!d->probed || (!d->ranges && d->doneBytes() > 0 && !d->pieces.isEmpty() && !d->pieces.first().complete())) {
        startProbe(d);
        return;
    }
    if (!openPart(d, false)) return;
    if (!d->sumLookupDone) lookupChecksum(d);   // it was cut short by a restart
    maybeComplete(d);
    if (d->state == Download::Active) ensureWorkers(d);
}

void Engine::suspend(Download *d)
{
    if (d->probe) {
        releaseWorker(d->probe);
        d->probe = nullptr;
    }
    for (Piece &p : d->pieces) {
        if (!p.worker) continue;
        releaseWorker(p.worker);
        p.worker = nullptr;
    }
    d->speed = 0;
}

int Engine::connectionsInUse() const { return int(m_owner.size()); }

Worker *Engine::takeWorker()
{
    Worker *w = m_idle.isEmpty() ? nullptr : m_idle.takeLast();
    if (!w) {
        w = new Worker(this);
        connect(w, &Worker::headersReady, this, [this, w] {
            if (Download *d = m_owner.value(w)) onHeaders(d, w);
        });
        connect(w, &Worker::readable, this, [this, w] {
            if (Download *d = m_owner.value(w)) onReadable(d, w);
        });
        connect(w, &Worker::finished, this, [this, w](QNetworkReply::NetworkError err, const QString &message) {
            if (Download *d = m_owner.value(w)) onFinished(d, w, err, message);
        });
    }
    return w;
}

void Engine::releaseWorker(Worker *w)
{
    if (!w) return;
    w->abort();
    m_owner.remove(w);
    m_throttled.removeAll(QPointer<Worker>(w));
    if (m_idle.size() < kMaxIdleWorkers) m_idle.append(w);
    else w->deleteLater();
}

Worker::Context Engine::contextFor(const Download *d) const
{
    return {d->cookies, d->referrer.toUtf8(), d->userAgent};
}

QByteArray Engine::ifRange(const Download *d) const
{
    if (!d->etag.isEmpty()) return d->etag;
    return d->lastModified;
}

void Engine::startProbe(Download *d)
{
    suspend(d);
    d->pieces.clear();
    d->probed = false;
    d->finalUrl.clear();
    if (!openPart(d, true)) return;
    Worker *w = takeWorker();
    m_owner.insert(w, d);
    d->probe = w;
    w->piece = -1;
    // One open-ended range: a 206 says pieces work, and this connection goes on
    // as the first piece; a 200 is the whole file on one connection.
    w->get(d->url, 0, -1, {}, contextFor(d), true);
}

bool Engine::startPiece(Download *d, int index)
{
    Piece &p = d->pieces[index];
    if (p.worker || p.complete()) return false;
    Worker *w = takeWorker();
    m_owner.insert(w, d);
    w->piece = index;
    p.worker = w;
    const QUrl url = d->finalUrl.isEmpty() ? d->url : d->finalUrl;
    w->get(url, p.pos(), p.end - 1, ifRange(d), contextFor(d), true);
    return true;
}

void Engine::ensureWorkers(Download *d)
{
    if (d->state != Download::Active || d->probe) return;
    const QString why = waitReason(d);
    if (!why.isEmpty()) return;
    if (!d->probed || d->pieces.isEmpty()) {
        startProbe(d);
        return;
    }
    if (!d->ranges) {
        // One connection for the whole file; if it stopped, it starts again
        if (!d->pieces.first().worker && !d->pieces.first().complete() && d->pieces.first().retryAt <= nowMs()) startProbe(d);
        return;
    }
    const qint64 now = nowMs();
    int perFile = m_settings->connectionsPerFile();
    if (d->hostLimit > 0) perFile = qMin(perFile, d->hostLimit);
    int budget = m_settings->maxConnections() - connectionsInUse();
    int have = d->workers();
    // Just after a restart: one connection finds where the site sends the file now
    if (d->finalUrl.isEmpty()) {
        if (have > 0 || budget <= 0) return;
        for (int i = 0; i < d->pieces.size(); ++i)
            if (!d->pieces[i].complete() && d->pieces[i].retryAt <= now) {
                startPiece(d, i);
                return;
            }
        return;
    }
    // Pieces waiting for a connection first (after a restart, or a failed one)
    for (int i = 0; i < d->pieces.size() && have < perFile && budget > 0; ++i) {
        const Piece &p = d->pieces[i];
        if (p.worker || p.complete() || p.retryAt > now) continue;
        if (startPiece(d, i)) {
            ++have;
            --budget;
        }
    }
    // Then split the piece with the most left, while connections are free
    while (have < perFile && budget > 0) {
        int best = -1;
        qint64 bestLeft = 0;
        for (int i = 0; i < d->pieces.size(); ++i) {
            const Piece &p = d->pieces[i];
            if (p.worker && p.left() > bestLeft) {
                best = i;
                bestLeft = p.left();
            }
        }
        if (best < 0 || bestLeft < kMinSplit) break;
        Piece &b = d->pieces[best];
        qint64 mid = b.pos() + bestLeft / 2;
        mid -= mid % kAlign;
        if (mid <= b.pos() + kMinSplit / 4) mid = b.pos() + bestLeft / 2;
        Piece np;
        np.start = mid;
        np.end = b.end;
        b.end = mid;
        d->pieces.append(np);
        if (!startPiece(d, int(d->pieces.size()) - 1)) break;
        ++have;
        --budget;
    }
}

// ---- Connections' events --------------------------------------------------------------------

static QString statusMessage(int status)
{
    switch (status) {
    case 401: case 403: return Engine::tr("The site refused the download (it may need you to sign in again).");
    case 404: case 410: return Engine::tr("The site says the file isn't there any more.");
    case 429: return Engine::tr("The site is busy and asked to wait.");
    default:
        if (status >= 500) return Engine::tr("The site had a problem (error %1).").arg(status);
        return Engine::tr("The site answered with error %1.").arg(status);
    }
}

void Engine::onHeaders(Download *d, Worker *w)
{
    const int status = w->status();
    if (w == d->probe) {
        qint64 first = 0, last = 0, total = -1;
        if (status == 206 && dl::parseContentRange(w->header("Content-Range"), first, last, total) && first == 0 && total > 0) {
            d->ranges = true;
            d->size = total;
        } else if (status == 200) {
            d->ranges = false;
            d->size = w->contentLength();
        } else {
            d->probe = nullptr;
            releaseWorker(w);
            if (status == 429 || status >= 500) {
                ++d->failures;
                if (d->failures < kMaxFailures) {
                    const int delay = qMin(60000, 1000 << qMin(d->failures, 6));
                    const QString id = d->id;
                    QTimer::singleShot(delay, this, [this, id] {
                        Download *dd = find(id);
                        if (dd && dd->state == Download::Active && !dd->probe) ensureWorkers(dd);
                    });
                    return;
                }
            }
            fail(d, statusMessage(status));
            return;
        }
        const QByteArray etag = w->header("ETag");
        d->etag = etag.startsWith("W/") ? QByteArray() : etag;   // weak tags can't be used to resume
        d->lastModified = w->header("Last-Modified");
        d->mime = QString::fromLatin1(w->header("Content-Type").split(';').first().trimmed());
        d->finalUrl = w->finalUrl();
        if (!d->nameFixed) {
            QString name = dl::nameFromDisposition(w->header("Content-Disposition"));
            if (name.isEmpty()) name = dl::nameFromUrl(w->finalUrl());
            if (name.isEmpty()) name = dl::nameFromUrl(d->url);
            d->name = dl::safeName(name);
        }
        // Room for it?
        if (d->size > 0) {
            const QStorageInfo disk(d->folder);
            if (disk.isValid() && disk.bytesAvailable() >= 0 && disk.bytesAvailable() < d->size) {
                d->probe = nullptr;
                releaseWorker(w);
                fail(d, tr("There isn't room for %1 in %2 (%3 free).").arg(dl::size(d->size), QFileInfo(d->folder).fileName(), dl::size(disk.bytesAvailable())));
                return;
            }
            // Its full size at once (0.9.8: the result looked at); if the disk
            // won't, each piece still lands in its place and the file grows
            if (d->ranges && ::ftruncate(d->fd, d->size) != 0)
                qWarning("zirah-downloads: couldn't make %s its full size first", qPrintable(d->name));
        }
        d->probe = nullptr;
        d->probed = true;
        Piece p;
        p.start = 0;
        p.end = d->size;   // -1 when the site doesn't say
        p.worker = w;
        d->pieces = {p};
        w->piece = 0;
        markDirty(d);
        emit changed();
        lookupChecksum(d);
        ensureWorkers(d);
        return;
    }

    if (w->piece < 0 || w->piece >= d->pieces.size()) return;
    const int index = w->piece;
    Piece &p = d->pieces[index];
    if (status == 206) {
        qint64 first = 0, last = 0, total = -1;
        if (!dl::parseContentRange(w->header("Content-Range"), first, last, total) || first != p.pos()) {
            pieceFailed(d, index, false, tr("The site sent the wrong part of the file."));
            return;
        }
        if (total >= 0 && d->size >= 0 && total != d->size) {
            startOver(d, true);
            return;
        }
        if (d->finalUrl.isEmpty()) {
            d->finalUrl = w->finalUrl();
            ensureWorkers(d);   // the rest can start now
        }
        return;
    }
    if (status == 200 || status == 416) {
        // The whole file instead of the rest: it changed on its site since
        // (If-Range), or the site stopped sending parts of files
        startOver(d, true);
        return;
    }
    pieceFailed(d, index, status == 429 || status == 503, statusMessage(status));
}

qint64 Engine::grant(qint64 wanted)
{
    if (m_settings->speedLimitBytes() <= 0) return wanted;
    const qint64 n = qMin(wanted, m_tokens);
    m_tokens -= n;
    return n;
}

void Engine::onReadable(Download *d, Worker *w)
{
    if (w->piece < 0 || w->piece >= d->pieces.size() || d->fd < 0) return;
    const int index = w->piece;
    while (true) {
        Piece &p = d->pieces[index];
        const qint64 avail = w->available();
        if (avail <= 0) return;
        qint64 want = avail;
        if (p.end >= 0) want = qMin(want, p.left());
        if (want <= 0) break;
        const qint64 n = grant(want);
        if (n <= 0) {
            if (!w->throttled) {
                w->throttled = true;
                m_throttled.append(w);
            }
            return;
        }
        const QByteArray data = w->read(n);
        if (data.isEmpty()) return;
        qint64 off = p.pos(), written = 0;
        while (written < data.size()) {
            const ssize_t r = ::pwrite(d->fd, data.constData() + written, size_t(data.size() - written), off + written);
            if (r < 0) {
                if (errno == EINTR) continue;
                fail(d, errno == ENOSPC ? tr("The disk is full.") : tr("Downloads couldn't write in %1.").arg(QFileInfo(d->folder).fileName()));
                return;
            }
            written += r;
        }
        p.done += data.size();
        w->counted += data.size();
        p.tries = 0;
        d->failures = 0;
        d->dirty = true;
        if (p.end >= 0 && p.left() <= 0) break;
    }
    // This piece is complete (perhaps because a split shortened it): free the connection
    Piece &p = d->pieces[index];
    if (p.end >= 0 && p.left() <= 0 && p.worker == w) {
        p.worker = nullptr;
        releaseWorker(w);
        maybeComplete(d);
        if (d->state == Download::Active) ensureWorkers(d);
    }
}

void Engine::onFinished(Download *d, Worker *w, QNetworkReply::NetworkError err, const QString &message)
{
    if (w == d->probe) {
        // Ended before any answer we could use
        d->probe = nullptr;
        releaseWorker(w);
        ++d->failures;
        if (d->failures >= kMaxFailures || err == QNetworkReply::InsecureRedirectError || err == QNetworkReply::TooManyRedirectsError
            || (err == QNetworkReply::HostNotFoundError && d->failures > 4)) {
            fail(d, message.isEmpty() ? tr("The site didn't answer.") : message);
            return;
        }
        const int delay = qMin(60000, 1000 << qMin(d->failures, 6));
        const QString id = d->id;
        QTimer::singleShot(delay, this, [this, id] {
            Download *dd = find(id);
            if (dd && dd->state == Download::Active && !dd->probe) ensureWorkers(dd);
        });
        return;
    }
    const int index = w->piece;
    if (index < 0 || index >= d->pieces.size()) {
        releaseWorker(w);
        return;
    }
    Piece &p = d->pieces[index];
    p.worker = nullptr;
    releaseWorker(w);
    if (err == QNetworkReply::NoError) {
        if (p.end < 0) {
            // The site didn't give the size: the end of what it sent is the end of the file
            p.end = p.pos();
            d->size = p.end;
            markDirty(d);
            maybeComplete(d);
            return;
        }
        if (p.complete()) {
            maybeComplete(d);
            if (d->state == Download::Active) ensureWorkers(d);
            return;
        }
        pieceFailed(d, index, false, tr("The connection ended early."));
        return;
    }
    const bool refused = err == QNetworkReply::ConnectionRefusedError || err == QNetworkReply::RemoteHostClosedError;
    pieceFailed(d, index, refused, message);
}

void Engine::pieceFailed(Download *d, int index, bool refused, const QString &message)
{
    Piece &p = d->pieces[index];
    if (p.worker) {
        releaseWorker(p.worker);
        p.worker = nullptr;
    }
    if (!d->ranges) {
        // One connection for the whole file: it can only start again
        ++d->failures;
        if (d->failures >= kMaxFailures) {
            fail(d, message);
            return;
        }
        p.retryAt = nowMs() + qMin(60000, 1000 << qMin(d->failures, 6));
        const QString id = d->id;
        QTimer::singleShot(int(p.retryAt - nowMs()) + 50, this, [this, id] {
            if (Download *dd = find(id)) ensureWorkers(dd);
        });
        return;
    }
    const int others = d->workers();
    if (refused && others > 0) {
        // The site takes no more connections than it already has: keep to that
        d->hostLimit = qMax(1, others);
        p.retryAt = nowMs() + 2000;
        markDirty(d);
        const QString id = d->id;
        QTimer::singleShot(2100, this, [this, id] {
            if (Download *dd = find(id)) ensureWorkers(dd);
        });
        return;
    }
    ++p.tries;
    ++d->failures;
    if (d->failures >= kMaxFailures && others == 0) {
        fail(d, message.isEmpty() ? tr("The site stopped answering.") : message);
        return;
    }
    const int delay = qMin(60000, 1000 << qMin(p.tries, 6));
    p.retryAt = nowMs() + delay;
    const QString id = d->id;
    QTimer::singleShot(delay + 50, this, [this, id] {
        if (Download *dd = find(id)) ensureWorkers(dd);
    });
}

void Engine::startOver(Download *d, bool siteChanged)
{
    suspend(d);
    if (siteChanged) {
        d->startedOver = true;
        if (++d->failures > 4) {   // keeps changing: something's wrong at the site
            fail(d, tr("The file keeps changing on its site."));
            return;
        }
        emit startedOver(d->id);
    }
    d->pieces.clear();
    d->probed = false;
    d->ranges = false;
    d->etag.clear();
    d->lastModified.clear();
    d->finalUrl.clear();
    markDirty(d);
    emit changed();
    if (d->state == Download::Active) startProbe(d);
}

void Engine::maybeComplete(Download *d)
{
    if (!d->probed || d->pieces.isEmpty() || d->state != Download::Active) return;
    for (const Piece &p : std::as_const(d->pieces))
        if (!p.complete()) return;
    finish(d);
}

// ---- Finishing ------------------------------------------------------------------------------

void Engine::finish(Download *d)
{
    suspend(d);
    closePart(d);
    d->state = Download::Checking;
    emit changed();
    // A checksum next to the file may still be on its way
    if (!d->sumLookupDone && d->sumExpected.isEmpty() && m_settings->checksums()) return;
    if (d->sumExpected.isEmpty()) {
        place(d, QString());
        return;
    }
    const QString path = d->partPath(), id = d->id;
    const auto algo = d->sumAlgo == QLatin1String("sha512") ? QCryptographicHash::Sha512 : QCryptographicHash::Sha256;
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, id] {
        const QString hex = watcher->result();
        watcher->deleteLater();
        Download *dd = find(id);
        if (!dd || dd->state != Download::Checking) return;
        if (hex.isEmpty()) {
            fail(dd, tr("Downloads couldn't read the file back to check it."));
            return;
        }
        dd->sumActual = hex;
        place(dd, hex == dd->sumExpected ? QStringLiteral("match") : QStringLiteral("mismatch"));
    });
    watcher->setFuture(QtConcurrent::run([path, algo]() -> QString {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return {};
        QCryptographicHash hash(algo);
        if (!hash.addData(&f)) return {};
        return QString::fromLatin1(hash.result().toHex());
    }));
}

void Engine::place(Download *d, const QString &result)
{
    QString final = dl::uniquePath(d->folder, d->name);
    // Firefox reserves a download's name with an empty file. When it hands the
    // download over and stops its own copy, that empty file can stay behind:
    // it's taken over, rather than this one becoming "name (2)"
    const QString wanted = d->folder + u'/' + d->name;
    if (final != wanted && d->via == QLatin1String("firefox")) {
        struct stat st{};
        if (::lstat(QFile::encodeName(wanted).constData(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size == 0 && st.st_uid == ::getuid()
            && d->added.isValid() && qint64(st.st_mtime) >= d->added.toSecsSinceEpoch() - 300)
            final = wanted;
    }
    if (::rename(QFile::encodeName(d->partPath()).constData(), QFile::encodeName(final).constData()) != 0) {
        fail(d, tr("Downloads couldn't put the file in %1.").arg(QFileInfo(d->folder).fileName()));
        return;
    }
    const QByteArray f = QFile::encodeName(final);
    // Where it came from, for Files and the question before it's opened (the
    // freedesktop.org names, and Zirah's own: src/once/CONTRACT.md)
    zirah::once::markDownloaded(final, d->url.toString(), d->page.isEmpty() ? d->referrer : d->page, QStringLiteral("Downloads"));
    // Files says "by <this>": a Chrome-type browser by its name
    setAttr(final, "user.zirah.via", d->via.startsWith(QLatin1String("browser:")) ? d->appName : d->via);
    if (!result.isEmpty()) setAttr(final, "user.zirah.checksum", d->sumAlgo + u' ' + result);
    // Not the file the site described: locked (no one may read or run it) until the person decides
    ::chmod(f.constData(), result == QLatin1String("mismatch") ? 0 : (0666 & ~kUmask));
    d->finalPath = final;
    d->name = QFileInfo(final).fileName();
    d->sumResult = result;
    d->finished = QDateTime::currentDateTime();
    d->state = result == QLatin1String("mismatch") ? Download::Mismatch : Download::Done;
    d->cookies.clear();   // not needed any more
    d->error.clear();
    save(true);
    emit changed();
    if (d->state == Download::Mismatch) emit mismatch(d->id);
    else emit finishedOne(d->id);
    schedule();
}

void Engine::fail(Download *d, const QString &message)
{
    suspend(d);
    closePart(d);
    d->state = Download::Failed;
    d->error = message;
    save(true);
    emit changed();
    emit failedOne(d->id);
    schedule();
}

bool Engine::openPart(Download *d, bool truncate)
{
    if (d->fd >= 0 && !truncate) return true;
    closePart(d);
    QDir().mkpath(d->folder);
    d->fd = ::open(QFile::encodeName(d->partPath()).constData(), O_RDWR | O_CREAT | O_CLOEXEC | (truncate ? O_TRUNC : 0), 0600);
    if (d->fd < 0) {
        d->state = Download::Failed;
        d->error = tr("Downloads can't write in %1.").arg(QFileInfo(d->folder).fileName());
        save(true);
        emit changed();
        emit failedOne(d->id);
        return false;
    }
    return true;
}

void Engine::closePart(Download *d)
{
    if (d->fd < 0) return;
    ::fdatasync(d->fd);
    ::close(d->fd);
    d->fd = -1;
}

// ---- Checksums next to the file -------------------------------------------------------------

void Engine::lookupChecksum(Download *d)
{
    if (!d->sumExpected.isEmpty() || !m_settings->checksums() || d->sumLookupDone) {
        d->sumLookupDone = true;
        return;
    }
    const QString id = d->id;
    findChecksum(d->finalUrl.isEmpty() ? d->url : d->finalUrl, {d->name}, d->userAgent,
                 [this, id](const QString &algo, const QString &hex, const QString &source) {
        Download *dd = find(id);
        if (!dd) return;
        if (!hex.isEmpty() && dd->sumExpected.isEmpty()) {
            dd->sumAlgo = algo;
            dd->sumExpected = hex;
            dd->sumSource = source;
        }
        dd->sumLookupDone = true;
        markDirty(dd);
        emit changed();
        if (dd->state == Download::Checking) finish(dd);
    });
}

void Engine::findChecksum(const QUrl &url, const QStringList &names, const QByteArray &userAgent,
                          const std::function<void(const QString &, const QString &, const QString &)> &done)
{
    // Where sites put them: name.sha256 (and the like) beside the file, or a
    // SHA256SUMS list in the same folder. Small files only, no cookies.
    const QUrl base = url.adjusted(QUrl::RemoveQuery | QUrl::RemoveFragment);
    const QString fileName = dl::nameFromUrl(base);
    const QUrl dir = base.resolved(QUrl(QStringLiteral(".")));
    QList<QUrl> candidates;
    if (!fileName.isEmpty())
        for (const char *ext : {".sha256", ".sha256sum", ".sha512"}) candidates << QUrl(base.toString() + QLatin1String(ext));
    for (const char *file : {"SHA256SUMS", "SHA512SUMS"}) candidates << dir.resolved(QUrl(QLatin1String(file)));
    QStringList want = names;
    if (!fileName.isEmpty() && !want.contains(fileName)) want.prepend(fileName);
    auto next = std::make_shared<std::function<void(int)>>();
    QPointer<Engine> self(this);
    *next = [self, candidates, want, next, done, userAgent](int i) {
        if (!self) return;
        if (i >= candidates.size()) {
            done({}, {}, {});
            return;
        }
        QNetworkRequest req(candidates.at(i));
        req.setRawHeader("User-Agent", userAgent.isEmpty() ? QByteArray("Zirah-Downloads/1.0") : userAgent);
        req.setTransferTimeout(15000);
        QNetworkReply *r = self->m_small->get(req);
        connect(r, &QNetworkReply::downloadProgress, r, [r](qint64 got, qint64) {
            if (got > kSumFileMax) r->abort();
        });
        connect(r, &QNetworkReply::finished, self, [r, i, want, next, done] {
            r->deleteLater();
            if (r->error() == QNetworkReply::NoError && r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200) {
                const QByteArray body = r->readAll();
                for (const QString &n : want) {
                    if (n.isEmpty()) continue;
                    QString algo;
                    const QString hex = dl::checksumFor(body, n, &algo);
                    if (hex.isEmpty()) continue;
                    done(algo, hex, r->url().fileName() + QStringLiteral(" on ") + r->url().host());
                    return;
                }
            }
            (*next)(i + 1);
        });
    };
    (*next)(0);
}

void Engine::inspect(const QStringList &urls)
{
    for (const QString &text : urls) {
        const QUrl url = QUrl::fromUserInput(text.trimmed());
        QVariantMap base{{"url", text.trimmed()}};
        if (!url.isValid() || (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http"))) {
            base.insert("ok", false);
            base.insert("error", tr("Not a web address"));
            emit inspected(base);
            continue;
        }
        QNetworkRequest req(url);
        req.setRawHeader("Range", "bytes=0-0");
        req.setRawHeader("Accept-Encoding", "identity");
        req.setRawHeader("User-Agent", "Zirah-Downloads/1.0");
        req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
        req.setTransferTimeout(15000);
        QNetworkReply *r = m_small->get(req);
        auto answered = std::make_shared<bool>(false);
        auto report = [this, r, base, url, answered] {
            if (*answered) return;
            *answered = true;
            QVariantMap m = base;
            const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            qint64 first = 0, last = 0, total = -1;
            bool ranges = false;
            qint64 size = -1;
            if (status == 206 && dl::parseContentRange(r->rawHeader("Content-Range"), first, last, total)) {
                ranges = total > 0;
                size = total;
            } else if (status == 200) {
                bool ok = false;
                size = r->header(QNetworkRequest::ContentLengthHeader).toLongLong(&ok);
                if (!ok) size = -1;
            }
            QString name = dl::nameFromDisposition(r->rawHeader("Content-Disposition"));
            if (name.isEmpty()) name = dl::nameFromUrl(r->url());
            if (name.isEmpty()) name = dl::nameFromUrl(url);
            m.insert("ok", status == 200 || status == 206);
            if (!(status == 200 || status == 206))
                m.insert("error", status ? statusMessage(status) : (r->error() != QNetworkReply::NoError ? r->errorString() : tr("No answer")));
            m.insert("name", dl::safeName(name));
            m.insert("size", size);
            m.insert("sizeText", dl::size(size));
            m.insert("ranges", ranges && size >= kMinSplit);
            m.insert("connections", ranges && size >= kMinSplit ? int(qMin<qint64>(m_settings->connectionsPerFile(), size / (kMinSplit / 2))) : 1);
            m.insert("small", size >= 0 && size < kMinSplit);
            m.insert("finalUrl", r->url().toString());
            const bool ok = status == 200 || status == 206;
            const QUrl finalUrl = r->url();
            r->abort();
            r->deleteLater();
            emit inspected(m);
            if (ok && m_settings->checksums()) {
                const QString key = base.value("url").toString();
                findChecksum(finalUrl, {dl::safeName(name)}, {}, [this, key](const QString &algo, const QString &hex, const QString &source) {
                    if (hex.isEmpty()) return;
                    emit inspected({{"url", key}, {"checksum", algo + u':' + hex}, {"checksumFound", source}});
                });
            }
        };
        connect(r, &QNetworkReply::metaDataChanged, this, [r, report] {
            const int st = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (st && (st < 300 || st >= 400)) report();
        });
        connect(r, &QNetworkReply::finished, this, report);
    }
}

// ---- Other apps' downloads ------------------------------------------------------------------
//
// An app in a Linux box, or a store app, saves a big file into Downloads
// (the security service's notes, otherapps.cpp). The app does the transfer:
// Downloads only shows it, then checks its checksum the way it checks its
// own (beside the file's address: name.sha256, SHA256SUMS…) and locks it if
// it doesn't match.

Download *Engine::findByFile(const QString &path) const
{
    if (path.isEmpty()) return nullptr;
    for (Download *d : m_list)
        if (d->finalPath == path) return d;
    return nullptr;
}

void Engine::otherApp(const OtherApp &o)
{
    if (o.key.isEmpty() || !o.path.startsWith(u'/')) return;
    Download *d = nullptr;
    // The one being written; else a finished one for the same file (written again)
    for (Download *x : std::as_const(m_list))
        if (x->watched && x->watchKey == o.key && (x->state == Download::Active || x->state == Download::Checking)) d = x;
    if (!d)
        for (Download *x : std::as_const(m_list))
            if (x->watched && x->watchKey == o.key && x->finalPath == o.path) d = x;
    const QFileInfo file(o.path);
    if (o.event == QLatin1String("gone")) {
        // The app stopped it, or it was deleted, before it was done: nothing to show.
        // A finished one stays listed, as Downloads' own do when their file goes.
        if (d && (d->state == Download::Active || d->state == Download::Checking)) {
            m_list.removeOne(d);
            delete d;
            save(true);
            emit changed();
        }
        return;
    }
    if (o.event == QLatin1String("moved")) {
        if (!d) return;
        d->finalPath = o.path;
        d->folder = file.absolutePath();
        d->name = withoutPartial(file.fileName());
        if (d->state == Download::Checking) d->settleAt = nowMs() + 1500;   // once the renames are over
        markDirty(d);
        emit changed();
        return;
    }
    if (o.event != QLatin1String("start") && o.event != QLatin1String("done")) return;
    if (!d) {
        d = new Download;
        d->id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        d->watched = true;
        d->watchKey = o.key;
        d->added = d->started = QDateTime::currentDateTime();
        d->probed = true;
        m_list.append(d);
    }
    d->appName = o.appName.isEmpty() ? tr("An app") : o.appName;
    d->appIcon = o.appIcon;
    d->appHome = o.appHome;
    d->appBadge = o.appBadge;
    d->appHue = o.appHue;
    d->appKind = o.appKind;
    d->via = d->appName;
    d->finalPath = o.path;
    d->folder = file.absolutePath();
    d->name = withoutPartial(file.fileName());
    d->nameFixed = true;
    if (d->url.isEmpty()) d->url = originOf(o.path, "user.xdg.origin.url");
    if (d->page.isEmpty()) d->page = originOf(o.path, "user.xdg.referrer.url").toString();
    d->error.clear();
    if (o.event == QLatin1String("start")) {
        if (d->state != Download::Active) {
            d->state = Download::Active;
            d->size = -1;
            d->pieces = {Piece{0, -1, qMax<qint64>(0, o.size), nullptr, 0, 0}};
            d->sampleDone = d->doneBytes();
        }
    } else {
        // Written: looked at in a moment (browsers rename it when they're done)
        d->state = Download::Checking;
        d->settleAt = nowMs() + 1500;
        d->size = o.size;
        d->pieces = {Piece{0, qMax<qint64>(0, o.size), qMax<qint64>(0, o.size), nullptr, 0, 0}};
        d->sumResult.clear();
        d->sumActual.clear();
        if (d->sumSource != QLatin1String("you")) {
            d->sumExpected.clear();
            d->sumAlgo.clear();
            d->sumSource.clear();
            d->sumLookupDone = false;
        }
    }
    save(true);
    emit changed();
}

// A written file of another app's: its size, where it says it came from, and its checksum
void Engine::checkOther(Download *d)
{
    struct stat st{};
    if (::stat(QFile::encodeName(d->finalPath).constData(), &st) != 0 || !S_ISREG(st.st_mode)) {
        m_list.removeOne(d);   // gone again before it could be looked at
        delete d;
        save(true);
        emit changed();
        return;
    }
    d->size = st.st_size;
    d->pieces = {Piece{0, d->size, d->size, nullptr, 0, 0}};
    d->speed = 0;
    // Browsers mark a file once it has its final name
    if (const QUrl u = originOf(d->finalPath, "user.xdg.origin.url"); u.isValid()) d->url = u;
    if (const QUrl u = originOf(d->finalPath, "user.xdg.referrer.url"); u.isValid()) d->page = u.toString();
    const QString id = d->id;
    auto compare = [this](Download *dd, const QString &hex) {
        if (hex.isEmpty()) {
            markOther(dd, QString());   // couldn't be read back: listed, not checked
            return;
        }
        dd->sumActual = hex;
        markOther(dd, hex == dd->sumExpected ? QStringLiteral("match") : QStringLiteral("mismatch"));
    };
    if (!d->sumExpected.isEmpty()) {
        hashThen(d, compare);
        return;
    }
    if (!m_settings->checksums() || !d->url.isValid()) {
        d->sumLookupDone = true;
        markOther(d, QString());
        return;
    }
    // The checksum files beside the file's own address, and nothing else
    findChecksum(d->url, {d->name}, {}, [this, id, compare](const QString &algo, const QString &hex, const QString &source) {
        Download *dd = find(id);
        if (!dd || dd->state != Download::Checking) return;
        dd->sumLookupDone = true;
        if (hex.isEmpty()) {
            markOther(dd, QString());
            return;
        }
        dd->sumAlgo = algo;
        dd->sumExpected = hex;
        dd->sumSource = source;
        emit changed();
        hashThen(dd, compare);
    });
}

void Engine::hashThen(Download *d, const std::function<void(Download *, const QString &)> &then)
{
    const QString path = d->finalPath, id = d->id;
    const auto algo = d->sumAlgo == QLatin1String("sha512") ? QCryptographicHash::Sha512 : QCryptographicHash::Sha256;
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, id, then] {
        const QString hex = watcher->result();
        watcher->deleteLater();
        if (Download *dd = find(id); dd && dd->state == Download::Checking) then(dd, hex);
    });
    watcher->setFuture(QtConcurrent::run([path, algo]() -> QString {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return {};
        QCryptographicHash hash(algo);
        if (!hash.addData(&f)) return {};
        return QString::fromLatin1(hash.result().toHex());
    }));
}

void Engine::markOther(Download *d, const QString &result)
{
    const QString path = d->finalPath;
    // Where it came from, for Files and the Installer, as Downloads marks its own
    // (its address the app wrote itself, if it did)
    zirah::once::setMark(path, zirah::once::kMarkSavedBy, d->appName);
    zirah::once::markWhen(path);
    setAttr(path, "user.zirah.via", d->appName);
    if (!result.isEmpty()) setAttr(path, "user.zirah.checksum", d->sumAlgo + u' ' + result);
    bool locked = false;
    if (result == QLatin1String("mismatch")) {
        // Not the file the site described: locked until the person decides
        // (only a file of the person's own; a box app writes as the person)
        struct stat st{};
        locked = ::stat(QFile::encodeName(path).constData(), &st) == 0 && st.st_uid == ::getuid()
                 && ::chmod(QFile::encodeName(path).constData(), 0) == 0;
        if (!locked) d->error = tr("It couldn’t be locked: it isn’t yours.");
    }
    d->sumResult = result;
    d->finished = QDateTime::currentDateTime();
    d->state = result == QLatin1String("mismatch") ? Download::Mismatch : Download::Done;
    save(true);
    emit changed();
    if (d->state == Download::Mismatch) emit mismatch(d->id);
    else emit finishedOne(d->id);
}

// ---- Asked for by the person ----------------------------------------------------------------

void Engine::pause(const QString &id)
{
    Download *d = find(id);
    if (!d || !d->hasWork() || d->watched) return;
    suspend(d);
    d->state = Download::Paused;
    save(true);
    emit changed();
    schedule();
}

void Engine::resume(const QString &id)
{
    Download *d = find(id);
    if (!d || d->watched || (d->state != Download::Paused && d->state != Download::Failed)) return;
    d->state = Download::Queued;
    d->failures = 0;
    d->error.clear();
    for (Piece &p : d->pieces) p.retryAt = 0;
    save(true);
    emit changed();
    schedule();
}

void Engine::pauseAll()
{
    for (Download *d : std::as_const(m_list))
        if (d->hasWork() && !d->watched) {
            suspend(d);
            d->state = Download::Paused;
        }
    save(true);
    emit changed();
}

void Engine::resumeAll()
{
    for (Download *d : std::as_const(m_list))
        if (d->state == Download::Paused) d->state = Download::Queued;
    save(true);
    emit changed();
    schedule();
}

void Engine::startNow(const QString &id)
{
    Download *d = find(id);
    if (!d || d->watched) return;
    d->startNow = true;
    if (d->state == Download::Paused) d->state = Download::Queued;
    // It goes ahead of the others waiting for a turn
    m_list.removeOne(d);
    int at = 0;
    while (at < m_list.size() && m_list.at(at)->state == Download::Active) ++at;
    m_list.insert(at, d);
    save(true);
    emit changed();
    schedule();
}

void Engine::downloadAnyway()
{
    m_anyway = true;
    schedule();
}

void Engine::retry(const QString &id)
{
    Download *d = find(id);
    if (!d || d->watched) return;   // another app's: downloaded again in that app
    if (d->state == Download::Mismatch && !d->finalPath.isEmpty()) {
        const QByteArray f = QFile::encodeName(d->finalPath);
        ::chmod(f.constData(), 0600);
        QFile::remove(d->finalPath);
        d->finalPath.clear();
    }
    if (d->state != Download::Failed && d->state != Download::Mismatch) return;
    d->pieces.clear();
    d->probed = false;
    d->ranges = false;
    d->sumResult.clear();
    d->failures = 0;
    d->error.clear();
    d->state = Download::Queued;
    d->finished = {};
    save(true);
    emit changed();
    schedule();
}

void Engine::remove(const QString &id, bool deleteFile)
{
    Download *d = find(id);
    if (!d) return;
    suspend(d);
    closePart(d);
    if (d->state != Download::Done && d->state != Download::Mismatch && !d->watched) QFile::remove(d->partPath());
    if (deleteFile && !d->finalPath.isEmpty()) {
        ::chmod(QFile::encodeName(d->finalPath).constData(), 0600);
        QFile::remove(d->finalPath);
    }
    m_list.removeOne(d);
    delete d;
    save(true);
    emit changed();
    schedule();
}

void Engine::keepAnyway(const QString &id)
{
    Download *d = find(id);
    if (!d || d->state != Download::Mismatch || d->finalPath.isEmpty()) return;
    ::chmod(QFile::encodeName(d->finalPath).constData(), 0666 & ~kUmask);
    setAttr(d->finalPath, "user.zirah.checksum", d->sumAlgo + QStringLiteral(" kept"));
    d->sumResult = QStringLiteral("kept");
    d->state = Download::Done;
    save(true);
    emit changed();
}

void Engine::setChecksum(const QString &id, const QString &text)
{
    Download *d = find(id);
    if (!d) return;
    QString algo;
    const QString hex = dl::normalizeChecksum(text, &algo);
    if (hex.isEmpty()) return;
    d->sumAlgo = algo;
    d->sumExpected = hex;
    d->sumSource = QStringLiteral("you");
    d->sumLookupDone = true;
    markDirty(d);
    emit changed();
    // Already here: check it now
    if (d->state == Download::Done && !d->finalPath.isEmpty()) {
        const QString path = d->finalPath;
        const auto method = algo == QLatin1String("sha512") ? QCryptographicHash::Sha512 : QCryptographicHash::Sha256;
        auto *watcher = new QFutureWatcher<QString>(this);
        connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, id] {
            const QString got = watcher->result();
            watcher->deleteLater();
            Download *dd = find(id);
            if (!dd || got.isEmpty()) return;
            const bool ok = got == dd->sumExpected;
            dd->sumActual = got;
            dd->sumResult = ok ? QStringLiteral("match") : QStringLiteral("mismatch");
            setAttr(dd->finalPath, "user.zirah.checksum", dd->sumAlgo + u' ' + dd->sumResult);
            if (!ok) {
                ::chmod(QFile::encodeName(dd->finalPath).constData(), 0);
                dd->state = Download::Mismatch;
                emit mismatch(dd->id);
            }
            save(true);
            emit changed();
        });
        watcher->setFuture(QtConcurrent::run([path, method]() -> QString {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) return {};
            QCryptographicHash hash(method);
            if (!hash.addData(&f)) return {};
            return QString::fromLatin1(hash.result().toHex());
        }));
    }
}

void Engine::clearFinished()
{
    for (int i = int(m_list.size()) - 1; i >= 0; --i) {
        Download *d = m_list.at(i);
        if (d->state != Download::Done) continue;
        m_list.removeAt(i);
        delete d;
    }
    save(true);
    emit changed();
}

// ---- Totals and details ---------------------------------------------------------------------

int Engine::activeCount() const
{
    int n = 0;
    for (const Download *d : m_list)
        if (d->state == Download::Active && waitReason(d).isEmpty()) ++n;
    return n;
}

int Engine::waitingCount() const
{
    int n = 0;
    for (const Download *d : m_list)
        if (d->state == Download::Paused || (d->hasWork() && !waitReason(d).isEmpty())) ++n;
    return n;
}

qint64 Engine::bytesLeft() const
{
    qint64 n = 0;
    for (const Download *d : m_list)
        if ((d->hasWork() || d->state == Download::Paused) && d->size > 0 && !d->watched) n += qMax<qint64>(0, d->size - d->doneBytes());
    return n;
}

double Engine::overallFraction() const
{
    qint64 done = 0, size = 0;
    for (const Download *d : m_list)
        if (d->hasWork() && d->size > 0) {
            done += d->doneBytes();
            size += d->size;
        }
    return size > 0 ? double(done) / double(size) : 0;
}

bool Engine::anyWork() const
{
    for (const Download *d : m_list)
        if (d->hasWork() || d->state == Download::Checking) return true;
    return false;
}

QVariantList Engine::lanes(const QString &id) const
{
    QVariantList out;
    const Download *d = find(id);
    if (!d) return out;
    for (const Piece &p : d->pieces) {
        if (!p.worker) continue;
        const qint64 span = p.end >= 0 ? p.end - p.start : -1;
        out << QVariantMap{{"fraction", span > 0 ? double(p.done) / double(span) : 0.0},
                           {"speed", dl::speed(p.worker->speed)},
                           {"left", dl::size(p.left())}};
    }
    return out;
}

QList<double> Engine::regions(const Download *d, int n) const
{
    QList<double> out(n, 0.0);
    if (d->size <= 0) {
        if (d->state == Download::Done || d->state == Download::Mismatch) out.fill(1.0);
        return out;
    }
    const double part = double(d->size) / n;
    for (int k = 0; k < n; ++k) {
        const qint64 a = qint64(k * part), b = qint64((k + 1) * part);
        qint64 have = 0;
        for (const Piece &p : d->pieces) {
            const qint64 s = qMax(a, p.start), e = qMin(b, p.pos());
            if (e > s) have += e - s;
        }
        out[k] = b > a ? qMin(1.0, double(have) / double(b - a)) : 0;
    }
    return out;
}

// ---- Clock and saving -----------------------------------------------------------------------

void Engine::tick()
{
    // Other apps' downloads: how far they've got, and a written one's check
    const qint64 now = nowMs();
    QStringList settled;
    for (Download *d : std::as_const(m_list)) {
        if (!d->watched) continue;
        if (d->state == Download::Active) {
            struct stat st{};
            if (::stat(QFile::encodeName(d->finalPath).constData(), &st) == 0 && !d->pieces.isEmpty()) d->pieces.first().done = st.st_size;
        } else if (d->state == Download::Checking && d->settleAt && now >= d->settleAt) {
            d->settleAt = 0;
            settled << d->id;
        }
    }
    for (const QString &id : std::as_const(settled))   // after the loop: one may leave the list
        if (Download *d = find(id)) checkOther(d);
    bool moving = false;
    double total = 0;
    for (Download *d : std::as_const(m_list)) {
        if (d->state != Download::Active) {
            d->speed = 0;
            continue;
        }
        const qint64 done = d->doneBytes();
        const double delta = double(qMax<qint64>(0, done - d->sampleDone));
        d->sampleDone = done;
        d->speed = d->speed > 0 ? d->speed * 0.5 + delta * 0.5 : delta;
        total += d->speed;
        moving = true;
    }
    for (auto it = m_owner.constBegin(); it != m_owner.constEnd(); ++it) {
        Worker *w = it.key();
        w->speed = w->speed > 0 ? w->speed * 0.5 + w->counted * 0.5 : double(w->counted);
        w->counted = 0;
    }
    m_totalSpeed = total;
    save(false);
    if (moving) emit ticked();
    // Retries, and the set hours opening
    static int n = 0;
    if (++n % 5 == 0) schedule();
}

void Engine::markDirty(Download *d) { d->dirty = true; }

void Engine::save(bool force)
{
    static qint64 last = 0;
    static bool inFlight = false, again = false;
    const qint64 now = nowMs();
    bool dirty = force;
    for (const Download *d : std::as_const(m_list)) dirty = dirty || d->dirty;
    if (!dirty) return;
    if (!force && now - last < kSaveMs) return;
    if (inFlight) {
        again = true;
        return;
    }
    last = now;
    // The pieces' progress as it is now; then the data itself is flushed, then
    // the progress saved, so what's saved is always on disk already.
    const QByteArray json = store::serialize(m_list);
    QList<int> fds;
    for (Download *d : std::as_const(m_list)) {
        d->dirty = false;
        if (d->fd >= 0) {
            const int dup = ::fcntl(d->fd, F_DUPFD_CLOEXEC, 0);
            if (dup >= 0) fds << dup;
        }
    }
    inFlight = true;
    auto *watcher = new QFutureWatcher<void>(this);
    connect(watcher, &QFutureWatcher<void>::finished, this, [this, watcher] {
        watcher->deleteLater();
        inFlight = false;
        if (again) {
            again = false;
            save(true);
        }
    });
    watcher->setFuture(QtConcurrent::run([fds, json] {
        for (int fd : fds) {
            ::fdatasync(fd);
            ::close(fd);
        }
        store::write(json);
    }));
}
