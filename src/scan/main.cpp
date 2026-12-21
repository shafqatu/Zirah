// zirah-scan: Zirah Scan, the one scanner app. Scanners (the glass, the
// feeder, both sides) and phones; a PDF with searchable text, or pictures.
// Zirah Reader's Scan button opens it for the PDF that's open, and the pages
// go back into that PDF; Control Panel's Scan… opens it with a scanner picked.
//
// One window per session: starting it again hands the new start's arguments
// to the running window over a socket of its own in /run/user/<uid>
// (instancesocket.h), not D-Bus: like Zirah Reader it's kept off the session
// bus (its AppArmor profile, zirah.scan). It has no network; scanimage for
// network scanners and the phone's page run in zirah-scan-helper.
#include "activation.h"
#include "fullframes.h"
#include "instancesocket.h"
#include "scanapp.h"
#include "seal.h"
#include "selftest.h"
#include "zirahapp.h"

#include <QCommandLineParser>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

int main(int argc, char *argv[])
{
    // Behind zirah-seal's walls first (src/common/seal.h): no session bus,
    // systemd or other programs' sockets in here, no network at all
    zirah::seal("scan", argc, argv);
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-scan");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QStringLiteral("Zirah Scan"));
    app.setDesktopFileName("org.zirah.Scan");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");
    zirah::useActivationTokens();

    QCommandLineParser parser;
    parser.setApplicationDescription("Scan pages from scanners and phones into a PDF or pictures");
    parser.addHelpOption();
    QCommandLineOption deviceOpt("device", "Start with this scanner picked (Control Panel's Scan…)", "name");
    QCommandLineOption forOpt("for", "Zirah Reader's document the pages go back into (from zirah-open scan-into)", "token");
    QCommandLineOption pagesOpt("pages", "Its pages", "number");
    QCommandLineOption pageOpt("page", "The page it's at, from 1", "number");
    QCommandLineOption signedOpt("signed", "1 when it's signed", "0|1");
    QCommandLineOption titleOpt("title", "Its name", "title");
    QCommandLineOption viewOpt("view", "Start in a view, for tests: glass, items, feeder, table, phone, saved, saved-pictures, reader, "
                                       "corners, pictures", "view");
    QCommandLineOption shotOpt("screenshot", "Save a picture of the window to FILE once it has settled, then quit (for tests)", "file");
    QCommandLineOption selftestOpt("selftest", "Run the headless checks, with pictures of the results in DIR, and quit", "dir");
    parser.addOptions({deviceOpt, forOpt, pagesOpt, pageOpt, signedOpt, titleOpt, viewOpt, shotOpt, selftestOpt});
    parser.process(app);

    if (parser.isSet(selftestOpt)) return runSelftest(parser.value(selftestOpt));

    // What this start asks for, in the form a later start hands over
    QStringList request;
    if (parser.isSet(deviceOpt)) request << QStringLiteral("--device=") + parser.value(deviceOpt);
    if (parser.isSet(forOpt)) {
        request << QStringLiteral("--for=") + parser.value(forOpt) << QStringLiteral("--pages=") + parser.value(pagesOpt)
                << QStringLiteral("--page=") + parser.value(pageOpt) << QStringLiteral("--signed=") + parser.value(signedOpt)
                << QStringLiteral("--title=") + parser.value(titleOpt);
    }

    QVariantMap test;
    if (parser.isSet(viewOpt)) test["view"] = parser.value(viewOpt);
    if (parser.isSet(shotOpt)) test["screenshot"] = QFileInfo(parser.value(shotOpt)).absoluteFilePath();
    const bool testing = !test.isEmpty();

    // Already running: what this start asks for goes there. Otherwise this window
    // takes the next starts' requests (src/common/instancesocket.h).
    zirah::InstanceSocket instance(QStringLiteral("zirah-scan"));
    if (!testing && instance.handOverOrListen(request, [](const QStringList &more) { ScanApp::instance()->request(more); })) return 0;

    ScanApp::setStart(request, test);

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.loadFromModule("Zirah.Scan", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
