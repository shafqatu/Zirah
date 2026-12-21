// zirah-network-monitor: Network Monitor. Which apps use the network, how
// fast and how much, and a map of where they went; an app's sites with the
// company and country behind each; blocklists; Quiet mode and what waits in
// Decide later. Everything comes from Zirah's security service on the
// system bus (org.zirah.Security); this app never goes online itself.
//
//   zirah-network-monitor                         the window (one per session)
//   zirah-network-monitor --app app:firefox-esr   open at an app's sites
//   zirah-network-monitor --app app:firefox-esr --site fonts.gstatic.com
//                                                  … with "What is this?" open (for pictures of it)
//   zirah-network-monitor --range today           now, today or month
//   ZIRAH_NETMON_SAMPLE=sample.json zirah-network-monitor   made-up data (see networkdata.h)
#include "appactivation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "networkdata.h"
#include "themeicon.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>

// org.zirah.NetworkMonitor on the session bus: Show("app:…") from another start
// (the top bar's network meter, a prompt's "Open Network Monitor").
class NetworkMonitorBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.NetworkMonitor")
  public slots:
    void Show(const QString &appKey) { NetworkData::instance()->requestShow(appKey); }
};

int main(int argc, char *argv[])
{
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-network-monitor");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Network Monitor"));
    app.setDesktopFileName("org.zirah.NetworkMonitor");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QCommandLineParser parser;
    parser.setApplicationDescription("Which apps use the network, and where to");
    parser.addHelpOption();
    const QCommandLineOption appOption("app", "Open at this app's sites (its key, such as app:firefox-esr or system)", "key");
    const QCommandLineOption siteOption("site", "Also open \"What is this?\" for this site of the app", "host");
    const QCommandLineOption rangeOption("range", "now, today or month", "range");
    parser.addOptions({appOption, siteOption, rangeOption});
    parser.process(app);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered("org.zirah.NetworkMonitor")) {
        // The token from the person's click brings the open window forward
        zirah::activateRunning("org.zirah.NetworkMonitor", "/org/zirah/NetworkMonitor");
        QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.NetworkMonitor", "/org/zirah/NetworkMonitor",
                                                        "org.zirah.NetworkMonitor", "Show");
        m.setArguments({parser.value(appOption)});
        bus.call(m, QDBus::Block, 3000);
        return 0;
    }

    NetworkData *data = NetworkData::instance();
    if (parser.isSet(rangeOption)) data->setRange(parser.value(rangeOption));
    data->setSelected(parser.value(appOption));
    data->setStartSite(parser.value(siteOption));

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider("themeicon", new zirah::ThemeIconProvider);
    engine.loadFromModule("Zirah.NetworkMonitor", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();

    NetworkMonitorBus object;
    if (bus.isConnected()) {
        new zirah::AppActivation(&object);   // org.freedesktop.Application: a second start's token
        bus.registerObject("/org/zirah/NetworkMonitor", &object, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAdaptors);
        bus.registerService("org.zirah.NetworkMonitor");
    }
    return app.exec();
}

#include "main.moc"
