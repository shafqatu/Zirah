// zirah-notes-pictures: draws the pictures a Markdown note shows, behind
// walls, so a booby-trapped picture can't reach the rest of your account.
// Zirah Notes never decodes a picture from a note itself: it hands the
// file's bytes (or, for a picture on the internet, its address) to this
// helper and gets plain pixels back.
//
//   zirah-notes-pictures            pictures on this computer: no network
//                                    (zirah-seal "notes-pictures")
//   zirah-notes-pictures --web      pictures on the internet, from the sites
//                                    the person allowed in Notes (zirah-seal
//                                    "notes-web-pictures": the network)
//
// It reads requests on its standard input, one JSON line each:
//   {"id": N, "bytes": L}  followed by L bytes of a picture file  (local)
//   {"id": N, "url": "https://…"}                                   (--web)
// and answers on its standard output, one JSON line each:
//   {"id": N, "ok": true, "w": W, "h": H, "dpr": D, "bytes": W*H*4}
//        followed by the pixels (ARGB32, premultiplied, row by row)
//   {"id": N, "ok": false, "error": "toobig" | "failed" | "offline", "detail": "…"}
//
// Pictures are at most 25 MB (15 MB from the internet), at most 20000 pixels
// a side, and come back at most 2048 pixels a side. SVG is drawn by Qt's SVG
// renderer, which runs no scripts. From the internet: "Zirah-Notes/<version>"
// as the User-Agent (the same on every computer), no cookies, no referrer,
// redirects only within the same site, 20 seconds at most.
//
// Behind zirah-seal's walls (src/seal: no session bus, no screen) and
// AppArmor's zirah.notes-pictures (none of your files). The firewall names
// it "Notes".
#include "seal.h"

#include <QBuffer>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QQueue>
#include <QSocketNotifier>
#include <QTimer>
#include <QUrl>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <unistd.h>

namespace
{
constexpr qint64 kMaxLocal = 25 * 1024 * 1024;
constexpr qint64 kMaxWeb = 15 * 1024 * 1024;
constexpr int kMaxSide = 20000;
constexpr int kOutSide = 2048;
constexpr int kParallel = 4;

void writeAll(const char *data, size_t len)
{
    while (len > 0) {
        const ssize_t n = ::write(STDOUT_FILENO, data, len);
        if (n < 0) {
            if (errno == EINTR) continue;
            ::_exit(0);          // Notes is gone
        }
        data += n;
        len -= size_t(n);
    }
}

void answer(const QJsonObject &o, const QByteArray &pixels = {})
{
    QByteArray line = QJsonDocument(o).toJson(QJsonDocument::Compact);
    line += '\n';
    writeAll(line.constData(), size_t(line.size()));
    if (!pixels.isEmpty()) writeAll(pixels.constData(), size_t(pixels.size()));
}

void fail(int id, const QString &error, const QString &detail = {})
{
    answer(QJsonObject{{"id", id}, {"ok", false}, {"error", error}, {"detail", detail.left(200)}});
}

// Only the kinds a note's pictures come in, known by their first bytes (the
// readers for other kinds, many of them rarely used, never see these bytes)
QByteArray kindOf(const QByteArray &bytes)
{
    if (bytes.startsWith("\x89PNG\r\n\x1a\n")) return "png";
    if (bytes.startsWith("\xff\xd8\xff")) return "jpeg";
    if (bytes.startsWith("GIF87a") || bytes.startsWith("GIF89a")) return "gif";
    if (bytes.size() > 12 && bytes.startsWith("RIFF") && bytes.mid(8, 4) == "WEBP") return "webp";
    if (bytes.startsWith("BM")) return "bmp";
    if (bytes.startsWith("\x1f\x8b")) return "svgz";
    const QByteArray head = bytes.left(4096).toLower();
    if (head.contains("<svg")) return "svg";
    return {};
}

// A picture file's bytes → pixels, at most kOutSide a side
void decode(int id, const QByteArray &bytes)
{
    const QByteArray format = kindOf(bytes);
    if (format.isEmpty()) {
        fail(id, QStringLiteral("failed"), QStringLiteral("Not a PNG, JPEG, GIF, WebP or SVG picture"));
        return;
    }
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, format);
    reader.setDecideFormatFromContent(false);
    reader.setAutoTransform(true);
    const bool svg = format == "svg" || format == "svgz";
    QSize size = reader.size();
    if (!size.isValid() || size.isEmpty()) {
        // Some kinds only know their size once read; the allocation limit still holds
        size = QSize();
    } else if (size.width() > kMaxSide || size.height() > kMaxSide) {
        fail(id, QStringLiteral("toobig"), QStringLiteral("%1 × %2 pixels").arg(size.width()).arg(size.height()));
        return;
    }
    qreal dpr = 1;
    if (size.isValid()) {
        QSize want = size;
        // Drawings are drawn at twice their size, for sharp lines on any screen
        if (svg) { want = size * 2; dpr = 2; }
        if (want.width() > kOutSide || want.height() > kOutSide) want = want.scaled(kOutSide, kOutSide, Qt::KeepAspectRatio);
        if (want != size) {
            if (svg) dpr = qreal(want.width()) / size.width();
            reader.setScaledSize(want);
        }
    }
    QImage image = reader.read();
    if (image.isNull()) {
        fail(id, QStringLiteral("failed"), reader.errorString());
        return;
    }
    if (image.width() > kOutSide || image.height() > kOutSide)
        image = image.scaled(kOutSide, kOutSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QByteArray pixels;
    pixels.resize(qsizetype(image.width()) * image.height() * 4);
    for (int y = 0; y < image.height(); ++y)
        std::memcpy(pixels.data() + qsizetype(y) * image.width() * 4, image.constScanLine(y), size_t(image.width()) * 4);
    answer(QJsonObject{{"id", id}, {"ok", true}, {"w", image.width()}, {"h", image.height()},
                       {"dpr", qMax<qreal>(1, dpr)}, {"bytes", pixels.size()}}, pixels);
}

QByteArray userAgent()
{
    QString version = QStringLiteral("0");
    QFile f(QStringLiteral("/usr/lib/os-release"));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &line : f.readAll().split('\n'))
            if (line.startsWith("VERSION_ID=")) version = QString::fromUtf8(line.mid(11)).remove(u'"').trimmed();
    return QStringLiteral("Zirah-Notes/%1").arg(version).toUtf8();
}

