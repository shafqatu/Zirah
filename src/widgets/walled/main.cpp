// zirah-widget-walled (src/widgets/CONTRACT.md): one widget that a person
// made or added from a file, Control Panel's live pictures of one, or a bar
// script, each behind its walls (wall.h).
//
//   zirah-widget-walled --widget DIR --id ID --screen NAME --x X --y Y [--reads a,b] [--online host,host] [--courier]
//   zirah-widget-walled --preview DIR --out OUTDIR [--online host,host --courier]
//   zirah-widget-walled --script FILE [--row ROW]
//   zirah-widget-walled --check-wall
//
// --courier (0.9.7): descriptor 3 is the socket to the widget's courier
// (zirah-widget-net), which makes its requests, with the person's key for
// its own site; the widget itself is sealed offline.
//
// A widget's and a preview's lines go to stdout and come from stdin (the
// host's); its log goes to stderr. It ends when stdin does.
#include "runtime.h"
#include "wall.h"
#include "../../common/surroundingcap.h"

#include <widgetfeed.h>
#include <widgetlayer.h>

#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QLibraryInfo>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QQmlListReference>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QLoggingCategory>
#include <QSslSocket>
#include <QTimer>

#include <atomic>
#include <cerrno>
#include <climits>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <thread>
#include <unistd.h>

using wall::Kind;

