// zirah-nearby: Nearby Share, files, links and text to phones and computers
// nearby with LocalSend's open protocol.
//
//   zirah-nearby [--page P] [FILE...]   the window (FILE...: ready to send; P: send, received,
//                                        devices, who, how); a second copy hands this to the first
//   zirah-nearby --compose-next         (Firefox's bridge) the window, whose sheet takes the link
//                                        that comes next over the bus (Compose)
//   zirah-nearby --service              the background service (D-Bus activation, org.zirah.Nearby)
//   zirah-nearby --login                at login (the session's autostart): starts the service
//                                        unless Nearby Share is off, so phones can send at once
#include "activation.h"
#include "appactivation.h"
#include "client.h"
#include "engine.h"
#include "zirahapp.h"
#include "pimclient.h"
#include "fullframes.h"
#include "service.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QJSValue>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlListReference>
#include <QSocketNotifier>
#include <QTimer>
#include <QWindow>

#include <csignal>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
int sigFd[2] = {-1, -1};
void onSignal(int)
{
    const char c = 1;
    [[maybe_unused]] const ssize_t n = ::write(sigFd[0], &c, 1);
}

void quitOnSignals(QCoreApplication *app)
{
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sigFd) != 0) return;
    auto *notifier = new QSocketNotifier(sigFd[1], QSocketNotifier::Read, app);
    QObject::connect(notifier, &QSocketNotifier::activated, app, [] { QCoreApplication::quit(); });
    std::signal(SIGTERM, onSignal);
    std::signal(SIGINT, onSignal);
    std::signal(SIGHUP, onSignal);
}

int runService(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-nearby"));
    quitOnSignals(&app);
    Engine engine;
    if (const QString why = engine.start(); !why.isEmpty()) {
        qCritical("zirah-nearby: %s", qPrintable(why));
        return 1;
    }
    NearbyService service(&engine);
    if (const QString why = service.registerOnBus(); !why.isEmpty()) {
        qWarning("zirah-nearby: %s", qPrintable(why));
        return 0;   // another copy runs
    }
    return app.exec();
}

int atLogin(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QFile f(QDir::homePath() + QStringLiteral("/.config/zirah/nearby.json"));
    if (f.open(QIODevice::ReadOnly)
        && QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("mode")).toString() == QLatin1String("off"))
        return 0;
    // D-Bus activation starts it; it must see this session's display variables first
    QProcess::execute(QStringLiteral("dbus-update-activation-environment"), {QStringLiteral("--systemd"), QStringLiteral("WAYLAND_DISPLAY")});
    QDBusInterface nearby(QStringLiteral("org.zirah.Nearby"), QStringLiteral("/org/zirah/Nearby"), QStringLiteral("org.zirah.Nearby1"),
                          QDBusConnection::sessionBus());
    nearby.setTimeout(20000);
    nearby.call(QStringLiteral("Status"));
    return 0;
}

// The window's own name on the bus, so a second copy (Files' "Send to a
// nearby device", the dock) hands its files to the first, and Firefox's
// add-on (src/nearby-firefox) a link. Each only fills the window: nothing is
// sent until the person picks a device. The window comes forward only with
// an activation token (org.freedesktop.Application.Activate, before these).
class WindowBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.NearbyWindow")
public:
    using QObject::QObject;
public slots:
    Q_SCRIPTABLE void Show(const QString &page, const QStringList &files)
    {
        if (NearbyClient *c = NearbyClient::instance()) c->show(page, files);
    }
    /** The text sheet with this text (a link) ready; the title is shown, not sent. */
    Q_SCRIPTABLE void Compose(const QString &text, const QString &title)
    {
        if (NearbyClient *c = NearbyClient::instance()) c->compose(text, title);
    }
};
}

