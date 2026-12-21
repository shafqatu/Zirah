// zirah-clocks: Zirah Clocks. Alarms (that ring over Do Not Disturb and the
// lock screen and wake the computer from sleep), timers, a stopwatch with
// laps, world clocks. The window only shows and changes them: the agent
// (zirah-clocks-agent) keeps and rings them while the window is closed.
//
//   zirah-clocks                    the window (one per session)
//   zirah-clocks --page PAGE        alarms, timers, stopwatch, world, wake, new-alarm, new-timer
//   zirah-clocks --demo WHAT        with the sample, for pictures (ZIRAH_CLOCKS_SAMPLE=1)
//
// Session bus: org.zirah.Clocks /org/zirah/Clocks, interface org.zirah.Clocks: Show(s page)
#include "appactivation.h"
#include "clocksapp.h"
#include "zirahapp.h"
#include "fullframes.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QTimer>

#include <cstdio>

class ClocksBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Clocks")
  public:
    QObject *window = nullptr;
  public slots:
    void Show(const QString &page)
    {
        if (!window) return;
        QMetaObject::invokeMethod(window, "showPage", Q_ARG(QVariant, page));
        QMetaObject::invokeMethod(window, "bringForward");
    }
};

int main(int argc, char *argv[])
{
    const bool noDisplay = qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM");
    if (noDisplay) qputenv("QT_QPA_PLATFORM", "offscreen");
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-clocks");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Zirah Clocks"));
    app.setDesktopFileName("org.zirah.Clocks");
    QIcon::setFallbackThemeName("Adwaita");

    QCommandLineParser parser;
    parser.setApplicationDescription("Alarms, timers, a stopwatch and world clocks");
    parser.addHelpOption();
    parser.addOptions({{"page", "Open this page", "page"}, {"demo", "With the sample: pictures of a state", "what"}});
    parser.process(app);
    const QString page = parser.value("page");

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered("org.zirah.Clocks")) {
        zirah::activateRunning("org.zirah.Clocks", "/org/zirah/Clocks");
        QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Clocks", "/org/zirah/Clocks", "org.zirah.Clocks", "Show");
        m.setArguments({page});
        bus.call(m, QDBus::Block, 3000);
        return 0;
    }
    if (noDisplay) {
        std::fprintf(stderr, "zirah-clocks: no display; start it in a Zirah session\n");
        return 1;
    }

    ClocksApp::instance();
    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.loadFromModule("Zirah.Clocks", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    QObject *win = engine.rootObjects().first();
    if (!page.isEmpty()) QMetaObject::invokeMethod(win, "showPage", Q_ARG(QVariant, page));
    if (const QString demo = parser.value("demo"); !demo.isEmpty() && ClocksApp::instance()->sample())
        QTimer::singleShot(300, win, [win, demo] { QMetaObject::invokeMethod(win, "demo", Q_ARG(QVariant, demo)); });
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();

    ClocksBus object;
    object.window = win;
    if (bus.isConnected()) {
        new zirah::AppActivation(&object);
        bus.registerObject("/org/zirah/Clocks", &object, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAdaptors);
        bus.registerService("org.zirah.Clocks");
    }
    return app.exec();
}

#include "main.moc"
