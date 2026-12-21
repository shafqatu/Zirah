#include "worker.h"

#include <QDateTime>
#include <QNetworkAccessManager>
#include <QNetworkRequest>

static const QByteArray kUserAgent = "Zirah-Downloads/1.0";
static constexpr int kMaxHops = 10;
static constexpr qint64 kReadBuffer = 512 * 1024;   // Qt stops reading the socket past this

Worker::Worker(QObject *parent) : QObject(parent), m_nam(new QNetworkAccessManager(this))
{
    m_nam->setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
    m_nam->setCookieJar(nullptr);
}

Worker::~Worker() { drop(); }

void Worker::get(const QUrl &url, qint64 from, qint64 to, const QByteArray &ifRange, const Context &ctx, bool withRange)
{
    drop();
    m_url = url;
    m_from = from;
    m_to = to;
    m_ifRange = ifRange;
    m_ctx = ctx;
    m_withRange = withRange;
    m_hops = 0;
    m_status = 0;
    counted = 0;
    speed = 0;
    throttled = false;
    send();
}

void Worker::send()
{
    QNetworkRequest req(m_url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    req.setTransferTimeout(30000);
    req.setRawHeader("User-Agent", m_ctx.userAgent.isEmpty() ? kUserAgent : m_ctx.userAgent);
    // The bytes exactly as stored: no compression, which would shift every offset
    req.setRawHeader("Accept-Encoding", "identity");
    if (!m_ctx.referrer.isEmpty()) req.setRawHeader("Referer", m_ctx.referrer);
    const QByteArray cookies = cookieHeaderFor(m_ctx.cookies, m_url);
    if (!cookies.isEmpty()) req.setRawHeader("Cookie", cookies);
    if (m_withRange) {
        req.setRawHeader("Range", "bytes=" + QByteArray::number(m_from) + '-' + (m_to >= 0 ? QByteArray::number(m_to) : QByteArray()));
        if (!m_ifRange.isEmpty()) req.setRawHeader("If-Range", m_ifRange);
    }
    m_redirecting = false;
    m_headersSent = false;
    m_finishPending = false;
    m_error = QNetworkReply::NoError;
    m_message.clear();
    m_reply = m_nam->get(req);
    m_reply->setReadBufferSize(kReadBuffer);
    connect(m_reply, &QNetworkReply::metaDataChanged, this, &Worker::onMetaData);
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        if (!m_redirecting && m_headersSent) emit readable();
    });
    connect(m_reply, &QNetworkReply::finished, this, &Worker::onFinished);
}

void Worker::onMetaData()
{
    if (!m_reply || m_headersSent) return;
    m_status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (m_status >= 300 && m_status < 400 && m_status != 304) {
        m_redirecting = true;
        return;
    }
    m_headersSent = true;
    emit headersReady();
    // The engine may have stopped this connection while looking at the headers
    if (m_reply && m_reply->bytesAvailable() > 0) emit readable();
}

void Worker::onFinished()
{
    QNetworkReply *reply = m_reply;
    if (!reply) return;
    if (m_redirecting) {
        const QByteArray location = reply->rawHeader("Location");
        const QUrl next = m_url.resolved(QUrl::fromEncoded(location));
        reply->deleteLater();
        m_reply = nullptr;
        if (location.isEmpty() || !next.isValid() || ++m_hops > kMaxHops) {
            emit finished(QNetworkReply::TooManyRedirectsError, tr("The site kept sending the download somewhere else."));
            return;
        }
        if (next.scheme() != QLatin1String("https") && next.scheme() != QLatin1String("http")) {
            emit finished(QNetworkReply::InsecureRedirectError, tr("The site sent the download to an address Downloads doesn't fetch."));
            return;
        }
        if (m_url.scheme() == QLatin1String("https") && next.scheme() == QLatin1String("http")) {
            emit finished(QNetworkReply::InsecureRedirectError, tr("The site sent the download to an unencrypted address, so it was stopped."));
            return;
        }
        m_url = next;
        send();
        return;
    }
    // Headers never came: the connection failed before an answer
    if (!m_headersSent) m_status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    m_error = reply->error();
    m_message = reply->errorString();
    // Whatever is still unread stays readable until the engine has taken it
    if (reply->bytesAvailable() > 0 && m_error == QNetworkReply::NoError && m_headersSent) {
        m_finishPending = true;
        emit readable();
        if (m_reply != reply) return;   // the engine stopped it while reading
        if (reply->bytesAvailable() > 0) return;   // held back by the speed limit: read() completes it
    }
    complete();
}

void Worker::complete()
{
    QNetworkReply *reply = m_reply;
    if (!reply) return;
    m_finishPending = false;
    m_reply = nullptr;
    reply->disconnect(this);
    reply->deleteLater();
    emit finished(m_error, m_message);
}

void Worker::abort()
{
    drop();
    piece = -1;
    throttled = false;
}

void Worker::drop()
{
    if (!m_reply) return;
    QNetworkReply *r = m_reply;
    m_reply = nullptr;
    r->disconnect(this);
    r->abort();
    r->deleteLater();
}

QByteArray Worker::header(const QByteArray &name) const
{
    return m_reply ? m_reply->rawHeader(name) : QByteArray();
}

qint64 Worker::contentLength() const
{
    if (!m_reply) return -1;
    bool ok = false;
    const qint64 n = m_reply->header(QNetworkRequest::ContentLengthHeader).toLongLong(&ok);
    return ok ? n : -1;
}

qint64 Worker::available() const { return m_reply ? m_reply->bytesAvailable() : 0; }

QByteArray Worker::read(qint64 max)
{
    if (!m_reply) return {};
    const QByteArray data = m_reply->read(max);
    if (m_finishPending && m_reply->bytesAvailable() == 0) {
        QNetworkReply *r = m_reply;
        QMetaObject::invokeMethod(this, [this, r] { if (m_reply == r && m_finishPending) complete(); }, Qt::QueuedConnection);
    }
    return data;
}

QByteArray cookieHeaderFor(const QList<QNetworkCookie> &cookies, const QUrl &url)
{
    const QString host = url.host().toLower();
    const QString path = url.path().isEmpty() ? QStringLiteral("/") : url.path();
    const bool secure = url.scheme() == QLatin1String("https");
    const QDateTime now = QDateTime::currentDateTimeUtc();
    QList<QByteArray> parts;
    for (const QNetworkCookie &c : cookies) {
        if (c.isSecure() && !secure) continue;
        if (!c.isSessionCookie() && c.expirationDate().toUTC() < now) continue;
        QString domain = c.domain().toLower();
        if (domain.isEmpty()) continue;
        const bool hostOnly = !domain.startsWith(u'.');
        if (!hostOnly) domain = domain.mid(1);
        const bool matches = host == domain || (!hostOnly && host.endsWith(u'.' + domain));
        if (!matches) continue;
        const QString cpath = c.path().isEmpty() ? QStringLiteral("/") : c.path();
        if (!(path == cpath || (path.startsWith(cpath) && (cpath.endsWith(u'/') || path.at(cpath.size()) == u'/')))) continue;
        parts << c.name() + '=' + c.value();
    }
    return parts.join("; ");
}