int main(int argc, char *argv[])
{
    for (int i = 1; i < argc; ++i) {
        const QByteArray a(argv[i]);
        if (a == "--service") return runService(argc, argv);
        if (a == "--login") return atLogin(argc, argv);
    }

    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-nearby"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    app.setApplicationDisplayName(QObject::tr("Nearby Share"));
    app.setDesktopFileName(QStringLiteral("org.zirah.Nearby"));
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));
    // Opening a received file or link, or Files, brings that app forward
    zirah::useActivationTokens();

    QString page;
    QStringList files;
    bool composeNext = false;   // Firefox's bridge started this window for a link that comes next over the bus
    const QStringList args = app.arguments().mid(1);
    for (int i = 0; i < args.size(); ++i) {
        if (args.at(i) == QLatin1String("--page") && i + 1 < args.size()) { page = args.at(++i); continue; }
        if (args.at(i) == QLatin1String("--send")) continue;
        if (args.at(i) == QLatin1String("--compose-next")) { composeNext = true; continue; }
        if (args.at(i).startsWith(QLatin1String("--"))) continue;
        files << args.at(i);
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (qEnvironmentVariableIsEmpty("ZIRAH_NEARBY_SAMPLE")) {
        if (bus.interface() && bus.interface()->isServiceRegistered(QStringLiteral("org.zirah.NearbyWindow"))) {
            // The token from the person's click (Files, the dock) brings it forward
            zirah::activateRunning(QStringLiteral("org.zirah.NearbyWindow"), QStringLiteral("/"));
            QDBusInterface running(QStringLiteral("org.zirah.NearbyWindow"), QStringLiteral("/"), QStringLiteral("org.zirah.NearbyWindow"), bus);
            running.call(QStringLiteral("Show"), page, files);
            return 0;
        }
    }
    quitOnSignals(&app);

    QQmlApplicationEngine qml;
    zirah::registerAppTypes(qml);
    // Names and pictures for devices you know, from Contacts (by the device's key)
    registerPim(qml, true);
    qml.loadFromModule("Zirah.Nearby", "Main");
    if (qml.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();

    WindowBus windowBus;
    if (qEnvironmentVariableIsEmpty("ZIRAH_NEARBY_SAMPLE")) {
        new zirah::AppActivation(&windowBus);
        bus.registerObject(QStringLiteral("/"), &windowBus, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportAdaptors);
        bus.registerService(QStringLiteral("org.zirah.NearbyWindow"));
    }
    if (NearbyClient *c = NearbyClient::instance()) {
        if (composeNext) c->composeNextHere();
        c->show(page, files);
        if (page.isEmpty() && qEnvironmentVariableIsEmpty("ZIRAH_NEARBY_SAMPLE")) c->setLooking(c->page() == QLatin1String("send"));
    }
    // Tests (tests/render.sh), sample data only: Firefox's link, "ADDRESS<tab>TITLE[<tab>here]", in
    // the small window (the main one hidden, so the snapshot shows it) or in the window's sheet
    if (const QString compose = qEnvironmentVariable("ZIRAH_NEARBY_SAMPLE_COMPOSE");
        !compose.isEmpty() && !qEnvironmentVariableIsEmpty("ZIRAH_NEARBY_SAMPLE")) {
        QTimer::singleShot(300, &app, [compose, &qml] {
            NearbyClient *c = NearbyClient::instance();
            if (!c) return;
            const bool here = compose.section(u'\t', 2, 2) == QLatin1String("here");
            if (here) c->composeNextHere();
            else if (auto *main = qobject_cast<QWindow *>(qml.rootObjects().value(0))) main->hide();
            c->compose(compose.section(u'\t', 0, 0), compose.section(u'\t', 1, 1));
            // With ZIRAH_COMMANDS_SHOW, the small window's own menu card (the app base
            // opens the first list's, the hidden main window's), for its picture
            if (here || qEnvironmentVariableIsEmpty("ZIRAH_COMMANDS_SHOW")) return;
            QTimer::singleShot(900, &qml, [&qml] {
                auto *hub = qml.singletonInstance<QObject *>(QStringLiteral("Zirah.Ui"), QStringLiteral("CommandHub"));
                if (!hub) return;
                const QString show = qEnvironmentVariable("ZIRAH_COMMANDS_SHOW");
                QQmlListReference lists(hub, "lists");
                for (qsizetype i = 0; i < lists.count(); ++i) {
                    QObject *list = lists.at(i);
                    const QVariant w = list ? list->property("window") : QVariant();
                    auto *window = qobject_cast<QWindow *>(w.metaType() == QMetaType::fromType<QJSValue>() ? w.value<QJSValue>().toQObject()
                                                                                                         : w.value<QObject *>());
                    if (!window || !window->isVisible()) continue;
                    QMetaObject::invokeMethod(list, "open", Q_ARG(QVariant, QVariant::fromValue<QObject *>(nullptr)), Q_ARG(QVariant, true),
                                              Q_ARG(QVariant, show.section(u':', 0, 0)), Q_ARG(QVariant, show.section(u':', 1)));
                }
            });
        });
    }
    zirah::snapshotIfAsked();
    return app.exec();
}

#include "main.moc"
