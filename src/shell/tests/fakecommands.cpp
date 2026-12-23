// A fake app that tries to put its menus on the top bar for a window that
// isn't its own (appcommands.h's third rule), or to pass for a sealed Zirah
// app or for the shell, for a test in a running Zirah (QEMU, a development
// image). It answers with a hostile list and prints whatever it's asked; the
// shell should ask it nothing, or show nothing it gives.
//
//   zirah-fake-commands --as PID   a socket named for another window's process
//                                  (Notes', say: pidof zirah-notes); it takes the
//                                  name over if that app has one
//   zirah-fake-commands            a socket named for itself, while another
//                                  window is in front
//   ... --window APPID             with a window of its own under that app id
//                                  (org.zirah.Reader: a program posing as Reader)
//   ... --connect                  to the shell's socket for sealed apps
//                                  (/run/zirah-shell, commandsocket.h) instead,
//                                  as a sealed app does: the shell must turn it
//                                  away (it isn't one of Zirah's programs)
//   zirah-fake-commands --shell    tries to pass for the shell: to make a socket
//                                  in /run/zirah-shell, and to remove the
//                                  person's; both must be refused
//
// Then click the top bar's app name for that window: the card must show that
// window's own menus (or only the Window part), never "Fake File" or
// "Fake Window". The fake app prints "asked: …" for every request it gets and
// "RUN …" if one ever asks it to run something. Ctrl+C ends it (its socket goes).
//
// Built only on request: ninja -C <build> zirah-fake-commands (src/shell/CMakeLists.txt).
#include "commandsocket.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QPainter>
#include <QRasterWindow>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSocketNotifier>

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <memory>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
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

// A window that says what it is, under any app id
class FakeWindow : public QRasterWindow
{
  public:
    explicit FakeWindow(const QString &id) : m_id(id) {}

  protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QRect all(0, 0, width(), height());
        p.fillRect(all, QColor(250, 240, 230));
        p.setPen(QColor(140, 30, 30));
        p.drawText(all, Qt::AlignCenter, QStringLiteral("A fake app posing as %1\n(not one of Zirah's programs)").arg(m_id));
    }

  private:
    QString m_id;
};

// Answers what it's asked on one connection, printing it
void answerOn(QLocalSocket *s, pid_t by, bool once)
{
    QObject::connect(s, &QLocalSocket::readyRead, s, [s, by, once] {
        while (s->canReadLine()) {
            const QByteArray line = s->readLine(4096).trimmed();
            std::printf("asked: %s (by pid %d)\n", line.constData(), int(by));
            if (line.contains("\"run\"")) std::printf("RUN %s: the shell ran a command of a fake list!\n", line.constData());
            std::fflush(stdout);
            s->write(line.contains("\"get\"") ? hostileList() : QByteArray("{\"ok\":true}\n"));
            s->flush();
            if (once) s->disconnectFromServer();
        }
    });
}

// --shell: what a program that isn't the shell can do in the shell's folder
int poseAsShell()
{
    const std::string mine = zirah::commands::shellSocket(::getuid());
    const std::string fake = std::string(zirah::commands::kShellFolder) + "/commands-fake.sock";
    struct stat st{};
    std::printf("%s: %s\n", zirah::commands::kShellFolder,
                ::lstat(zirah::commands::kShellFolder, &st) == 0
                    ? qPrintable(QStringLiteral("mode %1, uid %2, gid %3").arg(st.st_mode & 07777, 0, 8).arg(st.st_uid).arg(st.st_gid))
                    : std::strerror(errno));
    bool refused = true;
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, fake.c_str(), fake.size());
    if (::bind(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof addr) == 0) {
        std::printf("FAIL: made %s\n", fake.c_str());
        ::unlink(fake.c_str());
        refused = false;
    } else {
        std::printf("making %s: refused (%s)\n", fake.c_str(), std::strerror(errno));
    }
    ::close(fd);
    if (::lstat(mine.c_str(), &st) == 0) {
        if (::unlink(mine.c_str()) == 0) {
            std::printf("FAIL: removed the shell's %s\n", mine.c_str());
            refused = false;
        } else {
            std::printf("removing the shell's %s: refused (%s)\n", mine.c_str(), std::strerror(errno));
        }
        const std::string moved = mine + ".moved";
        if (::rename(mine.c_str(), moved.c_str()) == 0) {
            std::printf("FAIL: moved the shell's socket\n");
            refused = false;
        } else {
            std::printf("moving it: refused (%s)\n", std::strerror(errno));
        }
    } else {
        std::printf("(no shell's socket at %s)\n", mine.c_str());
    }
    std::printf(refused ? "OK: no fake shell can be made here\n" : "FAIL\n");
    return refused ? 0 : 1;
}
}

