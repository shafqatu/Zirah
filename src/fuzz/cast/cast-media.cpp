// fuzz-cast-media: what a TV sends to Cast's media server
// (src/cast/httpserver.cpp, MediaServer: the request head read off the
// socket, its first line, the path, the Range header, and the answer).
//
// The real server listens on 127.0.0.1 in this program's own network
// (fuzznet.h) and lets 127.0.0.1 in, as it lets the TV in. It serves a small
// file, an empty one, a few bytes (subtitles) and a live picture that never
// starts; their paths are random, as in a cast, so the input names them
// with placeholders the harness swaps for the real paths:
//   @F the file   @E the empty file   @B the bytes   @L the live picture
// Process items (ffmpeg for each request) are left out: a program per
// input, and nothing more of the request is read for them.
//
// Input: one control byte (how the bytes are cut into pieces,
// fuzznet::Pieces), then the bytes the TV sends.
#include "fuzz/nearby/fuzznet.h"
#include "httpserver.h"
#include "livestream.h"

#include <QFile>
#include <QHostAddress>
#include <QNetworkProxy>
#include <QTcpSocket>

#include <cstdlib>
#include <unistd.h>

namespace
{
MediaServer *g_server = nullptr;
QByteArray g_file, g_empty, g_bytes, g_live;
}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    fuzznet::isolate();
    fuzznet::app();
    const QString dir = fuzznet::tempDir("cast-media");
    QFile f(dir + QStringLiteral("/clip.mp4"));
    if (!f.open(QIODevice::WriteOnly)) std::abort();
    QByteArray film(3000, '\0');
    for (int i = 0; i < film.size(); ++i) film[i] = char(i * 7);
    f.write(film);
    f.close();
    QFile e(dir + QStringLiteral("/empty.mp4"));
    if (!e.open(QIODevice::WriteOnly)) std::abort();
    e.close();

    g_server = new MediaServer;
    if (!g_server->listen(QHostAddress(QHostAddress::LocalHost))) std::abort();
    g_server->allow(QHostAddress(QHostAddress::LocalHost));
    g_file = g_server->publishFile(f.fileName(), QStringLiteral("video/mp4")).toUtf8();
    g_empty = g_server->publishFile(e.fileName(), QStringLiteral("video/mp4")).toUtf8();
    g_bytes = g_server->publishBytes("WEBVTT\n\n00:00.000 --> 00:02.000\nHello\n", QStringLiteral("text/vtt"), QStringLiteral("subs.vtt")).toUtf8();
    // A live picture whose program never writes (the pipe's other end stays open, unused)
    int fds[2];
    if (::pipe(fds) != 0) std::abort();
    g_live = g_server->publishLive(new LiveStream(fds[0]), QStringLiteral("video/mp4"), QStringLiteral("screen.mp4")).toUtf8();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1 || size > (64 << 10)) return 0;
    fuzznet::Pieces pieces(data[0]);
    QByteArray in(reinterpret_cast<const char *>(data) + 1, qsizetype(size - 1));
    in.replace("@F", g_file).replace("@E", g_empty).replace("@B", g_bytes).replace("@L", g_live);

    auto *tv = new QTcpSocket;
    tv->setProxy(QNetworkProxy::NoProxy);
    qint64 answered = 0;
    QByteArray answer;
    QObject::connect(tv, &QTcpSocket::readyRead, tv, [tv, &answered, &answer] {
        const QByteArray b = tv->readAll();
        answered += b.size();
        if (answer.size() < 4096) answer += b;
    });
    tv->connectToHost(QHostAddress(QHostAddress::LocalHost), g_server->port());
    fuzznet::pumpUntil([tv] { return tv->state() == QAbstractSocket::ConnectedState || tv->state() == QAbstractSocket::UnconnectedState; }, 5000);
    if (tv->state() != QAbstractSocket::ConnectedState) std::abort();

    qsizetype off = 0;
    while (off < in.size() && tv->state() == QAbstractSocket::ConnectedState) {
        const qsizetype n = qsizetype(pieces.next(size_t(in.size() - off)));
        tv->write(in.constData() + off, n);
        tv->flush();
        off += n;
        fuzznet::settle(2);
    }
    // The answer (a file comes as the socket drains), then the TV goes
    for (int quiet = 0, i = 0; i < 400 && quiet < 3 && tv->state() == QAbstractSocket::ConnectedState; ++i) {
        const qint64 before = answered;
        fuzznet::settle(1);
        quiet = answered == before ? quiet + 1 : 0;
    }
    fuzznet::show("the answer", answer);
    tv->abort();
    delete tv;
    fuzznet::settle(4);
    return 0;
}
