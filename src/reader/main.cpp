// zirah-reader: read, mark up, fill, sign, redact and reshape PDFs; read Markdown.
// One window per session: starting it again (from Files, say) hands the
// files to the running window, where they open as new tabs. That goes over a
// socket of its own in /run/user/<uid>, not D-Bus: Zirah Reader is kept off the
// session bus (its AppArmor profile, zirah.reader), because on Zirah's kernel
// AppArmor can't limit what an app says there, and the session bus can start
// programs (systemd's StartTransientUnit).
#include "activation.h"
#include "bookdocument.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "pageprovider.h"
#include "pdfapp.h"
#include "selftest.h"
#include "pdfdocument.h"
#include "testevents.h"

#include <QCommandLineParser>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QTextStream>
#include <QUrl>

#include "instancesocket.h"
#include "seal.h"

int main(int argc, char *argv[])
{
    // Behind zirah-seal's walls first (src/common/seal.h): no session bus,
    // systemd or other programs' sockets in here, no network at all
    zirah::seal("reader", argc, argv);
    zirah::prepareRendering();
    // --info needs no window, so it works without a display (over SSH, in tests)
    for (int i = 1; i < argc; ++i)
        if (qstrcmp(argv[i], "--info") == 0 && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-reader");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QStringLiteral("Zirah Reader"));
    app.setDesktopFileName("org.zirah.Reader");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");
    // Links and files it opens through zirah-open come forward (src/common/activation.h)
    zirah::useActivationTokens();

    QCommandLineParser parser;
    parser.setApplicationDescription("Read, mark up, sign and reshape PDFs; read Markdown");
    parser.addHelpOption();
    parser.addPositionalArgument("files", "PDF, Markdown or picture files to open", "[files…]");
    QCommandLineOption infoOpt("info", "Print what a PDF holds and quit (for tests)", "file");
    QCommandLineOption viewOpt("view", "Start in a view, for tests: pages, finalize, sign, signature, combine, open, markdown-export, "
                                       "library, library-reading, library-info, library-marks, locked, welcome, book-look, book-contents, "
                                       "book-notes, book-highlight, book-search, pdf-night", "view");
    QCommandLineOption toolOpt("tool", "Start with a markup tool, for tests", "tool");
    QCommandLineOption findOpt("find", "Start with a search, for tests", "text");
    QCommandLineOption pageOpt("page", "Open at a page, counted from 1 (the search box: the part closest in meaning)", "number");
    QCommandLineOption zoomOpt("zoom", "Zoom in percent, for tests", "percent");
    QCommandLineOption demoOpt("demo", "Add sample markup to the first page, for tests");
    QCommandLineOption shotOpt("screenshot", "Save a picture of the window to FILE once it has settled, then quit (for tests)", "file");
    QCommandLineOption selftestOpt("selftest", "Run the headless checks, with pictures of the results in DIR, and quit", "dir");
    // Zirah Scan's pages coming back (through zirah-open): into the PDF waiting as INTO
    QCommandLineOption insertScanOpt("insert-scan", "Pages Zirah Scan made, to put into a PDF (zirah-open passes them on)", "file");
    QCommandLineOption intoOpt("into", "The number of the PDF the scanned pages are for", "number");
    QCommandLineOption whereOpt("where", "after, before or instead", "where");
    QCommandLineOption atOpt("at", "The page they go after, before or in place of", "page");
    parser.addOptions({infoOpt, viewOpt, toolOpt, findOpt, pageOpt, zoomOpt, demoOpt, selftestOpt, shotOpt, insertScanOpt, intoOpt, whereOpt, atOpt});
    parser.process(app);

    if (parser.isSet(selftestOpt)) return runSelftest(parser.value(selftestOpt));
    if (parser.isSet(infoOpt)) {
        QTextStream(stdout) << PdfDocument::describeFile(parser.value(infoOpt));
        return 0;
    }

    QStringList files;
    for (const QString &arg : parser.positionalArguments())
        files << (arg.startsWith("file:") ? QUrl(arg).toLocalFile() : QFileInfo(arg).absoluteFilePath());

    QVariantMap test;
    if (parser.isSet(viewOpt)) test["view"] = parser.value(viewOpt);
    if (parser.isSet(toolOpt)) test["tool"] = parser.value(toolOpt);
    if (parser.isSet(findOpt)) test["find"] = parser.value(findOpt);
    if (parser.isSet(pageOpt)) test["page"] = parser.value(pageOpt).toInt();
    if (parser.isSet(zoomOpt)) test["zoom"] = parser.value(zoomOpt).toInt();
    if (parser.isSet(demoOpt)) test["demo"] = true;
    if (parser.isSet(shotOpt)) test["screenshot"] = QFileInfo(parser.value(shotOpt)).absoluteFilePath();
    const bool testing = !test.isEmpty() || qEnvironmentVariableIsSet("ZIRAH_READER_TEST_EVENTS");
    QStringList request = files;
    if (parser.isSet(insertScanOpt))
        request << "--insert-scan=" + parser.value(insertScanOpt) << "--into=" + parser.value(intoOpt) << "--where=" + parser.value(whereOpt)
                << "--at=" + parser.value(atOpt);

    // Already running: the files go there (as new tabs), and Zirah Scan's pages
    // into the PDF they're for. Otherwise this window takes the next starts'
    // (src/common/instancesocket.h).
    zirah::InstanceSocket instance(QStringLiteral("zirah-reader"));
    if (!testing && instance.handOverOrListen(request, [](const QStringList &more) {
            QStringList paths;
            for (const QString &p : more)
                if (p.startsWith(u'/')) paths << p;
            const QVariantMap scan = PdfApp::scanFrom(more);
            if (!paths.isEmpty() || scan.isEmpty()) PdfApp::instance()->requestOpen(paths);   // (none: come forward)
            PdfApp::instance()->requestScan(scan);
        }))
        return 0;

    PdfApp::setStart(files, test);
    PdfApp::setStartScan(PdfApp::scanFrom(request));
    PdfDocument::setAuthorName(PdfApp::instance()->authorName());

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider("page", new PageProvider);
    engine.addImageProvider("pagenight", new PageProvider(true));
    engine.addImageProvider("book", new BookPageProvider);
    engine.loadFromModule("Zirah.Reader", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    testevents::playIfAsked(qobject_cast<QWindow *>(engine.rootObjects().constFirst()));

    return app.exec();
}
