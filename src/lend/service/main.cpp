// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-lendd: lend this computer safely (../CONTRACT.md, lendd.h). Root,
// started by systemd before the sign-in screen (zirah-lend.service).
#include "lendd.h"
#include "system.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QMap>
#include <QSocketNotifier>

#include <csignal>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
int g_signalFd[2] = {-1, -1};
void onSignal(int) { const char c = 1; (void)!::write(g_signalFd[0], &c, 1); }
}

int main(int argc, char **argv)
{
    // polkit asks this (as polkitd) whether a borrower may open a stick: one
    // that came while it's lent, not the owner's (05-zirah-lend.rules)
    if (argc >= 2 && std::strcmp(argv[1], "--mountable") == 0) {
        const char *device = argc >= 3 ? argv[2] : "";
        const char *serial = argc >= 4 ? argv[3] : "";
        return lend::mountableCheck(QString::fromLocal8Bit(device), QString::fromLocal8Bit(serial));
    }
    // The kept things' copies, marked as the owner (copyThings)
    if (argc == 4 && std::strcmp(argv[1], "--mark-saved") == 0)
        return lend::markSaved(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]));
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-lendd"));
    if (::geteuid() != 0) {
        qCritical("zirah-lendd runs as root (zirah-lend.service).");
        return 3;
    }
    qDBusRegisterMetaType<QMap<QString, QString>>();
    ::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, g_signalFd);
    QSocketNotifier notifier(g_signalFd[1], QSocketNotifier::Read);
    QObject::connect(&notifier, &QSocketNotifier::activated, &app, [] {
        char c;
        (void)!::read(g_signalFd[1], &c, 1);
        QCoreApplication::quit();
    });
    std::signal(SIGTERM, onSignal);
    std::signal(SIGINT, onSignal);
    std::signal(SIGPIPE, SIG_IGN);

    lend::Service service;
    // What a cut left half done, before anyone can ask (the sign-in screen
    // waits for this service: Before=greetd.service)
    service.recover();
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.registerObject(QStringLiteral("/org/zirah/Lend"), &service,
                            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)
        || !bus.registerService(QStringLiteral("org.zirah.Lend"))) {
        qCritical("zirah-lendd: the bus name org.zirah.Lend isn’t free.");
        return 1;
    }
    return app.exec();
}
