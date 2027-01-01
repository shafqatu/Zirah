// zirah-installer: the window a software package opens in (see installer.h).
//   zirah-installer FILE             the package's window: the app beside Applications
//   zirah-installer --install FILE   the question at once (a package dropped on Applications)
//   zirah-installer --probe FILE     print what Zirah reads from the package, as JSON
//   zirah-installer --windows-part JSON   the card for a part of Windows a Windows program
//                                    needs (zirah-windows starts it: src/windows/parts.h)
#include "activation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "installer.h"
#include "packageinfo.h"
#include "themeicon.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonDocument>
#include <QUrl>
#include <QQmlApplicationEngine>
#include <cstdio>

int main(int argc, char *argv[])
{
    for (int i = 1; i + 1 < argc; ++i) {
        if (qstrcmp(argv[i], "--probe") != 0) continue;
        QCoreApplication app(argc, argv);
        const zirah::PackageInfo info = zirah::checkPackage(QString::fromLocal8Bit(argv[i + 1]));
        std::fputs(QJsonDocument(info.toJson()).toJson(QJsonDocument::Indented).constData(), stdout);
        return info.kind.isEmpty() ? 1 : 0;
    }

    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-installer");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Installer"));
    app.setDesktopFileName("org.zirah.Installer");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");
    // Downloads, the Store and Control Panel, when it opens them, come forward
    zirah::useActivationTokens();

    QCommandLineParser parser;
    parser.setApplicationDescription("Install an app from a software package");
    parser.addHelpOption();
    const QCommandLineOption install("install", "Ask about installing it at once (it was dropped on Applications)");
    const QCommandLineOption probe("probe", "Print what Zirah reads from the package, as JSON");
    QCommandLineOption show("show", "For pictures (with ZIRAH_INSTALLER_SAMPLE=1): show this step with made-up progress "
                                    "(package, store, ask, cant, making, busy, done)", "step");
    show.setFlags(QCommandLineOption::HiddenFromHelp);
    QCommandLineOption part("windows-part", "The card for a part of Windows a Windows program needs (zirah-windows starts it)", "about");
    part.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOptions({install, probe, show, part});
    parser.addPositionalArgument("file", "The software package");
    parser.process(app);
    if (parser.isSet(part)) {
        Installer::setPartStart(parser.value(part));
    } else {
        QString file = parser.positionalArguments().value(0);
        if (file.startsWith(QLatin1String("file://"))) file = QUrl(file).toLocalFile();
        if (file.isEmpty() || !QFileInfo(file).isFile()) {
            std::fprintf(stderr, "zirah-installer: give it a software package\n");
            return 2;
        }
        Installer::setStart(file, parser.isSet(install), parser.value(show));
    }

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider("themeicon", new zirah::ThemeIconProvider);
    engine.loadFromModule("Zirah.Installer", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