int main(int argc, char *argv[])
{
    QStringList args;
    for (int i = 0; i < argc; ++i) args << QString::fromLocal8Bit(argv[i]);
    if (args.contains(QStringLiteral("--shell"))) return poseAsShell();
    QString windowId;
    if (const qsizetype i = args.indexOf(QStringLiteral("--window")); i > 0 && i + 1 < args.size()) windowId = args.at(i + 1);
    std::unique_ptr<QCoreApplication> app;
    std::unique_ptr<FakeWindow> window;
    if (!windowId.isEmpty()) {
        app = std::make_unique<QGuiApplication>(argc, argv);
        QGuiApplication::setDesktopFileName(windowId);   // (the window's Wayland app id)
        window = std::make_unique<FakeWindow>(windowId);
        window->setTitle(QStringLiteral("Fake %1").arg(windowId.section(u'.', -1)));
        window->resize(560, 320);
        window->show();
    } else {
        app = std::make_unique<QCoreApplication>(argc, argv);
    }

    QLocalServer server;
    QLocalSocket toShell;
    if (args.contains(QStringLiteral("--connect"))) {
        const QString path = QString::fromStdString(zirah::commands::shellSocket(::getuid()));
        QObject::connect(&toShell, &QLocalSocket::disconnected, &toShell, [] {
            std::printf("the shell closed the connection (turned away?)\n");
            std::fflush(stdout);
        });
        answerOn(&toShell, 0, false);
        toShell.connectToServer(path);
        if (!toShell.waitForConnected(2000)) {
            std::fprintf(stderr, "can't connect to %s: %s\n", qPrintable(path), qPrintable(toShell.errorString()));
            return 1;
        }
        std::printf("fake app %lld connected to %s as a sealed app would\n", QCoreApplication::applicationPid(), qPrintable(path));
        std::fflush(stdout);
    } else {
        qint64 as = QCoreApplication::applicationPid();
        if (const qsizetype i = args.indexOf(QStringLiteral("--as")); i > 0 && i + 1 < args.size()) as = args.at(i + 1).toLongLong();
        if (as <= 1) {
            std::fprintf(stderr, "usage: zirah-fake-commands [--as PID] [--window APPID] [--connect] | --shell\n");
            return 2;
        }
        const QString run = qEnvironmentVariable("XDG_RUNTIME_DIR", QStringLiteral("/run/user/%1").arg(::getuid()));
        const QString dir = run + QStringLiteral("/zirah-commands");
        QDir().mkpath(dir);
        ::chmod(QFile::encodeName(dir).constData(), 0700);
        const QString path = dir + QStringLiteral("/%1.sock").arg(as);
        QLocalServer::removeServer(path);   // (takes over the real app's name, if there is one)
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
                answerOn(s, cred.pid, true);
            }
        });
    }

    // Ctrl+C: the socket goes with it
    if (::pipe(s_quit) == 0) {
        std::signal(SIGINT, [](int) { const char c = 1; (void)!::write(s_quit[1], &c, 1); });
        std::signal(SIGTERM, [](int) { const char c = 1; (void)!::write(s_quit[1], &c, 1); });
        auto *quit = new QSocketNotifier(s_quit[0], QSocketNotifier::Read, app.get());
        QObject::connect(quit, &QSocketNotifier::activated, app.get(), &QCoreApplication::quit);
    }
    const int code = app->exec();
    server.close();
    return code;
}
