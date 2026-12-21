// zirah-task-manager: what runs on this computer, how busy it is, and the
// system's services. One window per session.
#include "appactivation.h"
#include "zirahapp.h"
#include "fullframes.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>

int main(int argc, char *argv[])
{
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-task-manager");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Task Manager"));
    app.setDesktopFileName("org.zirah.TaskManager");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QDBusConnection bus = QDBusConnection::sessionBus();
    // Already open: that window comes forward with this start's token (src/common/appactivation.h)
    if (bus.isConnected() && !zirah::claimOrActivate("org.zirah.TaskManager", "/org/zirah/TaskManager")) return 0;

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.loadFromModule("Zirah.TaskManager", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
