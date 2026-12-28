// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-chatd: Zirah Chat's service (chatd.h, ../README.md).
//
//   zirah-chatd            the service (started by D-Bus or systemd)
//   zirah-chatd --login    at login: starts the service only when there's a chat profile
#include "chatd.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>

#include <csignal>
#include <unistd.h>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-chatd"));
    std::signal(SIGPIPE, SIG_IGN);
    if (app.arguments().contains(QStringLiteral("--login"))) {
        if (!chat::Service::hasProfile()) return 0;   // Chat never set up: nothing runs
        QDBusConnection::sessionBus().interface()->startService(QStringLiteral("org.zirah.ChatService"));
        return 0;
    }
    chat::Service service;
    // Started by its socket (zirah-chat.socket): systemd hands it over as fd 3
    qintptr adopted = -1;
    if (qgetenv("LISTEN_PID").toLongLong() == qint64(::getpid()) && qgetenv("LISTEN_FDS").toInt() >= 1) adopted = 3;
    qunsetenv("LISTEN_PID");
    qunsetenv("LISTEN_FDS");
    qunsetenv("LISTEN_FDNAMES");
    const QString why = service.start(adopted);
    if (!why.isEmpty()) {
        qWarning("zirah-chatd: %s", qPrintable(why));
        return 1;
    }
    // The bus name last: whoever started us by it finds the socket ready
    QDBusConnection::sessionBus().registerService(QStringLiteral("org.zirah.ChatService"));
    return app.exec();
}
