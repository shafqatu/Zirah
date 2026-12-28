// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-ludo: Ludo at one computer, or with people on the same network (other
// Zirah computers, phones and any browser), the computer at three levels.
//   zirah-ludo                 the window
//   zirah-ludo --demo VIEW     a made-up game for pictures and tests, nothing
//                              opened on the network: new | room | join | play |
//                              drop | rules | won
#include "appactivation.h"
#include "fullframes.h"
#include "zirahapp.h"

#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

int main(int argc, char *argv[])
{
    // PulseAudio's client library (Qt's sounds) wants a cookie and said at
    // every start that it found none, ~/.config/pulse being refused
    // (zirah.ludo). PipeWire doesn't look at it: it keeps one of its own in
    // Ludo's folder, made the first time.
    if (!qEnvironmentVariableIsSet("PULSE_COOKIE")) {
        const QString dir = QDir::homePath() + QStringLiteral("/.local/share/zirah/ludo");
        if (QDir().mkpath(dir)) {
            QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
            qputenv("PULSE_COOKIE", QFile::encodeName(dir + QStringLiteral("/pulse-cookie")));
        }
    }
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-ludo");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Ludo"));
    app.setDesktopFileName("org.zirah.Ludo");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QString demo;
    const QStringList args = app.arguments();
    if (const int at = args.indexOf(QStringLiteral("--demo")); at > 0 && at + 1 < args.size()) demo = args.at(at + 1);

    QDBusConnection bus = QDBusConnection::sessionBus();
    // Already open: that window comes forward (a demo is its own window)
    if (demo.isEmpty() && bus.isConnected() && !zirah::claimOrActivate("org.zirah.Ludo", "/org/zirah/Ludo")) return 0;

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.setInitialProperties({{QStringLiteral("demo"), demo}});
    engine.loadFromModule("Zirah.Ludo", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
