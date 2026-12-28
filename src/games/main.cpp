// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-games (/usr/libexec): the person's game service (service.h).
#include "gamemode.h"
#include "service.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>

#include <csignal>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-games"));
    std::signal(SIGPIPE, SIG_IGN);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qWarning("zirah-games: no session bus");
        return 1;
    }
    zirah::games::Service service;
    if (!bus.registerObject(QStringLiteral("/org/zirah/Games"), &service, QDBusConnection::ExportScriptableContents)
        || !bus.registerService(QStringLiteral("org.zirah.Games"))) {
        qWarning("zirah-games: org.zirah.Games is taken");
        return 1;
    }
    // Games that ask for game mode themselves (and the portal for Flatpak's)
    QObject holder;
    new zirah::games::GameModeAdaptor(&holder, &service);
    if (!bus.registerObject(QStringLiteral("/com/feralinteractive/GameMode"), &holder)
        || !bus.registerService(QStringLiteral("com.feralinteractive.GameMode")))
        qWarning("zirah-games: GameMode's name is taken; games asking for game mode go to that one");
    service.start();
    return app.exec();
}
