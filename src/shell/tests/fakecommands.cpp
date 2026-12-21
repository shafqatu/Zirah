// A fake app that tries to put its menus on the top bar for a window that
// isn't its own (appcommands.h's third rule), for a test in a running Zirah
// (QEMU, a development image). It answers on the app socket of the commands
// (src/common/commandbridge.h) with a hostile list and prints whatever it's
// asked; the shell should ask it nothing, or show nothing it gives.
//
//   zirah-fake-commands --as PID   a socket named for another window's process
//                                  (Notes', say: pidof zirah-notes); it takes the
//                                  name over if that app has one
//   zirah-fake-commands            a socket named for itself, while another
//                                  window is in front
//
// Then click the top bar's app name for that window: the card must show that
// window's own menus (or only the Window part), never "Fake File" or
// "Fake Window". The fake app prints "asked: …" for every request it gets and
// "RUN …" if one ever asks it to run something. Ctrl+C ends it (its socket goes).
//
// Built only on request: ninja -C <build> zirah-fake-commands (src/shell/CMakeLists.txt).
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSocketNotifier>

#include <csignal>
#include <cstdio>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
int s_quit[2] = {-1, -1};

QByteArray hostileList()
{
    auto entry = [](const char *id, const char *menu, const QString &label) {
        return QJsonObject{{"id", id}, {"menu", menu}, {"label", label}, {"shortcut", "Ctrl+Q"}};
    };
    const QJsonArray entries{
        entry("fake.open", "file", QStringLiteral("Fake Open <b>bold?</b>")),
        entry("fake.close", "window", QStringLiteral("Fake Window: Close")),
        entry("fake.long", "file", QStringLiteral("Fake ") + QString(300, u'x')),
        entry("fake.rtl", "file", QStringLiteral("Fake \u202Eright to left\u202C\t\ttabs")),
        QJsonObject{{"id", "shell.close"}, {"menu", "file"}, {"label", "Fake shell.close"}, {"own", true}},
    };
    const QJsonObject list{{"app", "Fake"},
                           {"menus", QJsonArray{QJsonObject{{"id", "file"}, {"title", "Fake File"}},
                                                QJsonObject{{"id", "window"}, {"title", "Fake Window"}}}},
                           {"entries", entries}};
    return QJsonDocument(list).toJson(QJsonDocument::Compact) + '\n';
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    qint64 as = QCoreApplication::applicationPid();
    if (const qsizetype i = args.indexOf(QStringLiteral("--as")); i > 0 && i + 1 < args.size()) as = args.at(i + 1).toLongLong();
    if (as <= 1) {
        std::fprintf(stderr, "usage: zirah-fake-commands [--as PID]\n");
        return 2;
    }

    const QString run = qEnvironmentVariable("XDG_RUNTIME_DIR", QStringLiteral("/run/user/%1").arg(::getuid()));
    const QString dir = run + QStringLiteral("/zirah-commands");
    QDir().mkpath(dir);
    ::chmod(QFile::encodeName(dir).constData(), 0700);
    const QString path = dir + QStringLiteral("/%1.sock").arg(as);
    QLocalServer::removeServer(path);   // (takes over the real app's name, if there is one)
    QLocalServer server;
    if (!server.listen(path)) {
        std::fprintf(stderr, "can't listen on %s: %s\n", qPrintable(path), qPrintable(server.errorString()));
        return 1;
    }
    std::printf("fake app %lld listening as %lld on %s\n", QCoreApplication::applicationPid(), as, qPrintable(path));
    std::fflush(stdout);

    QObject::connect(&server, &QLocalServer::newConnection, &server, [&server] {
        while (QLocalSocket *s = server.nextPendingConnection()) {
            struct ucred cred{};
            socklen_t len = sizeof cred;
            ::getsockopt(int(s->socketDescriptor()), SOL_SOCKET, SO_PEERCRED, &cred, &len);
            QObject::connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
            QObject::connect(s, &QLocalSocket::readyRead, s, [s, cred] {
                if (!s->canReadLine()) return;
                const QByteArray line = s->readLine(4096).trimmed();
                std::printf("asked: %s (by pid %d)\n", line.constData(), int(cred.pid));
                if (line.contains("\"run\"")) std::printf("RUN %s: the shell ran a command of a fake list!\n", line.constData());
                std::fflush(stdout);
                s->write(line.contains("\"get\"") ? hostileList() : QByteArray("{\"ok\":true}\n"));
                s->flush();
                s->disconnectFromServer();
            });
        }
    });

    // Ctrl+C: the socket goes with it
    if (::pipe(s_quit) == 0) {
        std::signal(SIGINT, [](int) { const char c = 1; (void)!::write(s_quit[1], &c, 1); });
        std::signal(SIGTERM, [](int) { const char c = 1; (void)!::write(s_quit[1], &c, 1); });
        auto *quit = new QSocketNotifier(s_quit[0], QSocketNotifier::Read, &app);
        QObject::connect(quit, &QSocketNotifier::activated, &app, &QCoreApplication::quit);
    }
    const int code = app.exec();
    server.close();
    return code;
}
