// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-problems-send: the only part of Zirah's problem reports that goes
// online. It takes one request as JSON on its standard input, talks to the
// receiver named in /usr/share/zirah/problems/receiver, answers as JSON on its
// standard output, then ends.
//
//   {"op":"send","body":{…}}                 → {"ok":true,"number":"R-7K3F2","key":"…"}
//   {"op":"status","numbers":["R-7K3F2"]}    → {"ok":true,"statuses":{"R-7K3F2":{"state":"read","fixedIn":null}}}
//   {"op":"delete","number":"R-7K3F2","key":"…"}  → {"ok":true}
//   any of them                               → {"ok":false,"error":"offline"|"busy"|"refused"|"failed"|"off","status":N,"detail":"…"}
//
// What goes: the request's body as it is, which the person saw (or agreed to
// once, for those that go by themselves); "Zirah-Problems/<version>" as the
// User-Agent, the same on every computer; no cookies. At most 64 KB goes and
// 64 KB is read.
//
// Behind zirah-seal's "problems-send" walls (src/seal: no session bus, no
// screen, the network) and AppArmor's zirah.problems-send (no files of yours
// at all). The firewall names it "Problem reports" and lets it reach
// reports.zirah.org only (045/065-zirah-problems-*.json).
#include "seal.h"
#include "store.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>

#include <cstdio>

namespace
{
void answer(const QJsonObject &o)
{
    const QByteArray out = QJsonDocument(o).toJson(QJsonDocument::Compact);
    std::fwrite(out.constData(), 1, size_t(out.size()), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}
QJsonObject failed(const QString &error, int status = 0, const QString &detail = {})
{
    QJsonObject o{{"ok", false}, {"error", error}};
    if (status) o["status"] = status;
    if (!detail.isEmpty()) o["detail"] = detail.left(300);
    return o;
}
QByteArray userAgent()
{
    QString version = QStringLiteral("0");
    QFile f(QStringLiteral("/usr/lib/os-release"));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &line : f.readAll().split('\n'))
            if (line.startsWith("VERSION_ID=")) version = QString::fromUtf8(line.mid(11)).remove(u'"').trimmed();
    return QStringLiteral("Zirah-Problems/%1").arg(version).toUtf8();
}
}   // namespace

int main(int argc, char *argv[])
{
    zirah::seal("problems-send", argc, argv);
    QCoreApplication app(argc, argv);

    QFile in;
    if (!in.open(stdin, QIODevice::ReadOnly)) return 2;
    const QJsonObject req = QJsonDocument::fromJson(in.read(problems::kMaxBody + 4096)).object();
    const QString op = req.value(QLatin1String("op")).toString();
    const QString base = problems::receiver();
    if (base.isEmpty()) { answer(failed(QStringLiteral("off"))); return 0; }
    static const QRegularExpression number(QStringLiteral("^R-[0-9A-HJKMNP-TV-Z]{5}$"));

    QNetworkAccessManager nam;
    nam.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
    nam.setStrictTransportSecurityEnabled(true);
    auto request = [&](const QString &path) {
        QNetworkRequest r(QUrl(base + path));
        r.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
        r.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json"));
        r.setRawHeader("Accept", "application/json");
        r.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
        r.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
        r.setTransferTimeout(25000);
        return r;
    };

    QNetworkReply *reply = nullptr;
    if (op == QLatin1String("send")) {
        const QByteArray body = QJsonDocument(req.value(QLatin1String("body")).toObject()).toJson(QJsonDocument::Compact);
        if (body.size() > problems::kMaxBody) { answer(failed(QStringLiteral("refused"), 413, QStringLiteral("too big"))); return 0; }
        reply = nam.post(request(QStringLiteral("/v1/reports")), body);
    } else if (op == QLatin1String("status")) {
        QJsonArray numbers;
        for (const QJsonValue &v : req.value(QLatin1String("numbers")).toArray())
            if (number.match(v.toString()).hasMatch() && numbers.size() < 50) numbers.append(v);
        reply = nam.post(request(QStringLiteral("/v1/status")), QJsonDocument(QJsonObject{{"numbers", numbers}}).toJson(QJsonDocument::Compact));
    } else if (op == QLatin1String("delete")) {
        const QString n = req.value(QLatin1String("number")).toString(), key = req.value(QLatin1String("key")).toString();
        if (!number.match(n).hasMatch() || key.isEmpty() || key.size() > 100) { answer(failed(QStringLiteral("refused"))); return 0; }
        QNetworkRequest r = request(QStringLiteral("/v1/reports/") + n);
        r.setRawHeader("Authorization", "Key " + key.toLatin1());
        reply = nam.deleteResource(r);
    } else {
        std::fprintf(stderr, "usage: echo '{\"op\":\"send\",\"body\":{…}}' | zirah-problems-send\n");
        return 2;
    }

    QByteArray got;
    bool tooBig = false;
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [&] {
        got += reply->readAll();
        if (got.size() > problems::kMaxBody) { tooBig = true; reply->abort(); }
    });
    QObject::connect(reply, &QNetworkReply::finished, &app, [&] {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        got += reply->readAll();
        const QJsonObject o = QJsonDocument::fromJson(got).object();
        if (tooBig) answer(failed(QStringLiteral("failed"), status, QStringLiteral("answer too big")));
        else if (status == 0) answer(failed(QStringLiteral("offline"), 0, reply->errorString()));
        else if (status == 429 || status >= 500) answer(failed(QStringLiteral("busy"), status));
        else if (status >= 400) answer(failed(QStringLiteral("refused"), status, o.value(QLatin1String("error")).toString()));
        else if (op == QLatin1String("send")) {
            const QString n = o.value(QLatin1String("number")).toString(), key = o.value(QLatin1String("key")).toString();
            if (number.match(n).hasMatch() && !key.isEmpty() && key.size() <= 100) answer(QJsonObject{{"ok", true}, {"number", n}, {"key", key}});
            else answer(failed(QStringLiteral("failed"), status, QStringLiteral("no number in the answer")));
        } else if (op == QLatin1String("status")) {
            answer(QJsonObject{{"ok", true}, {"statuses", o.value(QLatin1String("statuses")).toObject()}});
        } else {
            answer(QJsonObject{{"ok", true}});
        }
        app.quit();
    });
    return app.exec();
}
