// zirah-whiteboard: Zirah's whiteboard (canvas boards Whiteboard and
// WhiteboardMore). One copy runs, as the D-Bus service org.zirah.Whiteboard;
// a second start hands its work to the running copy and ends.
//
//   zirah-whiteboard                     the last board (or a new one)
//   zirah-whiteboard BOARD.fxboard       that board (a PNG that carries a board opens the board)
//   zirah-whiteboard PICTURE…            pictures added to the open board
//   zirah-whiteboard --add-picture FILE  the same, for Screenshot's "Send to Whiteboard"
//   zirah-whiteboard --new               a new board
//   zirah-whiteboard --selftest DIR      tests without a screen (developers)
//   zirah-whiteboard --policies          the organization's settings in force (policy.h)
//   zirah-whiteboard --mcp | --ai-call | --ai-schema | --ai-skills   for AI apps (mcpserver.h)
#include "app.h"
#include "board.h"
#include "appactivation.h"
#include "zirahapp.h"
#include "mcpserver.h"
#include "policy.h"
#include "selftest.h"

#include <QCommandLineParser>
#include <cstdio>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QUrl>

namespace
{
bool isBoardFile(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    return suffix == Wb::Board::extension() || (suffix == "png" && !Wb::Board::boardInPng(path).isEmpty());
}

QString localPath(const QString &arg)
{
    return arg.startsWith("file:") ? QUrl(arg).toLocalFile() : QFileInfo(arg).absoluteFilePath();
}
}

int main(int argc, char *argv[])
{
    zirah::prepareRendering();
    Wb::Mcp::prepare(argc, argv);   // (AI apps' commands: no window)
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-whiteboard");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Whiteboard"));
    // The app id Wayfire sees: the frame plugin gives org.zirah.* windows
    // the theme's outline, shadow and resize margin around their own title area.
    app.setDesktopFileName("org.zirah.Whiteboard");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QCommandLineParser parser;
    parser.setApplicationDescription(QObject::tr("Zirah Whiteboard"));
    parser.addHelpOption();
    const QCommandLineOption addOpt("add-picture", QObject::tr("Add a picture to the open board"), "file");
    const QCommandLineOption newOpt("new", QObject::tr("Start a new board"));
    const QCommandLineOption testOpt("selftest", QObject::tr("Run the tests without a screen, writing pictures to a folder"), "folder");
    const QCommandLineOption mmOpt("mermaid-png", QObject::tr("Developers: draw a Mermaid file to a PNG (files: IN OUT)"));
    const QCommandLineOption mmNormalOpt("normal", QObject::tr("With --mermaid-png: the normal style"));
    const QCommandLineOption mmAllOpt("mermaid-templates", QObject::tr("Developers: draw every Mermaid template into a folder"), "folder");
    const QCommandLineOption policyOpt("policies", QObject::tr("Say which of the organization's settings are in force (/etc/zirah/whiteboard.conf)"));
    parser.addOptions({addOpt, newOpt, testOpt, mmOpt, mmNormalOpt, mmAllOpt, policyOpt});
    parser.addOptions(Wb::Mcp::options());
    parser.addPositionalArgument("files", QObject::tr("Boards to open, or pictures to add"), "[files…]");
    parser.process(app);

    if (parser.isSet(testOpt)) return Wb::runSelfTest(parser.value(testOpt));
    if (parser.isSet(policyOpt)) {
        std::fputs(qPrintable(Wb::Policy::instance()->describe()), stdout);
        return 0;
    }
    // For AI apps (mcpserver.h): before the one-copy check, as each AI app starts its own
    if (const int done = Wb::Mcp::runIfAsked(parser); done >= 0) return done;
    if (parser.isSet(mmOpt) && parser.positionalArguments().size() == 2)
        return Wb::renderMermaidFile(parser.positionalArguments()[0], parser.positionalArguments()[1], parser.isSet(mmNormalOpt));
    if (parser.isSet(mmAllOpt)) return Wb::renderMermaidTemplates(parser.value(mmAllOpt));

    QString open;
    QStringList pictures;
    for (const QString &p : parser.values(addOpt)) pictures << localPath(p);
    for (const QString &arg : parser.positionalArguments()) {
        // A shared board's link (zirah-whiteboard://join?…): the window asks to join
        if (Wb::Share::isLink(arg)) {
            if (open.isEmpty()) open = arg;
            continue;
        }
        const QString p = localPath(arg);
        if (open.isEmpty() && isBoardFile(p)) open = p;
        else pictures << p;
    }
    const bool fresh = parser.isSet(newOpt);

    // A copy is running: hand it the work
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered("org.zirah.Whiteboard")) {
        // The token from the person's click brings the open window forward
        zirah::activateRunning(QStringLiteral("org.zirah.Whiteboard"), QStringLiteral("/org/zirah/Whiteboard"));
        QDBusInterface running("org.zirah.Whiteboard", "/org/zirah/Whiteboard", "org.zirah.Whiteboard", bus);
        bool ok = true;
        if (fresh) running.call("NewBoard");
        if (!open.isEmpty()) ok = QDBusReply<bool>(running.call("Open", open)).value() && ok;
        for (const QString &p : pictures) ok = QDBusReply<bool>(running.call("AddPicture", p)).value() && ok;
        if (!fresh && open.isEmpty() && pictures.isEmpty()) running.call("Activate");
        return ok ? 0 : 1;
    }

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    Wb::WhiteboardApp *wb = Wb::WhiteboardApp::instance();
    auto *service = new Wb::Service(wb);
    if (bus.isConnected() && !service->registerOnBus())
        qWarning("zirah-whiteboard: couldn't take org.zirah.Whiteboard on the session bus");
    wb->start(open, pictures, fresh);
    engine.loadFromModule("Zirah.Whiteboard", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::snapshotIfAsked();
    return app.exec();
}
