// zirah-widgets: the widget host (src/widgets/CONTRACT.md). The shell starts
// it as a child without its group or descriptors; it draws Zirah's own
// widgets, runs every other one walled off, and tells the shell what plugins
// put on the bar, as data.
//
//   zirah-widgets                 the host (the shell's child; alone for development)
//   zirah-widgets --sheet         opens "Add widgets" in the running host
//   zirah-widgets --add FILE      opens the card for a .zwidget file in it (the file type's opener)
#include "../../capture/trust.hpp"
#include "host.h"
#include "children.h"
#include "feeds.h"
#include "widgetfeed.h"
#include "zwidget.h"
#include "fullframes.h"
#include "zirahapp.h"

#include <LayerShellQt/Window>

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QQuickItemGrabResult>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>

#include <algorithm>

#include <cstdio>
#include <sys/resource.h>

using namespace zirah::widgets;

static const QString Service = QStringLiteral("org.zirah.Widgets");
static const QString Path = QStringLiteral("/org/zirah/Widgets");

static int callRunning(const QString &method, const QVariantList &args)
{
    QDBusMessage m = QDBusMessage::createMethodCall(Service, Path, Service, method);
    m.setArguments(args);
    const QDBusMessage r = QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
    if (r.type() == QDBusMessage::ErrorMessage) {
        std::fprintf(stderr, "zirah-widgets: widgets aren't running (%s)\n", qPrintable(r.errorMessage()));
        return 1;
    }
    return 0;
}

