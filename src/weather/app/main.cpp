// zirah-weather: Zirah Weather. Today, the next 24 hours, nine days, rain
// and wind, official warnings, for places from the list on this computer.
// Forecasts from MET Norway (CC BY 4.0); this window never goes online itself
// (zirah-weather-fetch does, behind its walls).
//
//   zirah-weather                  the window (one per session)
//   zirah-weather --page PAGE      today, week, rain, warning, add, settings
//   zirah-weather --demo WHAT      a page or state, for pictures (see Main.qml's demo())
//
// Session bus: org.zirah.Weather /org/zirah/Weather, interface org.zirah.Weather: Show(s page)
#include "appactivation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "weatherapp.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QTimer>

#include <cstdio>

class WeatherBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Weather")
  public:
    QObject *window = nullptr;
  public slots:
    void Show(const QString &page)
    {
        if (!window) return;
        if (!page.isEmpty()) QMetaObject::invokeMethod(window, "showPage", Q_ARG(QVariant, page));
        QMetaObject::invokeMethod(window, "bringForward");
    }
};

int main(int argc, char *argv[])
{
    const bool noDisplay = qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM");
    if (noDisplay) qputenv("QT_QPA_PLATFORM", "offscreen");
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-weather");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Zirah Weather"));
    app.setDesktopFileName("org.zirah.Weather");
    QIcon::setFallbackThemeName("Adwaita");

    QCommandLineParser parser;
    parser.setApplicationDescription("The weather for your places, from MET Norway");
    parser.addHelpOption();
    parser.addOptions({{"page", "Open this page: today, week, rain, warning, add, settings", "page"},
                       {"demo", "A page or state, for pictures", "what"}});
    parser.process(app);
    const QString page = parser.value("page");

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered("org.zirah.Weather")) {
        zirah::activateRunning("org.zirah.Weather", "/org/zirah/Weather");
        QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Weather", "/org/zirah/Weather", "org.zirah.Weather", "Show");
        m.setArguments({page});
        bus.call(m, QDBus::Block, 3000);
        return 0;
    }
    if (noDisplay) {
        std::fprintf(stderr, "zirah-weather: no display; start it in a Zirah session\n");
        return 1;
    }

    WeatherApp::instance();
    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.loadFromModule("Zirah.Weather", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    QObject *win = engine.rootObjects().first();
    if (!page.isEmpty()) QMetaObject::invokeMethod(win, "showPage", Q_ARG(QVariant, page));
    if (const QString demo = parser.value("demo"); !demo.isEmpty())
        QTimer::singleShot(300, win, [win, demo] { QMetaObject::invokeMethod(win, "demo", Q_ARG(QVariant, demo)); });
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();

    WeatherBus object;
    object.window = win;
    if (bus.isConnected()) {
        new zirah::AppActivation(&object);
        bus.registerObject("/org/zirah/Weather", &object, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAdaptors);
        bus.registerService("org.zirah.Weather");
    }
    return app.exec();
}

#include "main.moc"
