// zirah-clocks-agent: keeps and rings the person's alarms and timers (see
// agent.h). Started with the session (zirah-clocks-agent.service) and kept
// running, so alarms ring while Zirah Clocks is closed; behind zirah-seal's
// walls (spec "clocks": no network, no screen, no session or system bus; its
// socket's folder and PipeWire's sockets only).
#include "agent.h"
#include "clockswire.h"
#include "seal.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QLocalSocket>
#include <cstdio>
#include <cstring>

// zirah-clocks-agent --ask '{"op":"state"}': one request to the running
// agent, its answer on stdout (tests and the image's checks; not sealed: it
// only talks to the socket)
static int ask(const char *json)
{
    QJsonParseError err;
    QJsonObject req = QJsonDocument::fromJson(QByteArray(json), &err).object();
    if (err.error != QJsonParseError::NoError) { std::fprintf(stderr, "not JSON: %s\n", qPrintable(err.errorString())); return 2; }
    req.insert("id", 1);
    QLocalSocket s;
    s.connectToServer(clocks::socketPath());
    if (!s.waitForConnected(3000)) { std::fprintf(stderr, "no agent at %s\n", qPrintable(clocks::socketPath())); return 1; }
    s.write(clocks::frame(req));
    s.waitForBytesWritten(3000);
    QByteArray buf;
    QJsonObject answer;
    bool got = false;
    while (!got && s.waitForReadyRead(5000)) {
        buf += s.readAll();
        clocks::takeFrames(buf, [&](const QJsonObject &o) { if (o.value("id").toInt() == 1) { answer = o; got = true; } });
    }
    std::printf("%s\n", QJsonDocument(answer).toJson(QJsonDocument::Indented).constData());
    return got && !answer.contains("error") ? 0 : 1;
}

int main(int argc, char *argv[])
{
    if (argc == 3 && std::strcmp(argv[1], "--ask") == 0) {
        QCoreApplication app(argc, argv);
        return ask(argv[2]);
    }
    zirah::seal("clocks", argc, argv);
    QCoreApplication app(argc, argv);
    app.setApplicationName("zirah-clocks-agent");
    app.setOrganizationName("Zirah");
    Agent agent;
    if (!agent.listen()) {
        std::fprintf(stderr, "zirah-clocks-agent: another one runs already, or the socket can't be made\n");
        return 0;
    }
    return app.exec();
}
