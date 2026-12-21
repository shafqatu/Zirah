#include "net.h"

#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

namespace zirah::sites
{
Fetched fetch(const QUrl &url, qint64 maxBytes, int timeoutMs, const std::function<void(qint64, qint64)> &progress, FetchFor what)
{
    Fetched out;
    if (url.scheme() != QLatin1String("https")) {
        out.error = QStringLiteral("not https: ") + url.toString();
        return out;
    }
    static QNetworkAccessManager nam;
    QNetworkRequest req(url);
    // The name Firefox ESR on Linux gives, so sites answer as they do for the app itself
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (X11; Linux x86_64; rv:153.0) Gecko/20100101 Firefox/153.0"));
    // The language is Firefox's own default, not the person's: nothing about them
    req.setRawHeader("Accept-Language", "en-US,en;q=0.5");
    if (what == FetchFor::Page) {
        req.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
        req.setRawHeader("Upgrade-Insecure-Requests", "1");
        req.setRawHeader("Sec-Fetch-Dest", "document");
        req.setRawHeader("Sec-Fetch-Mode", "navigate");
        req.setRawHeader("Sec-Fetch-Site", "none");
        req.setRawHeader("Sec-Fetch-User", "?1");
    } else {
        req.setRawHeader("Accept", "*/*");
    }
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setMaximumRedirectsAllowed(8);
    req.setTransferTimeout(timeoutMs);
    QNetworkReply *reply = nam.get(req);
    QEventLoop loop;
    bool tooBig = false, enough = false;
    // Read as it comes (what has arrived is gone once the reply is aborted)
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [&] {
        if (enough || tooBig) return;
        out.body += reply->readAll();
        if (out.body.size() <= maxBytes) return;
        if (what == FetchFor::Page) {
            out.body.truncate(maxBytes);
            enough = true;
        } else {
            tooBig = true;
        }
        reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [&](qint64 done, qint64 total) {
        if (enough || tooBig) return;
        if (what == FetchFor::File && total > maxBytes) {
            tooBig = true;
            reply->abort();
            return;
        }
        if (progress) progress(done, total);
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(timeoutMs + 1000, &loop, [reply] { reply->abort(); });
    loop.exec();
    out.finalUrl = reply->url();
    out.contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString();
    if (!enough && !tooBig && reply->isOpen()) out.body += reply->readAll();
    if (tooBig) out.error = QStringLiteral("larger than expected");
    else if (!enough && reply->error() != QNetworkReply::NoError) out.error = reply->errorString();
    else if (out.finalUrl.scheme() != QLatin1String("https")) out.error = QStringLiteral("sent to a plain http address");
    if (!out.error.isEmpty()) out.body.clear();
    reply->deleteLater();
    return out;
}
}
