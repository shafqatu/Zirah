// zirah-disk-usage (Disks): what fills the disk, ways to free space, and its parts.
// --parts [/dev/DISK] opens on the Parts tab.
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
    app.setApplicationName("zirah-disk-usage");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Disks"));
    app.setDesktopFileName("org.zirah.DiskUsage");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QDBusConnection bus = QDBusConnection::sessionBus();
    // Already open: that window comes forward with this start's token (src/common/appactivation.h)
    if (bus.isConnected() && !zirah::claimOrActivate("org.zirah.DiskUsage", "/org/zirah/DiskUsage")) return 0;

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    // --parts [/dev/DISK]: open on the Parts tab, at that disk
    const QStringList args = app.arguments();
    const int partsAt = args.indexOf(QStringLiteral("--parts"));
    QVariantMap initial{{QStringLiteral("tab"), partsAt > 0 ? QStringLiteral("parts") : QStringLiteral("space")}};
    if (partsAt > 0 && partsAt + 1 < args.size() && args.at(partsAt + 1).startsWith(QLatin1String("/dev/")))
        initial.insert(QStringLiteral("partsPath"), args.at(partsAt + 1));
    engine.setInitialProperties(initial);
    engine.loadFromModule("Zirah.DiskUsage", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
