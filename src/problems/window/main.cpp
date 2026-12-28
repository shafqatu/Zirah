// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-problems: Zirah's problem reports, the window (../CONTRACT.md).
//   zirah-problems --crash PID [--app ID] [--name NAME]   a crash's report, read before it goes
//   zirah-problems --oom PID --at MS [--app ID] [--name NAME]   an app Linux stopped for using all the memory
//   zirah-problems --log CURSOR                           one error or warning of the log (Console)
//   zirah-problems --check PATH                           Zirah Doctor's check of this computer (from the stick)
//   zirah-problems [--app ID] [--pid PID]                 a problem with an app, in your own words
//   zirah-problems --see ID                               a report kept on this computer
//   zirah-problems --waiting                              the reports waiting to go
//   zirah-problems --privacy | --how                      what is kept and why; how a report travels
// One window: a later start hands it its arguments (org.zirah.Problems on your bus).
#include "activation.h"
#include "fullframes.h"
#include "problemsapp.h"
#include "zirahapp.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

#include <cstdio>

int main(int argc, char *argv[])
{
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-problems"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    app.setApplicationDisplayName(QObject::tr("Report a problem"));
    app.setDesktopFileName(QStringLiteral("org.zirah.Problems"));
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));
    zirah::useActivationTokens();

    const QStringList args = app.arguments().mid(1);
    static const QStringList withValue{QStringLiteral("--crash"), QStringLiteral("--app"), QStringLiteral("--name"), QStringLiteral("--pid"), QStringLiteral("--see"),
                                         QStringLiteral("--oom"), QStringLiteral("--at"), QStringLiteral("--log"), QStringLiteral("--check")};
    static const QStringList alone{QStringLiteral("--waiting"), QStringLiteral("--privacy"), QStringLiteral("--how")};
    for (qsizetype i = 0; i < args.size(); ++i) {
        if (withValue.contains(args.at(i)) && i + 1 < args.size()) { ++i; continue; }
        if (alone.contains(args.at(i))) continue;
        std::fprintf(stderr, "usage: zirah-problems [--crash PID | --oom PID --at MS] [--app ID] [--name NAME] [--pid PID] | --log CURSOR | --check PATH | --see ID | --waiting | --privacy | --how\n");
        return 2;
    }

    const QString service = QStringLiteral("org.zirah.Problems"), path = QStringLiteral("/org/zirah/Problems");
    QDBusConnection bus = QDBusConnection::sessionBus();
    const bool lone = qEnvironmentVariableIsSet("ZIRAH_SNAPSHOT") || !bus.isConnected();
    if (!lone && bus.interface() && bus.interface()->isServiceRegistered(service)) {
        QDBusMessage m = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.zirah.Problems1"), QStringLiteral("Show"));
        m << args << qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
        if (bus.call(m, QDBus::Block, 3000).type() == QDBusMessage::ReplyMessage) return 0;
    }

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    ProblemsApp *problems = ProblemsApp::create(&engine, nullptr);
    problems->start(args);
    if (!lone) {
        bus.registerObject(path, problems, QDBusConnection::ExportScriptableSlots);
        bus.registerService(service);
    }
    engine.loadFromModule("Zirah.Problems", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
