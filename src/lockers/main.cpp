// ferrix-lockers: Lockers. Containers and Linux boxes with Podman, rootless:
// what runs, live; images; making containers; compose projects; logs and a
// terminal inside; Linux boxes whose apps go in search and on the dock.
// Virtual machines with QEMU, run as you (vms.h), each in a window of its own.
//
//   ferrix-lockers               the window (one per session)
//   ferrix-lockers NAME          … showing a container, box or VM by name
//   ferrix-lockers --page images all, containers, boxes, projects, images, data, newBox, newContainer, vms, newVm, discs, copies,
//                                commands (--tab folders, or --tab who:gcc)
//   ferrix-lockers --vm NAME     a virtual machine's own window (one per VM)
//   ferrix-lockers backup|copies|copy-settings|restore …
//                                Lockers' copies in Ferrix Backup, without a
//                                window (copy/copytool.h; /usr/libexec/ferrix/
//                                ferrix-lockers-copy does them)
#include "appactivation.h"
#include "boxes.h"
#include "engine.h"
#include "ferrixapp.h"
#include "fullframes.h"
#include "themeicon.h"
#include "vmconfig.h"
#include "vms.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <unistd.h>

// org.ferrix.Lockers on the session bus: Show("NAME") from another start
class LockersBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.ferrix.Lockers")
  public slots:
    void Show(const QString &what) { lockers::Engine::instance()->requestShow(what); }
};

// A VM's window: another start for the same VM brings it forward
class VmWindowBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.ferrix.Lockers.VM")
  public:
    QObject *window = nullptr;
  public slots:
    void Show()
    {
        if (auto *w = qobject_cast<QQuickWindow *>(window)) {
            if (w->visibility() == QWindow::Minimized) w->showNormal();
            w->raise();
            w->requestActivate();
        }
    }
};

int main(int argc, char *argv[])
{
    // Copies (from a Jobs job, a terminal or this window): no window, no
    // display needed, so before anything graphical starts
    if (argc >= 2) {
        static const char *const copyCommands[] = {"backup", "copies", "copy-settings", "restore"};
        for (const char *c : copyCommands)
            if (std::strcmp(argv[1], c) == 0) {
                static char program[] = "/usr/libexec/ferrix/ferrix-lockers-copy";
                argv[0] = program;
                ::execv(program, argv);
                std::fprintf(stderr, "ferrix-lockers: %s: %s\n", program, std::strerror(errno));
                return 127;
            }
    }
    ferrix::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("ferrix-lockers");
    app.setOrganizationName("Ferrix");
    app.setApplicationDisplayName(QObject::tr("Lockers"));
    app.setDesktopFileName("org.ferrix.Lockers");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QCommandLineParser parser;
    parser.setApplicationDescription("Containers and Linux boxes");
    parser.addHelpOption();
    const QCommandLineOption pageOption("page", "Open this page", "page");
    const QCommandLineOption tabOption("tab", "A container's tab: overview, logs or walls (with --page newBox: electronics)", "tab");
    const QCommandLineOption vmOption("vm", "A virtual machine's own window", "name");
    parser.addOptions({pageOption, tabOption, vmOption});
    parser.addPositionalArgument("name", "A container or box to show");
    parser.process(app);
    const QString name = parser.positionalArguments().value(0);

    QDBusConnection bus = QDBusConnection::sessionBus();

    // ---- A virtual machine's window ----
    if (parser.isSet(vmOption)) {
        const QString vmName = parser.value(vmOption);
        if (!vm::validName(vmName)) return 2;
        const QString service = QStringLiteral("org.ferrix.Lockers.VM.v_") + QString(vmName).replace(u'-', u'_');
        if (bus.isConnected() && bus.interface()->isServiceRegistered(service)) {
            ferrix::activateRunning(service, "/org/ferrix/Lockers/VM");
            bus.call(QDBusMessage::createMethodCall(service, "/org/ferrix/Lockers/VM", "org.ferrix.Lockers.VM", "Show"), QDBus::Block, 3000);
            return 0;
        }
        lockers::Machines::instance()->setOwnConnections(false);
        QQmlApplicationEngine engine;
        ferrix::registerAppTypes(engine);
        engine.addImageProvider("themeicon", new ferrix::ThemeIconProvider);
        engine.setInitialProperties({{"vmName", vmName}});
        engine.loadFromModule("Ferrix.Lockers", "VmWindow");
        if (engine.rootObjects().isEmpty()) return 1;
        ferrix::paintWholeFramesForAllWindows();
        ferrix::snapshotIfAsked();
        VmWindowBus object;
        object.window = engine.rootObjects().first();
        if (bus.isConnected()) {
            new ferrix::AppActivation(&object);
            bus.registerObject("/org/ferrix/Lockers/VM", &object, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAdaptors);
            bus.registerService(service);
        }
        return app.exec();
    }

    if (bus.isConnected() && bus.interface()->isServiceRegistered("org.ferrix.Lockers")) {
        // The token from the person's click brings the open window forward
        ferrix::activateRunning("org.ferrix.Lockers", "/org/ferrix/Lockers");
        QDBusMessage m = QDBusMessage::createMethodCall("org.ferrix.Lockers", "/org/ferrix/Lockers", "org.ferrix.Lockers", "Show");
        // (a page of its own, from Ferrix Terminal's card: "page:commands")
        m.setArguments({name.isEmpty() && parser.isSet(pageOption) ? QStringLiteral("page:") + parser.value(pageOption) : name});
        bus.call(m, QDBus::Block, 3000);
        return 0;
    }

    lockers::Engine::instance();
    lockers::Boxes::instance();
    lockers::Machines::instance();

    QQmlApplicationEngine engine;
    ferrix::registerAppTypes(engine);
    engine.addImageProvider("themeicon", new ferrix::ThemeIconProvider);
    engine.loadFromModule("Ferrix.Lockers", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    QObject *win = engine.rootObjects().first();
    if (parser.isSet(pageOption)) win->setProperty("page", parser.value(pageOption));
    const QString tab = parser.value(tabOption);
    auto show = [win, name, tab] {
        static bool shown = false;
        if (shown) return;
        shown = true;
        if (win->property("page").toString() == "project") win->setProperty("selected", name);
        else QMetaObject::invokeMethod(win, "open", Q_ARG(QVariant, name));
        if (!tab.isEmpty()) win->setProperty("tab", tab);
        win->setProperty("trail", QVariantList());   // the first page shown: Back goes to the list it's in
    };
    if (!name.isEmpty()) {
        if (lockers::Engine::instance()->items()->count() > 0 || win->property("page").toString() == "project"
            || !lockers::Machines::instance()->machine(name).isEmpty()) show();   // the sample, or a VM: here already
        else QObject::connect(lockers::Engine::instance(), &lockers::Engine::itemsUpdated, win, show);
    } else if (!tab.isEmpty()) {
        // A page's own choice: --page newBox --tab electronics picks the Electronics box
        win->setProperty("tab", tab);
    }
    ferrix::paintWholeFramesForAllWindows();
    ferrix::snapshotIfAsked();

    LockersBus object;
    if (bus.isConnected()) {
        new ferrix::AppActivation(&object);   // org.freedesktop.Application: a second start's token
        bus.registerObject("/org/ferrix/Lockers", &object, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAdaptors);
        bus.registerService("org.ferrix.Lockers");
    }
    return app.exec();
}

#include "main.moc"
