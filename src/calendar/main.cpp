// zirah-calendar: Zirah Calendar. Every calendar of every account (Google,
// Microsoft 365, CalDAV servers, web calendars, this computer, birthdays and
// holidays) in one week, month, day or agenda, from Zirah's calendars and
// contacts service (zirah-pim, src/pim).
//
//   zirah-calendar                        the window (one per session)
//   zirah-calendar --new                  … with a new event
//   zirah-calendar --date 2026-12-08      … on that day
//   zirah-calendar --event CAL|UID|RID    … with that event open (the shell's reminders)
//   zirah-calendar --import FILE.ics      … adding events from a file (also FILE.ics alone)
//   zirah-calendar --demo WHAT            pictures of a state (see Main.qml's demo())
//
// Session bus: org.zirah.Calendar /org/zirah/Calendar, interface org.zirah.Calendar:
//   Show(s view), ShowDate(s date), ShowEvent(s key), NewEvent(), Import(s path)
#include "appactivation.h"
#include "calapp.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "pimclient.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QTimer>
#include <QUrl>

#include <cstdio>

class CalendarBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Calendar")
  public:
    QObject *window = nullptr;
  public slots:
    void Show(const QString &view) { call("showView", view); }
    void ShowDate(const QString &date) { call("showDate", date); }
    void ShowEvent(const QString &key) { call("showEvent", key); }
    void NewEvent() { call("newEvent", QString()); }
    void Import(const QString &path) { call("importFile", path); }

  private:
    void call(const char *fn, const QString &arg)
    {
        if (!window) return;
        QMetaObject::invokeMethod(window, fn, Q_ARG(QVariant, arg));
        QMetaObject::invokeMethod(window, "bringForward");
    }
};

int main(int argc, char *argv[])
{
    const bool noDisplay = qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM");
    if (noDisplay) qputenv("QT_QPA_PLATFORM", "offscreen");
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-calendar");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Calendar"));
    app.setDesktopFileName("org.zirah.Calendar");
    QIcon::setFallbackThemeName("Adwaita");

    QCommandLineParser parser;
    parser.setApplicationDescription("Zirah Calendar");
    parser.addHelpOption();
    parser.addOptions({{"new", "Start a new event"}, {"with", "Invite this address to the new event (Contacts' Invite)", "email"},
                       {"date", "Show this day (yyyy-mm-dd)", "date"},
                       {"event", "Open this event (calendar|uid|recurrence-id)", "key"}, {"import", "Add events from an .ics file", "file"},
                       {"view", "week, month, day or agenda", "view"}, {"demo", "Pictures of a state", "what"}});
    parser.addPositionalArgument("file", "An .ics file to add events from");
    parser.process(app);
    QString importPath = parser.value("import");
    if (importPath.isEmpty() && !parser.positionalArguments().isEmpty()) importPath = parser.positionalArguments().first();
    if (importPath.startsWith("file:")) importPath = QUrl(importPath).toLocalFile();
    if (!importPath.isEmpty()) importPath = QFileInfo(importPath).absoluteFilePath();

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (parser.value("demo").isEmpty() && bus.isConnected() && bus.interface()->isServiceRegistered("org.zirah.Calendar")) {
        zirah::activateRunning("org.zirah.Calendar", "/org/zirah/Calendar");
        QString method = "Show", arg = parser.value("view");
        if (!importPath.isEmpty()) { method = "Import"; arg = importPath; }
        else if (parser.isSet("event")) { method = "ShowEvent"; arg = parser.value("event"); }
        else if (parser.isSet("date")) { method = "ShowDate"; arg = parser.value("date"); }
        else if (parser.isSet("new")) method = "NewEvent";
        QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Calendar", "/org/zirah/Calendar", "org.zirah.Calendar", method);
        if (method != "NewEvent") m.setArguments({arg});
        bus.call(m, QDBus::Block, 3000);
        return 0;
    }
    if (noDisplay) {
        std::fprintf(stderr, "zirah-calendar: no display; start it in a Zirah session\n");
        return 1;
    }

    CalendarApp::instance();
    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    registerPim(engine);
    engine.loadFromModule("Zirah.Calendar", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    QObject *win = engine.rootObjects().first();
    if (parser.isSet("view")) QMetaObject::invokeMethod(win, "showView", Q_ARG(QVariant, parser.value("view")));
    if (parser.isSet("date")) QMetaObject::invokeMethod(win, "showDate", Q_ARG(QVariant, parser.value("date")));
    if (parser.isSet("event")) QMetaObject::invokeMethod(win, "showEvent", Q_ARG(QVariant, parser.value("event")));
    if (parser.isSet("new")) QMetaObject::invokeMethod(win, "newEvent", Q_ARG(QVariant, parser.value("with")));
    if (!importPath.isEmpty()) QMetaObject::invokeMethod(win, "importFile", Q_ARG(QVariant, importPath));
    if (const QString demo = parser.value("demo"); !demo.isEmpty())
        QTimer::singleShot(700, win, [win, demo] { QMetaObject::invokeMethod(win, "demo", Q_ARG(QVariant, demo)); });
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();

    CalendarBus object;
    object.window = win;
    if (bus.isConnected() && parser.value("demo").isEmpty()) {
        auto *activation = new zirah::AppActivation(&object);
        activation->onOpen = [win](const QStringList &uris) {
            for (const QString &u : uris)
                QMetaObject::invokeMethod(win, "importFile", Q_ARG(QVariant, u.startsWith("file:") ? QUrl(u).toLocalFile() : u));
        };
        bus.registerObject("/org/zirah/Calendar", &object, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAdaptors);
        bus.registerService("org.zirah.Calendar");
    }
    return app.exec();
}

#include "main.moc"
