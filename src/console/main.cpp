// zirah-console: the system's logs in plain words, and crash reports.
#include "appactivation.h"
#include "zirahapp.h"
#include "fullframes.h"

#include <QDBusConnection>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

int main(int argc, char *argv[])
{
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-console");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Console"));
    app.setDesktopFileName("org.zirah.Console");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QDBusConnection bus = QDBusConnection::sessionBus();
    // Already open: that window comes forward with this start's token (src/common/appactivation.h)
    if (bus.isConnected() && !zirah::claimOrActivate("org.zirah.Console", "/org/zirah/Console")) return 0;

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.loadFromModule("Zirah.Console", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