namespace
{
struct Args
{
    enum Mode { None, Widget, Preview, Script, Check } mode = None;
    QByteArray dir, out, file, row, id, screen;
    int x = 0, y = 0;
    QStringList reads, online;
    bool courier = false;
};

void usage()
{
    fputs("usage: zirah-widget-walled --widget DIR --id ID --screen NAME --x X --y Y [--reads a,b] [--online host,host] [--courier]\n"
          "       zirah-widget-walled --preview DIR --out OUTDIR [--online host,host --courier]\n"
          "       zirah-widget-walled --script FILE [--row ROW]\n"
          "       zirah-widget-walled --check-wall\n",
          stderr);
}

QByteArray real(const char *path)
{
    char buf[PATH_MAX];
    return realpath(path, buf) ? QByteArray(buf) : QByteArray();
}

bool isDir(const QByteArray &p)
{
    struct stat st{};
    return !p.isEmpty() && stat(p.constData(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool parse(int argc, char **argv, Args &a)
{
    static const QRegularExpression idRule(QStringLiteral("^[a-z0-9/#._-]{1,60}$"));
    static const QRegularExpression hostRule(QStringLiteral("^(?=.{1,253}$)[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?(\\.[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?)+$"));
    static const QStringList readNames{QStringLiteral("battery"), QStringLiteral("computer"), QStringLiteral("weather"), QStringLiteral("calendar")};
    for (int i = 1; i < argc; ++i) {
        const QByteArray k = argv[i];
        if (k == "--check-wall") { a.mode = Args::Check; continue; }
        if (k == "--courier") { a.courier = true; continue; }
        if (i + 1 >= argc) return false;
        const char *v = argv[++i];
        if (k == "--widget" || k == "--preview") {
            a.mode = k == "--widget" ? Args::Widget : Args::Preview;
            a.dir = real(v);
            if (!isDir(a.dir)) return false;
        } else if (k == "--out") {
            a.out = real(v);
            if (!isDir(a.out)) return false;
        } else if (k == "--script") {
            a.mode = Args::Script;
            a.file = real(v);
            struct stat st{};
            if (a.file.isEmpty() || stat(a.file.constData(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
        } else if (k == "--row") {
            a.row = v;
            if (a.row.isEmpty() || QString::fromUtf8(a.row).size() > 40) return false;
            for (const char c : a.row)
                if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) return false;
        } else if (k == "--id") {
            a.id = v;
            if (!idRule.match(QString::fromUtf8(a.id)).hasMatch()) return false;
        } else if (k == "--screen") {
            a.screen = QByteArray(v).left(64);
        } else if (k == "--x" || k == "--y") {
            bool ok = false;
            const int n = QByteArray(v).toInt(&ok);
            if (!ok || n < -100000 || n > 100000) return false;
            (k == "--x" ? a.x : a.y) = n;
        } else if (k == "--reads") {
            for (const QString &r : QString::fromUtf8(v).split(u',', Qt::SkipEmptyParts))
                if (readNames.contains(r) && !a.reads.contains(r)) a.reads << r;
        } else if (k == "--online") {
            for (const QString &h : QString::fromUtf8(v).toLower().split(u',', Qt::SkipEmptyParts)) {
                if (!hostRule.match(h).hasMatch()) return false;
                if (!a.online.contains(h) && a.online.size() < 16) a.online << h;
            }
        } else {
            return false;
        }
    }
    switch (a.mode) {
    case Args::Widget: return !a.id.isEmpty();
    case Args::Preview: return !a.out.isEmpty() && (a.online.isEmpty() || a.courier);
    case Args::Script: case Args::Check: return true;
    default: return false;
    }
}

// ---- a bar script -------------------------------------------------------------------------

int runScript(const Args &a)
{
    if (access(a.file.constData(), X_OK) != 0) {
        fprintf(stderr, "zirah-widget-walled: %s can't be run\n", a.file.constData());
        return 126;
    }
    const QByteArray dir = a.file.left(a.file.lastIndexOf('/'));
    setsid();   // its own group: what it signals stays inside
    if (syscall(__NR_close_range, 3, ~0U, 0) != 0)
        for (int fd = 3; fd < 1024; ++fd) close(fd);
    if (chdir(dir.constData()) != 0) return 126;
    // A small, plain environment: none of the session's addresses
    QList<QByteArray> env{"PATH=/usr/local/bin:/usr/bin:/bin", "HOME=" + dir, "TERM=dumb"};
    for (const char *keep : {"LANG", "LANGUAGE", "LC_ALL", "LC_CTYPE", "LC_NUMERIC", "LC_TIME", "LC_COLLATE", "LC_MONETARY", "LC_MESSAGES",
                             "LC_MEASUREMENT", "LC_PAPER", "TZ"})
        if (const char *v = getenv(keep)) env << QByteArray(keep) + '=' + v;
    if (!a.row.isEmpty()) env << "ZIRAH_ROW=" + a.row;
    wall::Places places;
    places.scriptDir = dir;
    if (!wall::landlock(Kind::Script, false, places) || !wall::seal(Kind::Script, false)) {
        fprintf(stderr, "zirah-widget-walled: couldn't wall the script in\n");
        return 126;
    }
    std::vector<char *> envp, argv;
    for (QByteArray &e : env) envp.push_back(e.data());
    envp.push_back(nullptr);
    QByteArray file = a.file, row = a.row;
    argv.push_back(file.data());
    if (!row.isEmpty()) argv.push_back(row.data());
    argv.push_back(nullptr);
    execve(file.constData(), argv.data(), envp.data());
    fprintf(stderr, "zirah-widget-walled: %s: %s\n", file.constData(), strerror(errno));
    return 127;
}

// ---- before Qt ---------------------------------------------------------------------------------

void environment(bool preview)
{
    // Drawn without a graphics card (no GPU driver in here), JavaScript
    // interpreted (no code made at run time), nothing cached on disk
    setenv("QT_QUICK_BACKEND", "software", 1);
    setenv("QV4_FORCE_INTERPRETER", "1", 1);
    setenv("QML_DISABLE_DISK_CACHE", "1", 1);
    setenv("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1", 1);
    setenv("QT_QPA_PLATFORM", preview ? "offscreen" : "wayland", 1);
    if (preview) setenv("QT_SCALE_FACTOR", "2", 1);   // the pictures at 2× pixels
    // Nothing from elsewhere: no other modules, plugins or styles, no session bus
    for (const char *var : {"QML_IMPORT_PATH", "QML2_IMPORT_PATH", "QML_PLUGIN_PATH", "QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "QML_XHR_ALLOW_FILE_READ",
                            "QML_XHR_ALLOW_FILE_WRITE", "QT_WAYLAND_SHELL_INTEGRATION", "QT_WAYLAND_CLIENT_BUFFER_INTEGRATION",
                            "QT_QUICK_CONTROLS_STYLE", "QT_STYLE_OVERRIDE", "QSG_RHI_BACKEND", "QT_DEBUG_PLUGINS", "QT_SCREEN_SCALE_FACTORS",
                            "AT_SPI_BUS_ADDRESS", "DISPLAY", "XAUTHORITY", "LD_PRELOAD", "LD_LIBRARY_PATH", "QT_LINUX_ACCESSIBILITY_ALWAYS_ON"})
        unsetenv(var);
    // An address that can't be reached, so the bus library doesn't look for
    // the session's own socket either (Qt asks the bus about screen readers)
    setenv("DBUS_SESSION_BUS_ADDRESS", "disabled:", 1);
    setenv("DBUS_SYSTEM_BUS_ADDRESS", "disabled:", 1);
    if (preview) unsetenv("WAYLAND_DISPLAY");
}

// ---- warming up: everything that loads code, before the seal -------------------------------------

const char *const kWarm = R"(
import QtQml
import QtQml.Models
import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Window
import Zirah.Ui
import Zirah.Widgets

Widget {
    title: "warm"
    size: Widget.Medium
    RowLayout {
        Ring { value: 0.5; size: 40; thickness: 5; Label { text: "12:30"; small: true } }
        ColumnLayout {
            Label { text: "Lahore · لاہور · ٢١"; big: true }
            Label { text: "Abc"; huge: true }
            Symbol { name: "tomato" }
        }
        WeatherGlyph { kind: "partly"; size: 20 }
    }
    Meter { value: 0.4 }
    Spark { values: [1, 3, 2, 5, 4] }
    Repeater {
        model: ListModel { ListElement { n: 1 } }
        delegate: Text { text: "x" }
    }
    Image { width: 4; height: 4 }
    Countdown { id: cd; length: 60 }
    Fetch { }
    Battery { }
    Computer { }
    Weather { }
    Events { }
}
)";

void warmImagePlugins()
{
    // Asking which formats there are loads every picture plugin (Qt's factory keeps them)
    QImageReader::supportedImageFormats();
}

QQuickItem *warmQml(QQmlEngine &engine)
{
    QQmlComponent warm(&engine);
    warm.setData(kWarm, QUrl(QStringLiteral("qrc:/zirah-widget-walled/Warm.qml")));
    auto *item = qobject_cast<QQuickItem *>(warm.create());
    if (!item)
        for (const QQmlError &e : warm.errors()) fprintf(stderr, "zirah-widget-walled: warming up: %s\n", qPrintable(e.toString()));
    return item;
}

// A frame drawn on a Bottom-layer surface: the layer shell, Wayland's
// shared memory and the software renderer are all ready afterwards
void warmWindow(walled::WindowGuard &guard, QQuickItem *warmItem)
{
    QQuickWindow probe;
    guard.ours.insert(&probe);
    probe.setColor(Qt::transparent);
    probe.setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    probe.resize(1, 1);
    WidgetLayer layer;
    layer.setup(&probe, WidgetLayer::Bottom, WidgetLayer::AnchorTop | WidgetLayer::AnchorLeft, -1, WidgetLayer::KeyboardNone,
                QStringLiteral("zirah-widget"), 0, 0, 0, 0);
    layer.setInputRects(&probe, {});
    if (warmItem) warmItem->setParentItem(probe.contentItem());
    QEventLoop loop;
    QObject::connect(&probe, &QQuickWindow::frameSwapped, &loop, &QEventLoop::quit);
    QTimer::singleShot(1500, &loop, &QEventLoop::quit);
    probe.show();
    loop.exec();
    if (warmItem) warmItem->setParentItem(nullptr);
    probe.hide();
    guard.ours.remove(&probe);
}

void warmOffscreen(walled::WindowGuard &guard, QQuickItem *warmItem)
{
    QQuickWindow view;
    guard.ours.insert(&view);
    view.setColor(Qt::transparent);
    view.resize(348, 198);
    if (warmItem) warmItem->setParentItem(view.contentItem());
    view.show();
    QCoreApplication::processEvents();
    view.grabWindow();
    if (warmItem) warmItem->setParentItem(nullptr);
    view.hide();
    guard.ours.remove(&view);
}
}

int main(int argc, char *argv[])
{
    wall::early();
    Args a;
    if (!parse(argc, argv, a)) {
        usage();
        return 2;
    }
    if (a.mode == Args::Check) return wall::check();
    if (a.mode == Args::Script) return runScript(a);

    const bool preview = a.mode == Args::Preview;
    const Kind kind = preview ? Kind::Preview : Kind::Widget;
    // Online itself only without a courier; with one, every request goes through it
    const bool online = !preview && !a.online.isEmpty() && !a.courier;
    if (a.courier) {
        struct stat st{};
        if (fstat(3, &st) != 0 || !S_ISSOCK(st.st_mode)) {
            fprintf(stderr, "zirah-widget-walled: --courier, but descriptor 3 isn't a socket\n");
            return 2;
        }
        // It never speaks TLS itself (the courier does), so Qt's TLS isn't
        // loaded before the seal; Qt asking for it later only said "No
        // functional TLS backend" again and again in the journal (QEMU 23 Dec)
        QLoggingCategory::setFilterRules(QStringLiteral("qt.network.ssl.warning=false"));
    }
    const QStringList agreedOnline = online || a.courier ? a.online : QStringList();
    wall::Places places;
    places.widgetDir = a.dir;
    places.outDir = a.out;
    // Landlock now, while there is one thread
    if (!wall::landlock(kind, online, places)) return 4;
    environment(preview);

    int qtArgc = 1;
    char *qtArgv[] = {argv[0], nullptr};
    QGuiApplication app(qtArgc, qtArgv);
    // A widget's own text box keeps long lines typable, as the apps' (surroundingcap.h)
    zirah::keepSurroundingTextShort();
    QCoreApplication::setApplicationName(QStringLiteral("zirah-widget-walled"));
    QCoreApplication::setOrganizationName(QStringLiteral("Zirah"));

    walled::setAgreed({QFile::decodeName(a.dir), agreedOnline, QLibraryInfo::path(QLibraryInfo::QmlImportsPath)});
    auto *feed = WidgetFeed::instance();
    feed->setOnline(agreedOnline);
    walled::CourierLink *courierLink = a.courier ? new walled::CourierLink(3, &app) : nullptr;
    Q_UNUSED(courierLink);
    if (preview) walled::sampleFeed();
    else feed->setAllowed(a.reads);

    walled::WindowGuard guard;
    app.installEventFilter(&guard);
    walled::Interceptor interceptor;
    walled::NetworkFactory network;
    network.viaCourier = a.courier;
    QQmlEngine engine;
    engine.setImportPathList({QStringLiteral("qrc:/qt/qml"), QLibraryInfo::path(QLibraryInfo::QmlImportsPath)});
    engine.setPluginPathList({QStringLiteral(".")});   // only next to a module's qmldir (Qt's own: a widget's has none)
    engine.addUrlInterceptor(&interceptor);
    engine.setNetworkAccessManagerFactory(&network);
    engine.setOfflineStoragePath(QString());

    // Everything that loads code, then the seal
    warmImagePlugins();
    if (online) {
        QSslSocket::supportsSsl();
        wall::warmNames(a.online.first().toUtf8());
    }
    QQuickItem *warmItem = warmQml(engine);
    if (preview) warmOffscreen(guard, warmItem);
    else warmWindow(guard, warmItem);
    delete warmItem;
    if (!wall::seal(kind, online)) return 4;

    if (preview) {
        QQuickWindow view;
        guard.ours.insert(&view);
        view.setColor(Qt::transparent);
        view.resize(348, 248);
        view.show();
        walled::Preview pictures(engine, view, QFile::decodeName(a.dir), QFile::decodeName(a.out));
        walled::HostLines lines(engine);
        QObject::connect(&lines, &walled::HostLines::ended, &app, &QCoreApplication::quit);
        lines.start();
        pictures.start();
        return app.exec();
    }

    // A person's widget on the desktop
    walled::HostLines lines(engine);
    QObject::connect(&lines, &walled::HostLines::ended, &app, &QCoreApplication::quit);
    lines.waitForLook(400);   // drawn in the person's look from the first frame
    if (const QString problem = walled::folderProblem(QFile::decodeName(a.dir)); !problem.isEmpty()) {
        fprintf(stderr, "zirah-widget-walled: %s: %s\n", a.dir.constData(), qPrintable(problem));
        return 3;
    }
    QQmlComponent shownComponent(&engine);
    shownComponent.setData("import Zirah.Widgets\nWidgetWindow { autoOpen: false }\n", QUrl(QStringLiteral("qrc:/zirah-widget-walled/Shown.qml")));
    auto *window = qobject_cast<QQuickWindow *>(shownComponent.createWithInitialProperties(
        {{QStringLiteral("screenName"), QString::fromUtf8(a.screen)}, {QStringLiteral("px"), a.x}, {QStringLiteral("py"), a.y}}));
    if (!window) {
        for (const QQmlError &e : shownComponent.errors()) fprintf(stderr, "zirah-widget-walled: %s\n", qPrintable(e.toString()));
        return 3;
    }
    guard.ours.insert(window);

    QQmlComponent component(&engine, QUrl::fromLocalFile(QFile::decodeName(a.dir) + QStringLiteral("/widget.qml")), QQmlComponent::PreferSynchronous);
    QObject *object = component.isReady() ? component.create() : nullptr;
    auto *item = qobject_cast<QQuickItem *>(object);
    if (!item) {
        for (const QQmlError &e : component.errors()) fprintf(stderr, "zirah-widget-walled: %s\n", qPrintable(e.toString()));
        fprintf(stderr, "zirah-widget-walled: %s/widget.qml didn't load\n", a.dir.constData());
        return 3;
    }
    item->setParent(window);
    QQmlListReference(window, "content").append(item);

    walled::Shown shown;
    QObject::connect(window, SIGNAL(moved(QString,int,int)), &shown, SLOT(moved(QString,int,int)));
    QObject::connect(window, SIGNAL(removeAsked()), &shown, SLOT(removeAsked()));
    QObject::connect(feed, &WidgetFeed::barItem, &shown, &walled::Shown::item);
    QObject::connect(feed, &WidgetFeed::barItemGone, &shown, &walled::Shown::itemGone);
    QObject::connect(feed, &WidgetFeed::tile, &shown, &walled::Shown::tile);
    QObject::connect(feed, &WidgetFeed::tileGone, &shown, &walled::Shown::tileGone);
    QObject::connect(feed, &WidgetFeed::keyAsked, &shown, &walled::Shown::askKey);

    QCoreApplication::processEvents();
    QMetaObject::invokeMethod(window, "open");
    // From here on the widget can't move to another layer or ask for the keyboard
    WidgetLayer::freeze();
    lines.start();
    const int rc = app.exec();
    // (BarItem and QuickTile say "gone" as they go)
    delete window;
    return rc;
}
