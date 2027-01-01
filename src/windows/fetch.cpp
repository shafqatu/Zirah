// zirah-windows-fetch: the only part of Windows apps that goes online. It fetches
// the file of Microsoft's that one part of Windows comes in (parts.h), after the
// person said yes on its card, and writes its bytes to standard output, then ends.
// zirah-windows (`part get KEY`) starts it, counts and checks the bytes (size and
// SHA-256, pinned in parts.h) and keeps only the library it takes out of them.
//
//   zirah-windows-fetch KEY
//   → the file's bytes on standard output, exit 0
//     or one line on standard error, "offline: …" | "failed: …", exit 1
//
// What is sent: the file's address, which is the same on every computer, and
// "Zirah-Windows/<version>" as the User-Agent; no cookies, nothing else. At most
// the part's size is read.
//
// Behind zirah-seal's "windows-parts" walls (src/seal: no session bus, no screen,
// the network) and AppArmor's zirah.windows-fetch (no files of yours at all). The
// firewall names it "Windows apps" and lets it reach Microsoft Update's server only
// (040/060-zirah-windows-parts-*.json).
//
// Tests: ZIRAH_WINDOWS_PARTS_FILE (parts.h) from a build folder only.
#include "parts.h"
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
QByteArray userAgent()
{
    QString version = QStringLiteral("0");
    QFile f(QStringLiteral("/usr/lib/os-release"));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &line : f.readAll().split('\n'))
            if (line.startsWith("VERSION_ID=")) version = QString::fromUtf8(line.mid(11)).remove(u'"').trimmed();
    return QStringLiteral("Zirah-Windows/%1").arg(version).toUtf8();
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
    zirah::seal("windows-parts", argc, argv);
    QCoreApplication app(argc, argv);
    static const QRegularExpression keyRe(QStringLiteral("^[a-z0-9]{1,16}$"));
    const QString key = app.arguments().value(1);
    if (app.arguments().size() != 2 || !keyRe.match(key).hasMatch()) {
        std::fprintf(stderr, "usage: zirah-windows-fetch KEY\n");
        return 2;
    }
    const zirahwindows::Part part = zirahwindows::partNamed(key);
    const QUrl url(part.url);
    // Only its pinned address (a made-up table may name a pretend server)
    const bool test = zirahwindows::partsFromBuildFolder() && qEnvironmentVariableIsSet("ZIRAH_WINDOWS_PARTS_FILE");
    if (part.key.isEmpty() || !url.isValid() || part.size <= 0
        || (!test && (url.scheme() != QLatin1String("https") || url.host() != QLatin1String("catalog.s.download.windowsupdate.com")))) {
        std::fprintf(stderr, "failed: no such part\n");
        return 2;
    }

    QNetworkAccessManager nam;
    nam.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
    nam.setStrictTransportSecurityEnabled(true);
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, true);
    req.setTransferTimeout(60000);   // nothing for a minute: given up
    QNetworkReply *reply = nam.get(req);
    qint64 got = 0;
    bool tooBig = false, broken = false, started = false;
    // The bytes go out as they come (the card shows how far it is), once the
    // server has said yes
    const auto pass = [&] {
        if (!started) {
            if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) return;
            started = true;
        }
        const QByteArray bytes = reply->readAll();
        got += bytes.size();
        if (got > part.size) {
            tooBig = true;
            reply->abort();
            return;
        }
        if (!writeAll(bytes)) {
            broken = true;
            reply->abort();
        }
    };
    QObject::connect(reply, &QNetworkReply::readyRead, reply, pass);
    QObject::connect(reply, &QNetworkReply::finished, &app, &QCoreApplication::quit);
    QTimer::singleShot(3 * 60 * 60 * 1000, reply, &QNetworkReply::abort);   // a very slow line: 3 hours at most
    app.exec();
    if (!tooBig && !broken) pass();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (tooBig) {
        std::fprintf(stderr, "failed: the file was bigger than it should be\n");
        return 1;
    }
    if (broken) return 1;   // zirah-windows stopped listening
    if (reply->error() != QNetworkReply::NoError || status != 200) {
        if (status == 0) std::fprintf(stderr, "offline: %s\n", qPrintable(reply->errorString()));
        else std::fprintf(stderr, "failed: HTTP %d\n", status);
        return 1;
    }
    return 0;
}
