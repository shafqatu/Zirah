// zirah-wallpaper-fetch: the only part of Control Panel › Wallpaper that goes
// online. It fetches one file of a picture on the "More pictures" shelf from
// Zirah's website (https://zirah.org/wallpapers/NAME) and writes its bytes to
// standard output, then ends. Control Panel starts it when someone presses
// Get on a picture, once for each of the picture's files, and keeps a file
// only when its size and SHA-256 are the ones index.json (in the image) gives
// for it: the website can't hand over anything else.
//
//   zirah-wallpaper-fetch NAME.webp
//   → the file's bytes on standard output, exit 0
//     or one line on standard error, "offline: …" | "failed: …", exit 1
//
// What is sent: the file's name, in the address; "Zirah-Wallpapers/<version>"
// as the User-Agent, the same on every computer; no cookies, nothing else. At
// most 24 MB is read.
//
// Behind zirah-seal's "wallpapers" walls (src/seal: no session bus, no screen,
// the network) and AppArmor's zirah.wallpaper-fetch (no files of yours at
// all). The firewall names it "Wallpapers" and lets it reach zirah.org only
// (040/060-zirah-wallpapers-*.json).
//
// Tests: ZIRAH_WALLPAPERS_SERVER=http://127.0.0.1:PORT asks a pretend server
// instead, only from a build folder.
#include "seal.h"

#include <QCoreApplication>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <unistd.h>

namespace
{
constexpr qint64 kMaxBytes = 24 * 1024 * 1024;

QByteArray userAgent()
{
    QString version = QStringLiteral("0");
    QFile f(QStringLiteral("/usr/lib/os-release"));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &line : f.readAll().split('\n'))
            if (line.startsWith("VERSION_ID=")) version = QString::fromUtf8(line.mid(11)).remove(u'"').trimmed();
    return QStringLiteral("Zirah-Wallpapers/%1").arg(version).toUtf8();
}

bool writeAll(const QByteArray &bytes)
{
    const char *p = bytes.constData();
    qsizetype left = bytes.size();
    while (left > 0) {
        const ssize_t n = ::write(STDOUT_FILENO, p, size_t(left));
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        p += n;
        left -= n;
    }
    return true;
}
}   // namespace

int main(int argc, char *argv[])
{
    zirah::seal("wallpapers", argc, argv);
    QCoreApplication app(argc, argv);
    // One of the shelf's file names, nothing else: "dusk.webp", "unix-great-wave.webp"
    static const QRegularExpression name(QStringLiteral("^[a-z0-9][a-z0-9-]{0,60}\\.webp$"));
    const QString file = app.arguments().value(1);
    if (app.arguments().size() != 2 || !name.match(file).hasMatch()) {
        std::fprintf(stderr, "usage: zirah-wallpaper-fetch NAME.webp\n");
        return 2;
    }

    QString base = QStringLiteral("https://zirah.org");
    const QString test = qEnvironmentVariable("ZIRAH_WALLPAPERS_SERVER");
    if (!test.isEmpty()) {
        char exe[4096];
        const ssize_t n = ::readlink("/proc/self/exe", exe, sizeof exe - 1);
        if (n > 0 && std::strncmp(exe, "/usr/", 5) != 0) base = test;
    }
    const QUrl url(base + QStringLiteral("/wallpapers/") + file);

    QNetworkAccessManager nam;
    nam.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
    nam.setStrictTransportSecurityEnabled(true);
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    req.setRawHeader("Accept", "image/webp");
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    req.setTransferTimeout(30000);
    QNetworkReply *reply = nam.get(req);
    qint64 got = 0;
    bool tooBig = false, broken = false, started = false;
    // The bytes go out as they come (Control Panel shows how far it is), once
    // the server has said yes
    const auto pass = [&] {
        if (!started) {
            if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) return;
            started = true;
        }
        const QByteArray part = reply->readAll();
        got += part.size();
        if (got > kMaxBytes) {
            tooBig = true;
            reply->abort();
            return;
        }
        if (!writeAll(part)) {
            broken = true;
            reply->abort();
        }
    };
    QObject::connect(reply, &QNetworkReply::readyRead, reply, pass);
    QObject::connect(reply, &QNetworkReply::finished, &app, &QCoreApplication::quit);
    QTimer::singleShot(10 * 60 * 1000, reply, &QNetworkReply::abort);
    app.exec();
    if (!tooBig && !broken) pass();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (tooBig) {
        std::fprintf(stderr, "failed: the file was too big\n");
        return 1;
    }
    if (broken) return 1;   // Control Panel stopped listening
    if (reply->error() != QNetworkReply::NoError || status != 200) {
        if (status == 0) std::fprintf(stderr, "offline: %s\n", qPrintable(reply->errorString()));
        else std::fprintf(stderr, "failed: HTTP %d\n", status);
        return 1;
    }
    return 0;
}