// For pictures without a compositor (QT_QPA_PLATFORM=offscreen, a screen of
// the wanted size), like the shell's: ZIRAH_WIDGETS_PICTURE=out.png draws
// every window where layer-shell would put it, on ZIRAH_WIDGETS_PICTURE_WALL
// (a picture, else a plain colour), after ZIRAH_WIDGETS_PICTURE_DELAY ms
// (3000), and quits. Feeds are made up (Feeds::sample, the frame shows
// ZIRAH_WIDGETS_PICTURE_PHOTO); ZIRAH_WIDGETS_PICTURE_OPEN is "sheet" or
// "card:FILE" (a .zwidget's card). Nothing is registered on any bus.
static bool pictureMode() { return !qEnvironmentVariableIsEmpty("ZIRAH_WIDGETS_PICTURE"); }
static void takePicture(Host *host)
{
    const QString open = qEnvironmentVariable("ZIRAH_WIDGETS_PICTURE_OPEN");
    QTimer::singleShot(600, host, [host, open] {
        if (open == QLatin1String("sheet")) host->openSheet();
        if (open.startsWith(QLatin1String("card:"))) { host->openSheet(); host->addFile(open.mid(5)); }
    });
    const int delay = qEnvironmentVariableIntValue("ZIRAH_WIDGETS_PICTURE_DELAY") > 0 ? qEnvironmentVariableIntValue("ZIRAH_WIDGETS_PICTURE_DELAY") : 3000;
    QTimer::singleShot(delay, [] {
        using LW = LayerShellQt::Window;
        QList<QQuickWindow *> windows;
        for (QWindow *w : QGuiApplication::topLevelWindows())
            if (auto *qw = qobject_cast<QQuickWindow *>(w); qw && qw->isVisible() && qw->contentItem()) windows << qw;
        std::stable_sort(windows.begin(), windows.end(), [](QQuickWindow *a, QQuickWindow *b) { return LW::get(a)->layer() < LW::get(b)->layer(); });
        auto *images = new QHash<QQuickWindow *, QImage>;
        auto *left = new int(int(windows.size()));
        auto compose = [windows, images, left] {
            if (--*left > 0) return;
            const QSize screen = QGuiApplication::primaryScreen()->size();
            QImage canvas(screen, QImage::Format_ARGB32_Premultiplied);
            canvas.fill(QColor(0x6d, 0x8f, 0xb3));
            QPainter p(&canvas);
            if (const QImage wall(qEnvironmentVariable("ZIRAH_WIDGETS_PICTURE_WALL")); !wall.isNull())
                p.drawImage(QRect(QPoint(), screen), wall.scaled(screen, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
            for (QQuickWindow *qw : windows) {
                LW *lw = LW::get(qw);
                const auto a = lw->anchors();
                const QMargins m = lw->margins();
                const int x = (a & LW::AnchorLeft) ? m.left() : (a & LW::AnchorRight) ? screen.width() - qw->width() - m.right() : (screen.width() - qw->width()) / 2;
                const int y = (a & LW::AnchorTop) ? m.top() : (a & LW::AnchorBottom) ? screen.height() - qw->height() - m.bottom() : (screen.height() - qw->height()) / 2;
                p.drawImage(x, y, images->value(qw));
            }
            p.end();
            canvas.save(qEnvironmentVariable("ZIRAH_WIDGETS_PICTURE"));
            QCoreApplication::exit(0);
        };
        if (windows.isEmpty()) { QCoreApplication::exit(1); return; }
        for (QQuickWindow *qw : std::as_const(windows)) {
            const QSharedPointer<QQuickItemGrabResult> r = qw->contentItem()->grabToImage(qw->size());
            if (!r) { compose(); continue; }
            QObject::connect(r.data(), &QQuickItemGrabResult::ready, qw, [r, qw, images, compose] {
                images->insert(qw, r->image());
                compose();
            });
        }
    });
}

int main(int argc, char *argv[])
{
    // Nothing of a widget's or a person's is ever kept in a core file. Not
    // PR_SET_DUMPABLE 0 (0.9.6): it closes /proc/PID/exe to the keyring too,
    // which then can't tell the widgets' keys are this program's and asks the
    // person about "a program Zirah couldn't identify" each time. Other
    // programs of the person's still can't read this one's memory or attach
    // to it: kernel.yama.ptrace_scope 1 lets only its ancestors (the shell)
    const struct rlimit noCore{0, 0};
    ::setrlimit(RLIMIT_CORE, &noCore);
    bool passOn = false;
    for (int i = 1; i < argc; ++i)
        if (qstrcmp(argv[i], "--sheet") == 0 || qstrcmp(argv[i], "--add") == 0) passOn = true;
    if (passOn) {
        QCoreApplication app(argc, argv);
        QCommandLineParser parser;
        const QCommandLineOption sheetOpt(QStringLiteral("sheet"), QStringLiteral("Open \"Add widgets\""));
        const QCommandLineOption addOpt(QStringLiteral("add"), QStringLiteral("Ask to add a widget file (.zwidget)"), QStringLiteral("file"));
        parser.addOptions({sheetOpt, addOpt});
        parser.process(app);
        if (parser.isSet(addOpt)) {
            QString file = parser.value(addOpt);
            if (file.startsWith(QLatin1String("file:"))) file = QUrl(file).toLocalFile();
            return callRunning(QStringLiteral("AddFile"), {QFileInfo(file).absoluteFilePath()});
        }
        return callRunning(QStringLiteral("ShowSheet"), {});
    }

    // Control Panel, which alone uses widgets' keys, is known after an add-on joins /usr too (trust.hpp)
    zirah_trust::remember_system_file(zirah::widgets::WidgetsBus::kControlPanel);
    // Zirah's own widgets are drawn without the graphics card too, on every
    // computer as in a virtual machine and as the walled ones always were
    // (src/widgets/walled/main.cpp): each widget is a window of its own, and
    // each window drawn by the card got its own setup and drawing thread,
    // about 40 MB a widget (four widgets 191 MB, in software 16 MB; 28 Dec
    // 2026). They're small, change a few times a minute and look the same.
    // QT_QUICK_BACKEND set (even empty, for the card) is kept, for trying.
    if (!qEnvironmentVariableIsSet("QT_QUICK_BACKEND")) qputenv("QT_QUICK_BACKEND", "software");
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-widgets"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    app.setDesktopFileName(QStringLiteral("org.zirah.Widgets"));
    app.setQuitOnLastWindowClosed(false);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!pictureMode() && !bus.registerService(Service)) {
        // Another host runs (a development one, or the shell's): one is enough
        std::fprintf(stderr, "zirah-widgets: another widget host is running\n");
        return 0;
    }
    Host *host = Host::create(nullptr, nullptr);
    auto *door = new WidgetsBus(host);
    if (!pictureMode() && !bus.registerObject(Path, door, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals))
        std::fprintf(stderr, "zirah-widgets: no D-Bus door: %s\n", qPrintable(bus.lastError().message()));
    if (qEnvironmentVariableIsSet("ZIRAH_WIDGETS_FROM_SHELL")) {
        qunsetenv("ZIRAH_WIDGETS_FROM_SHELL");
        host->listenToShell();
    }

    // What Zirah knows (zirah/feeds.h) goes into the kit's WidgetFeed for
    // Zirah's own widgets drawn here, and from there, only each one's agreed
    // part, to the walled ones; only what some placed widget reads is read
    WidgetFeed *feed = WidgetFeed::instance();
    feed->setAllowed(zirah::zwidget::knownReads());
    Feeds *feeds = Feeds::create(nullptr, nullptr);
    QObject::connect(feeds, &Feeds::batteryChanged, feed, [feed, feeds] { feed->setBattery(feeds->battery()); });
    QObject::connect(feeds, &Feeds::computerChanged, feed, [feed, feeds] { feed->setComputer(feeds->computer()); });
    QObject::connect(feeds, &Feeds::weatherChanged, feed, [feed, feeds] { feed->setWeather(feeds->weather()); });
    QObject::connect(feeds, &Feeds::calendarChanged, feed, [feed, feeds] { feed->setCalendar(feeds->calendar()); });
    if (pictureMode()) feeds->sample(qEnvironmentVariable("ZIRAH_WIDGETS_PICTURE_PHOTO"));
    feeds->want(host->wanted());
    QObject::connect(host, &Host::wantedChanged, feeds, [host, feeds] { feeds->want(host->wanted()); });
    QObject::connect(feed, &WidgetFeed::changed, host, [host, feed] {
        host->setFeed({{QStringLiteral("battery"), feed->battery()}, {QStringLiteral("computer"), feed->computer()},
                       {QStringLiteral("weather"), feed->weather()}, {QStringLiteral("calendar"), feed->calendar()}});
    });

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.loadFromModule("Zirah.WidgetHost", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    if (pictureMode()) takePicture(host);
    return app.exec();
}
