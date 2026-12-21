// zirah-welcome: Welcome, the first start. greetd runs it (as the
// zirah-welcome user, inside cage) instead of the login screen while nobody
// has an account here yet; it makes the first account, sets the computer up
// and logs that person in. See welcome.h and system/.
//   zirah-welcome
// For pictures: --demo (a made-up computer with an encrypted disk), --step
// welcome|region|account|security|key|look|privacy|done, --disk encrypted|nochip|plain,
// --level strict, --size WxH (the whole first-start screen around the window),
// --stick (started from the install stick: install, try or keep), --carried
// (the computer's first start after installing from the stick), --arch arm64|x86_64
#include "zirahapp.h"
#include "fullframes.h"
#include "screens.h"
#include "welcome.h"

#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

// Zirah for Mac: cage, which shows Welcome, has no scale of its own, and
// the Mac's window has two pixels to the point on a Retina screen, so Welcome
// draws itself bigger there, as the login screen does (src/greeter/main.cpp;
// at scale 1 it was half its size in the Mac's window, 17 Dec 2026). 0 on
// other computers, which keep Welcome as it was.
static double macScale()
{
    int widest = 0;
    const QDir drm(QStringLiteral("/sys/class/drm"));
    for (const QString &c : drm.entryList({QStringLiteral("card*-*")}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        QFile status(drm.filePath(c + QStringLiteral("/status"))), modes(drm.filePath(c + QStringLiteral("/modes")));
        if (!status.open(QIODevice::ReadOnly) || !status.readAll().startsWith("connected")) continue;
        if (!modes.open(QIODevice::ReadOnly)) continue;
        widest = std::max(widest, modes.readLine().trimmed().split('x').value(0).toInt());
    }
    return zirah::screens::appleVmScale(widest);
}

int main(int argc, char *argv[])
{
    zirah::prepareRendering();
    if (!qEnvironmentVariableIsSet("QT_SCALE_FACTOR"))
        if (const double s = macScale(); s > 1.01) qputenv("QT_SCALE_FACTOR", QByteArray::number(s, 'f', 2));
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-welcome");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Welcome"));
    app.setDesktopFileName("org.zirah.Welcome");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QCommandLineParser parser;
    parser.setApplicationDescription("Set up this computer at its first start");
    parser.addHelpOption();
    QCommandLineOption demo("demo", "For pictures: a made-up computer, nothing real");
    QCommandLineOption step("step", "For pictures: open this step", "step");
    QCommandLineOption disk("disk", "For pictures: the disk is encrypted, nochip (encrypted, no security chip) or plain", "kind", "encrypted");
    QCommandLineOption level("level", "For pictures: standard or strict", "level");
    QCommandLineOption size("size", "For pictures: the whole screen, WxH", "size");
    QCommandLineOption stick("stick", "For pictures: started from the install stick");
    QCommandLineOption carried("carried", "For pictures: the stick carried the language, keyboard, time zone and Wi-Fi");
    QCommandLineOption arch("arch", "For pictures: the processor, arm64 or x86_64", "arch");
    for (QCommandLineOption *o : {&demo, &step, &disk, &level, &size, &stick, &carried, &arch}) o->setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOptions({demo, step, disk, level, size, stick, carried, arch});
    parser.process(app);
    Welcome::configureStick(parser.isSet(stick), parser.isSet(carried), parser.value(arch));
    const QStringList wh = parser.value(size).split('x');
    Welcome::configure(parser.isSet(demo), parser.value(step), parser.value(disk),
                       wh.size() == 2 ? QSize(wh[0].toInt(), wh[1].toInt()) : QSize());

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.setInitialProperties({{"startLevel", parser.value(level)}});
    engine.loadFromModule("Zirah.Welcome", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