// Cookies are never kept or sent
class NoCookies : public QNetworkCookieJar
{
  public:
    using QNetworkCookieJar::QNetworkCookieJar;
    QList<QNetworkCookie> cookiesForUrl(const QUrl &) const override { return {}; }
    bool setCookiesFromUrl(const QList<QNetworkCookie> &, const QUrl &) override { return false; }
};

class Web : public QObject
{
  public:
    explicit Web(QObject *parent) : QObject(parent)
    {
        m_nam.setCookieJar(new NoCookies(&m_nam));
        m_nam.setRedirectPolicy(QNetworkRequest::SameOriginRedirectPolicy);
        m_nam.setStrictTransportSecurityEnabled(true);
    }
    void get(int id, const QUrl &url)
    {
        m_waiting.enqueue({id, url});
        next();
    }

  private:
    void next()
    {
        while (m_running < kParallel && !m_waiting.isEmpty()) {
            const auto [id, url] = m_waiting.dequeue();
            QNetworkRequest req(url);
            req.setHeader(QNetworkRequest::UserAgentHeader, m_agent);
            req.setRawHeader("Accept", "image/avif,image/webp,image/png,image/svg+xml,image/*;q=0.8");
            req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
            req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
            req.setMaximumRedirectsAllowed(5);
            req.setTransferTimeout(20000);
            QNetworkReply *reply = m_nam.get(req);
            ++m_running;
            auto *body = new QByteArray;
            auto *tooBig = new bool(false);
            connect(reply, &QNetworkReply::readyRead, reply, [reply, body, tooBig] {
                *body += reply->readAll();
                if (body->size() > kMaxWeb) { *tooBig = true; reply->abort(); }
            });
            QTimer::singleShot(20000, reply, &QNetworkReply::abort);
            connect(reply, &QNetworkReply::finished, this, [this, reply, body, tooBig, id = id] {
                if (!*tooBig) *body += reply->readAll();
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (*tooBig) fail(id, QStringLiteral("toobig"), QStringLiteral("more than 15 MB"));
                else if (reply->error() != QNetworkReply::NoError || status != 200)
                    fail(id, status == 0 ? QStringLiteral("offline") : QStringLiteral("failed"),
                         status == 0 ? reply->errorString() : QStringLiteral("HTTP %1").arg(status));
                else decode(id, *body);
                delete body;
                delete tooBig;
                reply->deleteLater();
                --m_running;
                next();
            });
        }
    }
    QNetworkAccessManager m_nam;
    QByteArray m_agent = userAgent();
    QQueue<std::pair<int, QUrl>> m_waiting;
    int m_running = 0;
};
}   // namespace

int main(int argc, char *argv[])
{
    const bool web = argc > 1 && std::strcmp(argv[1], "--web") == 0;
    zirah::seal(web ? "notes-web-pictures" : "notes-pictures", argc, argv);
    // No screen: Qt draws SVG and text in memory
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    QImageReader::setAllocationLimit(256);   // MB, for one picture
    Web *net = web ? new Web(&app) : nullptr;

    QByteArray in;
    qint64 need = -1;        // bytes of a picture still to come for `pending`
    int pending = -1;
    QSocketNotifier notifier(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&notifier, &QSocketNotifier::activated, &app, [&] {
        char buf[65536];
        const ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
        if (n <= 0) {
            if (n < 0 && (errno == EINTR || errno == EAGAIN)) return;
            app.quit();          // Notes closed the window
            return;
        }
        in.append(buf, n);
        for (;;) {
            if (need >= 0) {
                if (in.size() < need) return;
                const QByteArray bytes = in.left(need);
                in.remove(0, need);
                need = -1;
                decode(pending, bytes);
                continue;
            }
            const qsizetype nl = in.indexOf('\n');
            if (nl < 0) {
                if (in.size() > 64 * 1024) app.exit(2);   // not a request
                return;
            }
            const QJsonObject r = QJsonDocument::fromJson(in.left(nl)).object();
            in.remove(0, nl + 1);
            const int id = r.value("id").toInt(-1);
            if (id < 0) continue;
            if (r.contains("bytes")) {
                const qint64 len = r.value("bytes").toInteger(-1);
                if (len < 0 || len > kMaxLocal) { app.exit(2); return; }
                if (web) { app.exit(2); return; }      // files are the local helper's
                need = len;
                pending = id;
                continue;
            }
            const QUrl url(r.value("url").toString());
            if (!net || !url.isValid() || (url.scheme() != "https" && url.scheme() != "http") || url.host().isEmpty()) {
                fail(id, QStringLiteral("failed"), QStringLiteral("not a web address"));
                continue;
            }
            net->get(id, url);
        }
    });
    return app.exec();
}
