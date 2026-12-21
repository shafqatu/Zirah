// zirah-clouds-ask: one question to zirah-clouds, its answer printed (tests, and
// the image's checks). Not for people: the apps ask for them.
//
//   zirah-clouds-ask '{"op": "state"}'
//   zirah-clouds-ask '{"op": "addWebdav", "url": "…", "user": "…", "password": "…"}'
//   zirah-clouds-ask --watch                                       (print pushes)
#include "cloudswire.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QLocalSocket>

#include <cstdio>
#include <cstring>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    bool watch = false;
    QByteArray request;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--watch") == 0) watch = true;
        else request = argv[i];
    }
    QJsonObject req = watch ? QJsonObject{{"op", "watch"}} : QJsonDocument::fromJson(request).object();
    if (req.isEmpty()) {
        std::fprintf(stderr, "usage: zirah-clouds-ask '{\"op\": …}' | --watch\n");
        return 2;
    }
    req["id"] = 7;
    QLocalSocket s;
    s.connectToServer(clouds::socketPath());
    if (!s.waitForConnected(3000)) {
        std::fprintf(stderr, "zirah-clouds-ask: no service (%s)\n", qPrintable(s.errorString()));
        return 1;
    }
    s.write(clouds::frame(req));
    s.flush();
    QByteArray buf;
    bool done = false;
    while (!done && s.waitForReadyRead(watch ? -1 : 600000)) {
        buf += s.readAll();
        clouds::takeFrames(buf, [&](const QJsonObject &o) {
            std::printf("%s\n", QJsonDocument(o).toJson(QJsonDocument::Indented).constData());
            std::fflush(stdout);
            if (!watch && o.value("id").toInt() == 7) done = true;
        });
    }
    return done || watch ? 0 : 1;
}
