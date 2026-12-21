// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-captions-fetch MODEL: downloads one of live captions' speech models
// (models.json) into /var/lib/zirah-captions, run by
// zirah-captions-fetch@MODEL.service as the system user zirah-captions
// (docs/design.md, "Live captions"). The person at the computer starts it
// from Control Panel › Accessibility › Hearing without a password
// (60-zirah-captions.rules); removing a model asks an administrator.
//
// Like the AI's models (src/ai/aid, zirah-aid):
//   - only after the person turned captions on and said yes to the download
//     (nothing here runs by itself);
//   - while the network is metered (/run/zirah-net/network.json) it waits,
//     and stops a download that has started, keeping what came;
//   - it goes on from where it stopped (an HTTP Range request), the part
//     already here going through the SHA-256 first;
//   - the fingerprint is worked out as the bytes arrive; a file that is
//     bigger than the list says, or whose SHA-256 differs, is deleted.
// Until it matches the size and SHA-256 that ship in /usr it is kept as
// .partial and never seen by the engine. How far it has got goes to systemd
// as the unit's status ("STATUS=37", or "STATUS=waiting" while metered),
// which Control Panel reads.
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
#include <QTimer>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

const char *kList = "/usr/share/zirah/captions/models.json";
const char *kDir = "/var/lib/zirah-captions";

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
    fprintf(stderr, "zirah-captions-fetch: %s\n", qPrintable(why));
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

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc != 2) return stop(QStringLiteral("usage: zirah-captions-fetch MODEL"));
    const QString id = QString::fromUtf8(argv[1]);

    QFile listFile(QString::fromLatin1(kList));
    if (!listFile.open(QIODevice::ReadOnly)) return stop(QStringLiteral("no list of models"));
    const QJsonObject list = QJsonDocument::fromJson(listFile.readAll()).object();
    QJsonObject model;
    for (const QJsonValue &v : list.value(QLatin1String("models")).toArray())
        if (v.toObject().value(QLatin1String("id")).toString() == id) model = v.toObject();
    if (model.isEmpty()) return stop(QStringLiteral("%1 isn't one of Zirah's speech models").arg(id));

    const QString file = model.value(QLatin1String("file")).toString();
    const qint64 bytes = qint64(model.value(QLatin1String("bytes")).toDouble());
    const QByteArray sha = model.value(QLatin1String("sha256")).toString().toLatin1();
    if (file.contains(QLatin1Char('/')) || bytes <= 0 || sha.size() != 64) return stop(QStringLiteral("the list of models is damaged"));
    const QString dest = QDir(QString::fromLatin1(kDir)).filePath(file);
    const QString partial = dest + QStringLiteral(".partial");

    if (QFileInfo(dest).size() == bytes && sameHash(dest, sha)) {
        notify("STATUS=100");
        printf("%s is here already\n", qPrintable(file));
        return 0;
    }

    const QUrl url(QStringLiteral("https://huggingface.co/%1/resolve/%2/%3")
                       .arg(list.value(QLatin1String("repo")).toString(), list.value(QLatin1String("revision")).toString(), file));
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
        if (got < bytes) {
            printf("Downloading %s from %s\n", qPrintable(file), qPrintable(url.toString()));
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
        why = QStringLiteral("the file isn't the one Zirah expects (SHA-256 differs), so it was deleted");
    }
    if (!why.isEmpty()) return stop(why);
    out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    QFile::remove(dest);
    if (!QFile::rename(partial, dest)) return stop(QStringLiteral("can't put %1 in place").arg(file));
    notify("STATUS=100");
    printf("%s is here (%lld bytes, SHA-256 checked)\n", qPrintable(file), bytes);
    return 0;
}
