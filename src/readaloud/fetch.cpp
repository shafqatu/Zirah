// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-read-fetch VOICE: downloads one of read aloud's natural voices
// (voices.json: the voice, ~63 MB, and its settings, ~6 KB) into
// /var/lib/zirah-read, run by zirah-read-fetch@VOICE.service as the system
// user zirah-read (docs/design.md, "Read aloud"). The person at the computer
// starts it from Control Panel › Voice typing & reading without a password
// (60-zirah-read.rules); removing a voice asks an administrator.
//
// As live captions' models (src/captions/fetch.cpp, which this follows):
//   - only after the person said yes to the download;
//   - while the network is metered (/run/zirah-net/network.json) it waits,
//     and stops a download that has started, keeping what came;
//   - it goes on from where it stopped (an HTTP Range request);
//   - the voice is kept only if its size and SHA-256 match the list, the
//     settings only if their size and git blob SHA-1 (the Hub's own
//     fingerprint for small files) do.
// Until both match they are kept as .partial and never seen by the engine.
// How far it has got goes to systemd as the unit's status ("STATUS=37",
// "STATUS=waiting" while metered), which Control Panel reads.
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimer>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

const char *kList = "/usr/share/zirah/read/voices.json";
const char *kDir = "/var/lib/zirah-read";

// sd_notify(3), without libsystemd: one datagram to $NOTIFY_SOCKET
void notify(const QByteArray &what)
{
    const QByteArray path = qgetenv("NOTIFY_SOCKET");
    if (path.isEmpty() || path.size() >= int(sizeof(sockaddr_un::sun_path))) return;
    const int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, path.constData(), size_t(path.size()));
    if (addr.sun_path[0] == '@') addr.sun_path[0] = 0;   // an abstract socket
    sendto(fd, what.constData(), size_t(what.size()), MSG_NOSIGNAL, reinterpret_cast<sockaddr *>(&addr),
           socklen_t(offsetof(sockaddr_un, sun_path) + size_t(path.size())));
    close(fd);
}

int stop(const QString &why)
{
    fprintf(stderr, "zirah-read-fetch: %s\n", qPrintable(why));
    notify("STATUS=failed: " + why.toUtf8());
    return 1;
}

bool sameHash(const QString &path, const QByteArray &sha)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QCryptographicHash h(QCryptographicHash::Sha256);
    return h.addData(&f) && h.result().toHex() == sha;
}

}   // namespace

