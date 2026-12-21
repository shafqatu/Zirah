// zirah-install-system: Install Zirah, the window that puts Zirah from the
// install stick onto this computer's disk (see setup.h), and Repair for a
// Zirah that won't start.
//   zirah-install-system             from the start: Before you start
//   zirah-install-system --repair    straight to Repair (the stick's "Repair Zirah" start entry)
//   zirah-install-system --stick [--carry FILE]
//                                     embedded in the stick's first-start screen (Welcome runs it:
//                                     full screen, Welcome's frame and stick steps; see setup.h)
// For pictures: --demo (the design board's computer) and --step before|whole|beside|secureboot|installing|done|repair
#include "zirahapp.h"
#include "fullframes.h"
#include "setup.h"
#include "themeicon.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

int main(int argc, char *argv[])
{
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-install-system");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Install Zirah"));
    app.setDesktopFileName("org.zirah.InstallZirah");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QCommandLineParser parser;
    parser.setApplicationDescription("Install Zirah from this stick onto the computer's disk");
    parser.addHelpOption();
    const QCommandLineOption repair("repair", "Open Repair, for a Zirah that won't start");
    QCommandLineOption demo("demo", "For pictures: the design board's computer, nothing real");
    QCommandLineOption step("step", "For pictures: open this step", "step");
    QCommandLineOption stick("stick", "Inside the stick's first-start screen (Welcome runs it so)");
    QCommandLineOption carry("carry", "What goes to the computer (Welcome's JSON file)", "file");
    demo.setFlags(QCommandLineOption::HiddenFromHelp);
    step.setFlags(QCommandLineOption::HiddenFromHelp);
    stick.setFlags(QCommandLineOption::HiddenFromHelp);
    carry.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOptions({repair, demo, step, stick, carry});
    parser.process(app);
    Setup::configureStick(parser.isSet(stick), parser.value(carry));
    QString start = parser.value(step);
    if (start.isEmpty() && parser.isSet(repair)) start = QStringLiteral("repair");
    Setup::configure(parser.isSet(demo) || qEnvironmentVariableIsSet("ZIRAH_INSTALL_DEMO"), start);

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider("themeicon", new zirah::ThemeIconProvider);
    engine.loadFromModule("Zirah.InstallZirah", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
