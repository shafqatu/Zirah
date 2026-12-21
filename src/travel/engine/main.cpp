// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-travel-engine: travel mode, window or not (engine.h, ../CONTRACT.md).
//   (nothing)   org.zirah.Travel on the session bus
//   --sign-in   at sign-in while there's a trip: tells the one above, and leaves
#include "engine.h"

#include "../../capture/trust.hpp"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>

#include <QSocketNotifier>

#include <csignal>
#include <fcntl.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    // (Not "undumpable": the keyring couldn't tell then that it's this program asking. No core
    // dumps: the unit's LimitCORE. Attaching to it: ptrace_scope.)
    ::signal(SIGPIPE, SIG_IGN);
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-travel-engine"));
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (app.arguments().contains(QStringLiteral("--sign-in"))) {
        const QDBusMessage r = bus.call(QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Travel"), QStringLiteral("/org/zirah/Travel"), QStringLiteral("org.zirah.Travel1"),
                                                                       QStringLiteral("SignIn")), QDBus::Block, 30000);
        return r.type() == QDBusMessage::ErrorMessage;
    }
    // Recognised after an add-on has joined /usr too (src/capture/trust.hpp)
    for (const char *p : {"/usr/bin/zirah-travel", "/usr/bin/zirah-control-panel"}) zirah_trust::remember_system_file(p);
    Engine engine;
    if (!bus.registerObject(QStringLiteral("/org/zirah/Travel"), &engine, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)
        || !bus.registerService(QStringLiteral("org.zirah.Travel"))) {
        qWarning("zirah-travel-engine: the session bus: %s", qPrintable(bus.lastError().message()));
        return 1;
    }
    // Ended with the session: what programs wrote as they closed is looked at once more (~Engine)
    int ends[2] = {-1, -1};
    if (::pipe2(ends, O_CLOEXEC | O_NONBLOCK) == 0) {
        static int to = ends[1];
        auto *ended = new QSocketNotifier(ends[0], QSocketNotifier::Read, &app);
        QObject::connect(ended, &QSocketNotifier::activated, &app, &QCoreApplication::quit);
        for (int s : {SIGTERM, SIGINT, SIGHUP}) ::signal(s, [](int) { const char c = 1; (void)!::write(to, &c, 1); });
    }
    return app.exec();
}
