// zirah-workflow-web: the only part of Zirah Workflows that goes online (0.9.7,
// "Send to a web address"). The runner has no network; for a Send to a web
// address box it hands this helper one request as JSON on its input:
//   {"flow": ID, "method": "POST", "url": "https://…", "body": "…", "file": PATH?}
// and reads one answer as JSON on its output:
//   {"ok": true, "status": 200, "text": "…"}   or {"ok": false, "code", "why", "status"?}
//
// It sends only for an allowed workflow, only over https, and only to an
// address that workflow named when the person allowed it (core/trust.h,
// web.json beside allowed.json: outside the file, so a detail filled into an
// address, or a shared file, can't send anywhere else). It follows a redirect
// only to the same address, waits a minute at most, takes back at most 1 MB
// of text, and keeps nothing. Its AppArmor profile (zirah.workflow-web) gives
// it the network and lets it read your files, nothing more.
#include "flow.h"
#include "trust.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>
#include <cstdio>

namespace
{
QString tr(const char *s) { return QCoreApplication::translate("workflows", s); }

int answer(const QJsonObject &o)
{
    std::fputs(QJsonDocument(o).toJson(QJsonDocument::Compact).append('\n').constData(), stdout);
    std::fflush(stdout);
    return 0;
}

int no(const QString &code, const QString &why, int status = 0)
{
    QJsonObject o{{"ok", false}, {"code", code}, {"why", why}};
    if (status) o.insert(QStringLiteral("status"), status);
    return answer(o);
}

QString hostOf(const QUrl &u) { return u.host().toLower() + (u.port() > 0 && u.port() != 443 ? QStringLiteral(":%1").arg(u.port()) : QString()); }

bool textLike(const QString &type)
{
    const QString t = type.section(u';', 0, 0).trimmed().toLower();
    return t.startsWith(QLatin1String("text/")) || t.endsWith(QLatin1String("json")) || t.endsWith(QLatin1String("xml"))
           || t == QLatin1String("application/x-www-form-urlencoded") || t.isEmpty();
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-workflow-web"));

    // The request on one line; after it, the bytes of a file to send (the
    // runner reads it: this helper can't read your files)
    QFile in;
    if (!in.open(stdin, QIODevice::ReadOnly)) return no(QStringLiteral("failed"), tr("Nothing was asked"));
    const qint64 mostAsked = 8 * 1024 * 1024, mostFile = 20 * 1024 * 1024;
    const QByteArray all = in.read(mostAsked + 1 + mostFile + 1);
    const qsizetype line = all.indexOf('\n');
    const QByteArray asked = line < 0 ? all : all.left(line);
    if (asked.size() > mostAsked) return no(QStringLiteral("refused"), tr("That’s more than 8 MB to send"));
    const QByteArray fileBytes = line < 0 ? QByteArray() : all.mid(line + 1);
    const QJsonObject a = QJsonDocument::fromJson(asked).object();

    const QString flow = a.value(QLatin1String("flow")).toString();
    if (!wf::validId(flow) || !wf::isAllowed(flow)) return no(QStringLiteral("refused"), tr("This workflow isn’t allowed to run"));
    const QUrl url(a.value(QLatin1String("url")).toString(), QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != QLatin1String("https") || url.host().isEmpty() || !url.userInfo().isEmpty())
        return no(QStringLiteral("refused"), tr("“%1” isn’t an https:// address").arg(url.toDisplayString().left(200)));
    const QStringList allowed = wf::allowedWebHosts(flow);
    if (!allowed.contains(hostOf(url)))
        return no(QStringLiteral("refused"), tr("%1 isn’t an address this workflow was allowed to send to").arg(hostOf(url)));
    const QString method = a.value(QLatin1String("method")).toString().toUpper();
    static const QStringList methods{"GET", "POST", "PUT", "PATCH", "DELETE"};
    if (!methods.contains(method)) return no(QStringLiteral("refused"), tr("Zirah doesn’t send “%1”").arg(method.left(20)));

    // What goes: a file as it is, or the text
    QByteArray body;
    QString type;
    const QString file = a.value(QLatin1String("file")).toString();
    if (method != QLatin1String("GET") && method != QLatin1String("DELETE")) {
        if (!file.isEmpty()) {
            if (fileBytes.size() > mostFile) return no(QStringLiteral("refused"), tr("%1 is more than 20 MB").arg(QFileInfo(file).fileName()));
            body = fileBytes;
            type = QMimeDatabase().mimeTypeForFileNameAndData(QFileInfo(file).fileName(), body).name();
        } else {
            body = a.value(QLatin1String("body")).toString().toUtf8();
            QJsonParseError e{};
            QJsonDocument::fromJson(body, &e);
            type = !body.isEmpty() && e.error == QJsonParseError::NoError ? QStringLiteral("application/json") : QStringLiteral("text/plain; charset=utf-8");
        }
    }

    QNetworkAccessManager net;
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Zirah-Workflows"));
    if (!type.isEmpty()) req.setHeader(QNetworkRequest::ContentTypeHeader, type);
    req.setTransferTimeout(60 * 1000);
    // A redirect only to the same address, over https
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    req.setMaximumRedirectsAllowed(3);
    QNetworkReply *r = net.sendCustomRequest(req, method.toLatin1(), body);
    QString refused;
    QObject::connect(r, &QNetworkReply::redirected, r, [&](const QUrl &to) {
        if (to.scheme() == QLatin1String("https") && hostOf(to) == hostOf(url)) { emit r->redirectAllowed(); return; }
        refused = tr("%1 sent it on to %2, which isn’t allowed").arg(hostOf(url), hostOf(to));
        r->abort();
    });
    // At most 1 MB back
    QByteArray got;
    bool tooMuch = false;
    QObject::connect(r, &QNetworkReply::readyRead, r, [&] {
        got += r->read(1024 * 1024 + 1 - got.size());
        if (got.size() > 1024 * 1024) { tooMuch = true; r->abort(); }
    });
    // A minute in all (the transfer timeout above only counts silence: a server
    // sending a byte now and then would hold it far longer)
    bool late = false;
    QTimer::singleShot(60 * 1000, r, [&] { late = true; r->abort(); });
    QEventLoop loop;
    QObject::connect(r, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    if (late) return no(QStringLiteral("failed"), tr("%1 didn’t answer within a minute").arg(hostOf(url)));

    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (!refused.isEmpty()) return no(QStringLiteral("refused"), refused, status);
    if (!tooMuch && r->error() != QNetworkReply::NoError && status == 0) {
        const QString why = r->error() == QNetworkReply::OperationCanceledError || r->error() == QNetworkReply::TimeoutError
                                ? tr("%1 didn’t answer within a minute").arg(hostOf(url))
                                : tr("%1 couldn’t be reached: %2").arg(hostOf(url), r->errorString());
        return no(QStringLiteral("failed"), why);
    }
    got.truncate(1024 * 1024);
    const QString text = textLike(r->header(QNetworkRequest::ContentTypeHeader).toString()) ? QString::fromUtf8(got) : QString();
    if (status < 200 || status > 299) {
        const QString reason = r->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
        QJsonObject o{{"ok", false}, {"code", "failed"}, {"status", status}, {"text", text.left(4000)},
                      {"why", tr("%1 answered %2").arg(hostOf(url), QString::number(status) + (reason.isEmpty() ? QString() : u' ' + reason))}};
        return answer(o);
    }
    return answer(QJsonObject{{"ok", true}, {"status", status}, {"text", text}});
}