bool metered()
{
    QFile f(QStringLiteral("/run/zirah-net/network.json"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    return QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("metered")).toBool();
}

// One go at the download, from what's in @out already. Returns "" when it
// ended (finished, or a reason in @why), "metered" when it stopped for that.
QString download(QCoreApplication &app, const QUrl &url, QFile &out, QCryptographicHash &hash, qint64 bytes, qint64 &got, QString &why)
{
    QNetworkAccessManager net;
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Zirah"));
    req.setTransferTimeout(60000);
    if (got > 0) req.setRawHeader("Range", "bytes=" + QByteArray::number(got) + '-');
    QNetworkReply *reply = net.get(req);
    int shown = -1;
    bool first = true, stoppedMetered = false;
    QTimer meteredCheck;
    meteredCheck.setInterval(30000);
    QObject::connect(&meteredCheck, &QTimer::timeout, &app, [&] {
        if (metered()) { stoppedMetered = true; reply->abort(); }
    });
    meteredCheck.start();
    QObject::connect(reply, &QNetworkReply::readyRead, &app, [&] {
        // A server that ignored the range sends the whole file again
        if (first) {
            first = false;
            if (got > 0 && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200) {
                out.resize(0);
                out.seek(0);
                hash.reset();
                got = 0;
            }
        }
        const QByteArray chunk = reply->readAll();
        if (got + chunk.size() > bytes) { why = QStringLiteral("the file is bigger than Zirah's list says"); reply->abort(); return; }
        hash.addData(chunk);
        if (out.write(chunk) != chunk.size()) { why = QStringLiteral("the disk is full"); reply->abort(); return; }
        got += chunk.size();
        const int pct = int(got * 100 / bytes);
        if (pct != shown) { shown = pct; notify("STATUS=" + QByteArray::number(pct)); }
    });
    QObject::connect(reply, &QNetworkReply::finished, &app, [&] { app.quit(); });
    app.exec();
    meteredCheck.stop();
    out.flush();
    if (stoppedMetered && why.isEmpty()) { reply->deleteLater(); return QStringLiteral("metered"); }
    if (why.isEmpty() && reply->error() != QNetworkReply::NoError) {
        // Gone metered or offline on the way: wait (metered) or stop, keeping what came
        why = metered() ? QString() : reply->errorString();
        reply->deleteLater();
        return why.isEmpty() ? QStringLiteral("metered") : QString();
    }
    reply->deleteLater();
    return QString();
}

// The voice's settings (a few KB): fetched whole, kept only if their size
// and git blob SHA-1 ("blob <size>\0" and the bytes) are the list's
QString fetchSettings(QCoreApplication &app, const QUrl &url, qint64 bytes, const QByteArray &sha1, const QString &dest)
{
    QNetworkAccessManager net;
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Zirah"));
    req.setTransferTimeout(60000);
    QNetworkReply *reply = net.get(req);
    QByteArray data;
    QString why;
    QObject::connect(reply, &QNetworkReply::readyRead, &app, [&] {
        data += reply->readAll();
        if (data.size() > bytes) { why = QStringLiteral("the voice's settings are bigger than Zirah's list says"); reply->abort(); }
    });
    QObject::connect(reply, &QNetworkReply::finished, &app, [&] { app.quit(); });
    app.exec();
    if (why.isEmpty() && reply->error() != QNetworkReply::NoError) why = reply->errorString();
    reply->deleteLater();
    if (!why.isEmpty()) return why;
    QCryptographicHash h(QCryptographicHash::Sha1);
    h.addData("blob " + QByteArray::number(data.size()) + '\0');
    h.addData(data);
    if (data.size() != bytes || h.result().toHex() != sha1)
        return QStringLiteral("the voice's settings aren't the ones Zirah expects (git SHA-1 differs)");
    QFile out(dest + QStringLiteral(".partial"));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(data) != data.size()) return QStringLiteral("can't write %1").arg(dest);
    out.close();
    QFile::remove(dest);
    if (!QFile::rename(dest + QStringLiteral(".partial"), dest)) return QStringLiteral("can't put %1 in place").arg(dest);
    QFile::setPermissions(dest, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    return QString();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc != 2) return stop(QStringLiteral("usage: zirah-read-fetch VOICE"));
    const QString id = QString::fromUtf8(argv[1]);

    QFile listFile(QString::fromLatin1(kList));
    if (!listFile.open(QIODevice::ReadOnly)) return stop(QStringLiteral("no list of voices"));
    const QJsonObject list = QJsonDocument::fromJson(listFile.readAll()).object();
    QJsonObject voice;
    for (const QJsonValue &v : list.value(QLatin1String("voices")).toArray())
        if (v.toObject().value(QLatin1String("id")).toString() == id) voice = v.toObject();
    if (voice.isEmpty()) return stop(QStringLiteral("%1 isn't one of Zirah's voices").arg(id));

    const QString path = voice.value(QLatin1String("path")).toString();
    const qint64 bytes = qint64(voice.value(QLatin1String("bytes")).toDouble());
    const QByteArray sha = voice.value(QLatin1String("sha256")).toString().toLatin1();
    const qint64 configBytes = qint64(voice.value(QLatin1String("configBytes")).toDouble());
    const QByteArray configSha1 = voice.value(QLatin1String("configSha1")).toString().toLatin1();
    static const QRegularExpression plainId(QStringLiteral("^[A-Za-z0-9_-]{1,48}$"));
    if (!plainId.match(id).hasMatch() || path.isEmpty() || path.contains(QLatin1String("..")) || path.startsWith(QLatin1Char('/'))
        || bytes <= 0 || sha.size() != 64 || configBytes <= 0 || configBytes > (1 << 20) || configSha1.size() != 40)
        return stop(QStringLiteral("the list of voices is damaged"));
    const QString dest = QDir(QString::fromLatin1(kDir)).filePath(id + QStringLiteral(".onnx"));
    const QString settings = dest + QStringLiteral(".json");
    const QString partial = dest + QStringLiteral(".partial");
    const QString base = QStringLiteral("https://huggingface.co/%1/resolve/%2/%3")
                             .arg(list.value(QLatin1String("repo")).toString(), list.value(QLatin1String("revision")).toString(), path);
    const QUrl url(base + QStringLiteral(".onnx")), settingsUrl(base + QStringLiteral(".onnx.json"));

    if (QFileInfo(dest).size() == bytes && QFileInfo(settings).size() == configBytes && sameHash(dest, sha)) {
        notify("STATUS=100");
        printf("%s is here already\n", qPrintable(id));
        return 0;
    }

    // Go on from where it stopped: what's here already goes through the fingerprint first
    QFile out(partial);
    if (!out.open(QIODevice::ReadWrite)) return stop(QStringLiteral("can't write %1").arg(partial));
    out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (out.size() > bytes) out.resize(0);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    out.seek(0);
    while (true) {
        const QByteArray block = out.read(8 << 20);
        if (block.isEmpty()) break;
        hash.addData(block);
    }
    qint64 got = out.size();
    out.seek(got);
    if (got > 0) printf("Going on from %lld of %lld bytes\n", got, bytes);

    QString why;
    bool settingsHere = QFileInfo(settings).size() == configBytes;
    for (;;) {
        // Never on a metered network: wait for another one (checked twice a minute)
        if (metered()) {
            notify("STATUS=waiting");
            printf("The network is metered: waiting\n");
            fflush(stdout);
            QTimer t;
            t.setInterval(30000);
            QObject::connect(&t, &QTimer::timeout, &app, [&] { if (!metered()) app.quit(); });
            t.start();
            app.exec();
            continue;
        }
        if (!settingsHere) {
            printf("Downloading %s's settings from %s\n", qPrintable(id), qPrintable(settingsUrl.toString()));
            fflush(stdout);
            why = fetchSettings(app, settingsUrl, configBytes, configSha1, settings);
            if (!why.isEmpty()) break;
            settingsHere = true;
        }
        if (got < bytes) {
            printf("Downloading %s from %s\n", qPrintable(id), qPrintable(url.toString()));
            fflush(stdout);
            if (download(app, url, out, hash, bytes, got, why) == QLatin1String("metered")) continue;
        }
        break;
    }
    out.close();

    // The wrong file is deleted; a download that only stopped is kept for next time
    if (!why.isEmpty() && why.startsWith(QLatin1String("the file is bigger"))) QFile::remove(partial);
    if (why.isEmpty() && got != bytes) why = QStringLiteral("the download stopped at %1 of %2 bytes; it goes on from there next time").arg(got).arg(bytes);
    if (why.isEmpty() && hash.result().toHex() != sha) {
        QFile::remove(partial);
        why = QStringLiteral("the voice isn't the one Zirah expects (SHA-256 differs), so it was deleted");
    }
    if (!why.isEmpty()) return stop(why);
    out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    QFile::remove(dest);
    if (!QFile::rename(partial, dest)) return stop(QStringLiteral("can't put %1 in place").arg(id));
    notify("STATUS=100");
    printf("%s is here (%lld bytes, SHA-256 checked)\n", qPrintable(id), bytes);
    return 0;
}
