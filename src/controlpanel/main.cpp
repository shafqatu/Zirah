// zirah-control-panel: Zirah's settings, in one window.
// One window per session: starting it again (from the launcher, or with
// --page from the shell's quick settings) shows the running one instead.
#include "appactivation.h"
#include "activation.h"
#include "cpapp.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "pimclient.h"
#include "cloudsclient.h"
#include "versionsclient.h"
#include "themeicon.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>

// org.zirah.ControlPanel on the session bus: ShowPage("fonts")
class ControlPanelBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.ControlPanel")
  public slots:
    void ShowPage(const QString &page) { ControlPanelApp::instance()->requestPage(page); }
};

int main(int argc, char *argv[])
{
    zirah::prepareRendering();
    // Without a display (a terminal over SSH) this start can still hand the
    // page to a running Control Panel; it just can't open a window itself.
    const bool noDisplay = qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM");
    if (noDisplay) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-control-panel");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Control Panel"));
    app.setDesktopFileName("org.zirah.ControlPanel");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");
    // Apps it opens (Nearby Share, Task Manager …) come forward
    zirah::useActivationTokens();

    QCommandLineParser parser;
    parser.setApplicationDescription("Zirah's settings");
    parser.addHelpOption();
    QCommandLineOption pageOpt("page", "Open at a page (appearance, fonts, env, hardware, drivers, security, software, displays, about…)", "page");
    parser.addOption(pageOpt);
    parser.process(app);
    const QString page = parser.value(pageOpt);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered("org.zirah.ControlPanel")) {
        // The token from the person's click brings the open window forward
        zirah::activateRunning("org.zirah.ControlPanel", "/org/zirah/ControlPanel");
        QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.ControlPanel", "/org/zirah/ControlPanel",
                                                        "org.zirah.ControlPanel", "ShowPage");
        m.setArguments({page});
        bus.call(m, QDBus::Block, 3000);
        return 0;
    }

    if (noDisplay) {
        qWarning("zirah-control-panel: no Wayland display; start it inside a Zirah session");
        return 1;
    }
    ControlPanelApp::setStartPage(page);
    QQmlApplicationEngine engine;
    // Apps' own icons (Security Center's list of apps)
    engine.addImageProvider("themeicon", new zirah::ThemeIconProvider);
    zirah::registerAppTypes(engine);
    // Accounts: Zirah's calendars and contacts service (zirah-pim), over its socket
    registerPim(engine, true);
    registerClouds(engine);   // Accounts' Files part: cloud drives (src/clouds)
    registerVersions(engine); // Backup's older versions card (src/versions)
    engine.loadFromModule("Zirah.ControlPanel", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    // Pictures of a whole page (with ZIRAH_SNAPSHOT, offscreen): a taller
    // window than fits on a screen, ZIRAH_CP_SIZE=1100x2000
    if (const QString size = qEnvironmentVariable("ZIRAH_CP_SIZE"); !size.isEmpty() && !qEnvironmentVariableIsEmpty("ZIRAH_SNAPSHOT")) {
        auto *w = qobject_cast<QWindow *>(engine.rootObjects().first());
        const int wide = size.section(u'x', 0, 0).toInt(), tall = size.section(u'x', 1, 1).toInt();
        if (w && wide >= 760 && tall >= 480) w->resize(wide, tall);
    }
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();

    ControlPanelBus object;
    if (bus.isConnected()) {
        new zirah::AppActivation(&object);   // org.freedesktop.Application: a second start's token
        bus.registerObject("/org/zirah/ControlPanel", &object, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAdaptors);
        bus.registerService("org.zirah.ControlPanel");
    }
    return app.exec();
}

#include "main.moc"
