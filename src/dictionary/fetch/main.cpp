// zirah-dictionary-fetch: the only part of Zirah Dictionary that goes online.
// It asks Wiktionary (en.wiktionary.org's definition service) about one word
// and prints its English meanings as JSON on standard output, then ends. The
// app starts it for a word that isn't in the dictionaries on this computer
// (Settings › "Look online for words not found here", on unless switched
// off), or when someone presses "Look on Wiktionary".
//
//   zirah-dictionary-fetch WORD
//   → {"word", "url", "entries": [{"pos", "definitions": [{"text", "examples": []}]}]}
//     or {"word", "error": "notfound" | "offline" | "failed", "detail"}
//
// What is sent: the word, in the address; "Zirah-Dictionary/<version>" as the
// User-Agent, the same on every computer; no cookies, nothing else. The
// answer is HTML inside JSON; only its text is kept (no markup, no links, no
// styles) and at most 2 MB is read.
//
// Behind zirah-seal's "dictionary" walls (src/seal: no session bus, no
// screen, the network) and AppArmor's zirah.dictionary-fetch (no files of
// yours at all). The firewall names it "Dictionary" and lets it reach
// en.wiktionary.org only (040/060-zirah-dictionary-*.json).
//
// Tests: ZIRAH_DICTIONARY_SERVER=http://127.0.0.1:PORT sends the request to a
// pretend server instead, only from a build folder.
#include "seal.h"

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
#include <cstring>
#include <unistd.h>

namespace
{
void answer(const QJsonObject &o)
{
    const QByteArray out = QJsonDocument(o).toJson(QJsonDocument::Compact);
    std::fwrite(out.constData(), 1, size_t(out.size()), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

QByteArray userAgent()
{
    QString version = QStringLiteral("0");
    QFile f(QStringLiteral("/usr/lib/os-release"));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &line : f.readAll().split('\n'))
            if (line.startsWith("VERSION_ID=")) version = QString::fromUtf8(line.mid(11)).remove(u'"').trimmed();
    return QStringLiteral("Zirah-Dictionary/%1").arg(version).toUtf8();
}

// Wiktionary's HTML → plain text
QString text(QString html)
{
    static const QRegularExpression blocks(QStringLiteral("<(style|script)[^>]*>.*?</\\1>"), QRegularExpression::DotMatchesEverythingOption | QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression tag(QStringLiteral("<[^>]*>"));
    static const QRegularExpression num(QStringLiteral("&#(x?)([0-9a-fA-F]+);"));
    html.remove(blocks);
    html.remove(tag);
    QString out;
    qsizetype at = 0;
    for (auto it = num.globalMatch(html); it.hasNext();) {
        const auto m = it.next();
        out += html.mid(at, m.capturedStart() - at);
        bool ok = false;
        const uint code = m.captured(2).toUInt(&ok, m.captured(1).isEmpty() ? 10 : 16);
        if (ok && code > 31 && code < 0x110000) out += QString::fromUcs4(reinterpret_cast<const char32_t *>(&code), 1);
        at = m.capturedEnd();
    }
    out += html.mid(at);
    out.replace(QStringLiteral("&nbsp;"), QStringLiteral(" ")).replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    out.replace(QStringLiteral("&lt;"), QStringLiteral("<")).replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    out.replace(QStringLiteral("&#39;"), QStringLiteral("'")).replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return out.simplified();
}
}   // namespace

int main(int argc, char *argv[])
{
    zirah::seal("dictionary", argc, argv);
    QCoreApplication app(argc, argv);
    QString word = app.arguments().mid(1).join(u' ').simplified().left(80);
    word.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1f/?#%\\\\]")));
    if (word.isEmpty()) {
        std::fprintf(stderr, "usage: zirah-dictionary-fetch WORD\n");
        return 2;
    }

    QString base = QStringLiteral("https://en.wiktionary.org");
    const QString test = qEnvironmentVariable("ZIRAH_DICTIONARY_SERVER");
    if (!test.isEmpty()) {
        char exe[4096];
        const ssize_t n = ::readlink("/proc/self/exe", exe, sizeof exe - 1);
        if (n > 0 && std::strncmp(exe, "/usr/", 5) != 0) base = test;
    }
    QString title = word;
    title.replace(u' ', u'_');
    const QString page = QStringLiteral("https://en.wiktionary.org/wiki/") + QString::fromUtf8(QUrl::toPercentEncoding(title));
    const QUrl url(base + QStringLiteral("/api/rest_v1/page/definition/") + QString::fromUtf8(QUrl::toPercentEncoding(title))
                   + QStringLiteral("?redirect=false"));

    QNetworkAccessManager nam;
    nam.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
    nam.setStrictTransportSecurityEnabled(true);
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    req.setRawHeader("Accept", "application/json");
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    req.setTransferTimeout(15000);
    QNetworkReply *reply = nam.get(req);
    QByteArray body;
    bool tooBig = false;
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [&] {
        body += reply->readAll();
        if (body.size() > 2 * 1024 * 1024) {
            tooBig = true;
            reply->abort();
        }
    });
    QObject::connect(reply, &QNetworkReply::finished, &app, &QCoreApplication::quit);
    QTimer::singleShot(20000, reply, &QNetworkReply::abort);
    app.exec();
    body += reply->readAll();

    QJsonObject out{{"word", word}, {"url", page}};
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (tooBig) {
        out.insert("error", "failed");
        out.insert("detail", "the answer was too big");
        answer(out);
        return 1;
    }
    if (status == 404) {
        out.insert("error", "notfound");
        answer(out);
        return 0;
    }
    if (reply->error() != QNetworkReply::NoError || status != 200) {
        const bool offline = status == 0;
        out.insert("error", offline ? "offline" : "failed");
        out.insert("detail", offline ? reply->errorString() : QStringLiteral("HTTP %1").arg(status));
        answer(out);
        return 1;
    }
    const QJsonObject all = QJsonDocument::fromJson(body).object();
    QJsonArray entries;
    for (const QJsonValue &v : all.value(QLatin1String("en")).toArray()) {
        const QJsonObject e = v.toObject();
        QJsonArray defs;
        for (const QJsonValue &d : e.value(QLatin1String("definitions")).toArray()) {
            const QString t = text(d.toObject().value(QLatin1String("definition")).toString());
            if (t.isEmpty()) continue;
            QJsonArray examples;
            for (const QJsonValue &x : d.toObject().value(QLatin1String("examples")).toArray()) {
                const QString ex = text(x.toString());
                if (!ex.isEmpty() && examples.size() < 3) examples.append(ex.left(400));
            }
            defs.append(QJsonObject{{"text", t.left(1000)}, {"examples", examples}});
            if (defs.size() >= 20) break;
        }
        if (!defs.isEmpty()) entries.append(QJsonObject{{"pos", text(e.value(QLatin1String("partOfSpeech")).toString()).toLower()}, {"definitions", defs}});
        if (entries.size() >= 8) break;
    }
    if (entries.isEmpty()) out.insert("error", "notfound");
    else out.insert("entries", entries);
    answer(out);
    return 0;
}
