// zirah-pictures: Zirah's picture viewer and editor (canvas boards PicturesView
// and PicturesEdit). One copy runs; a second start hands its pictures to the
// running copy over its socket (src/common/instancesocket.h) and ends. It runs
// sealed (src/seal): no D-Bus, no network.
//
//   zirah-pictures [PICTURE | FOLDER]…   show a picture (and its folder)
//   zirah-pictures --thumbnail IN OUT [SIZE]
//                                        a PNG preview of IN for Files (the walled reader:
//                                        Files never reads HEIC, raw or PSD itself)
//   zirah-pictures --size IN            prints "WIDTH HEIGHT" of IN, upright (for Files' details)
//   zirah-pictures --selftest DIR        checks without a screen (developers)
//   zirah-pictures --convert IN OUT [QUALITY]   write a picture as another kind (developers, tests)
//   zirah-pictures --screenshot OUT.png --theme NAME [--dark] --step STEP PICTURE…
//                                        the window at a step of the design, drawn offscreen
#include "app.h"
#include "editsession.h"
#include "enginetest.h"
#include "appactivation.h"
#include "activation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "instancesocket.h"
#include "images.h"
#include "imagesave.h"
#include "loader.h"
#include "seal.h"
#include "selftest.h"

#include <QCommandLineParser>
#include <QImageReader>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImageWriter>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <cstdio>

namespace
{
QString localPath(const QString &arg)
{
    return arg.startsWith(QLatin1String("file:")) ? QUrl(arg).toLocalFile() : QFileInfo(arg).absoluteFilePath();
}
}

int main(int argc, char *argv[])
{
    // Behind zirah-seal's walls first (src/common/seal.h): no session bus,
    // systemd or other programs' sockets in here, no network. Files' previews
    // and sizes get walls of their own: no screen, nothing of the session but
    // the preview's folder
    bool preview = false;
    for (int i = 1; i < argc; ++i)
        if (qstrcmp(argv[i], "--thumbnail") == 0 || qstrcmp(argv[i], "--size") == 0 || qstrcmp(argv[i], "--convert") == 0) preview = true;
    zirah::seal(preview ? "pictures-preview" : "pictures", argc, argv);
    // The tests, screenshots and Files' previews run without a screen
    for (int i = 1; i < argc; ++i) {
        const QByteArray a(argv[i]);
        if ((a == "--selftest" || a == "--screenshot" || a == "--thumbnail" || a == "--size" || a == "--engine-selftest" || a == "--convert") && !qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
            qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-pictures"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    app.setApplicationDisplayName(QObject::tr("Zirah Pictures"));
    app.setDesktopFileName(QStringLiteral("org.zirah.Pictures"));
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));
    // What it opens through zirah-open (Files, Paint, a link) comes forward
    zirah::useActivationTokens();
    Pictures::allowBigPictures();

    QCommandLineParser parser;
    parser.setApplicationDescription(QObject::tr("Zirah Pictures"));
    parser.addHelpOption();
    const QCommandLineOption convertOpt(QStringLiteral("convert"), QObject::tr("Developers: write IN as OUT (the kind from OUT's name): --convert IN OUT [QUALITY]"));
    const QCommandLineOption thumbOpt(QStringLiteral("thumbnail"), QObject::tr("Write a PNG preview of a picture (for Files): --thumbnail IN OUT [SIZE]"));
    const QCommandLineOption sizeOpt(QStringLiteral("size"), QObject::tr("Print a picture's width and height (for Files): --size IN"));
    const QCommandLineOption testOpt(QStringLiteral("selftest"), QObject::tr("Check without a screen, writing pictures to a folder"), QStringLiteral("folder"));
    const QCommandLineOption engineOpt(QStringLiteral("engine-selftest"), QObject::tr("Check the editing engine, writing pictures to a folder"), QStringLiteral("folder"));
    const QCommandLineOption shotOpt(QStringLiteral("screenshot"), QObject::tr("Draw the window to a PNG, offscreen"), QStringLiteral("file"));
    const QCommandLineOption themeOpt(QStringLiteral("theme"), QObject::tr("With --screenshot: the theme"), QStringLiteral("name"), QStringLiteral("Frosted"));
    const QCommandLineOption darkOpt(QStringLiteral("dark"), QObject::tr("With --screenshot: the theme's dark version"));
    const QCommandLineOption stepOpt(QStringLiteral("step"), QObject::tr("With --screenshot: a step of the design (Picture, Folder, Info, Compare, Moving, Slideshow, More, Print, Formats, Adjust, Crop, Looks, Retouch, Mark up, Resize, Export, Many at once)"),
                                     QStringLiteral("step"), QStringLiteral("Picture"));
    parser.addOptions({convertOpt, thumbOpt, sizeOpt, testOpt, engineOpt, shotOpt, themeOpt, darkOpt, stepOpt});
    parser.addPositionalArgument(QStringLiteral("pictures"), QObject::tr("Pictures or a folder to show"), QStringLiteral("[pictures…]"));
    parser.process(app);
    const QStringList args = parser.positionalArguments();

    if (parser.isSet(thumbOpt)) {
        // Run by Files for the kinds it doesn't read itself; this process is behind
        // Zirah Pictures' AppArmor walls (no network, no secrets)
        if (args.size() < 2) return 2;
        const int size = args.size() > 2 ? qBound(16, args.at(2).toInt(), 1600) : 256;
        const QImage img = Pictures::thumbnail(localPath(args.at(0)), size);
        if (img.isNull()) return 1;
        return img.save(args.at(1), "PNG") ? 0 : 1;
    }
    if (parser.isSet(sizeOpt)) {
        // Files' details for the kinds it doesn't read itself, behind the same walls
        if (args.isEmpty()) return 2;
        const QString p = localPath(args.at(0));
        QSize size;
        if (!Pictures::isUnmarkedKind(p)) {   // TGA: no reader may guess (readUnmarkedKind)
            QImageReader r(p);
            r.setAutoTransform(true);
            size = r.size();
            if (size.isValid() && (r.transformation() & QImageIOHandler::TransformationRotate90)) size.transpose();
        }
        if (!size.isValid()) size = Pictures::load(p, 0, 64).size;   // raw, SVG and the rest, the viewer's way
        if (!size.isValid()) return 1;
        std::printf("%d %d\n", size.width(), size.height());
        return 0;
    }
    if (parser.isSet(convertOpt)) {
        if (args.size() < 2) return 2;
        QString err;
        const QImage img = Pictures::readPicture(localPath(args.at(0)), &err);
        if (img.isNull()) { std::fprintf(stderr, "%s\n", qPrintable(err)); return 1; }
        const QString out = localPath(args.at(1));
        const QString kind = Pictures::kindForSuffix(QFileInfo(out).suffix());
        if (!kind.isEmpty()) {
            Pictures::SaveOptions o;
            o.kind = kind;
            o.quality = args.size() > 2 ? args.at(2).toInt() : 90;
            o.originalPath = localPath(args.at(0));
            o.keepLocation = true;
            err = Pictures::savePicture(img, out, o);
        } else {
            QImageWriter w(out);
            if (!w.write(img)) err = w.errorString();
        }
        if (!err.isEmpty()) std::fprintf(stderr, "%s\n", qPrintable(err));
        return err.isEmpty() ? 0 : 1;
    }
    if (parser.isSet(engineOpt)) return Pictures::runEngineSelfTest(parser.value(engineOpt));
    if (parser.isSet(testOpt)) {
        Pictures::PicturesApp::setPersist(false);
        return Pictures::runSelfTest(parser.value(testOpt));
    }

    const bool shot = parser.isSet(shotOpt);
    QStringList paths;
    for (const QString &a : args) paths << localPath(a);

    // A copy is running: it takes the pictures, and this start ends. Otherwise
    // this copy takes the later starts' (src/common/instancesocket.h: no D-Bus,
    // which the walls leave out)
    zirah::InstanceSocket instance(QStringLiteral("zirah-pictures"));
    if (!shot && instance.handOverOrListen(paths, [](const QStringList &more) {
            QStringList usable;
            for (const QString &p : more) {
                const QFileInfo fi(p);
                if (fi.isAbsolute() && (fi.isDir() || (fi.isFile() && Pictures::isPicture(fi.filePath())))) usable << fi.absoluteFilePath();
            }
            Pictures::PicturesApp *running = Pictures::PicturesApp::instance();
            if (usable.isEmpty()) emit running->raiseRequested();
            else emit running->openRequested(usable);
        }))
        return 0;

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider(QStringLiteral("thumb"), new Pictures::ThumbProvider);
    engine.addImageProvider(QStringLiteral("look"), new Pictures::LookProvider);
    engine.addImageProvider(QStringLiteral("checker"), new Pictures::CheckerProvider);
    engine.addImageProvider(QStringLiteral("edit"), new Pictures::EditProvider);
    engine.addImageProvider(QStringLiteral("frame"), new Pictures::FrameProvider);
    Pictures::PicturesApp *pictures = Pictures::PicturesApp::instance();
    if (shot) {
        Pictures::PicturesApp::setPersist(false);
        pictures->setDemo(QVariantMap{{"theme", parser.value(themeOpt)}, {"dark", parser.isSet(darkOpt)}, {"step", parser.value(stepOpt)}});
    }
    // What to show: the pictures given, else the Pictures folder
    if (!paths.isEmpty()) pictures->open(paths.first());
    else if (!shot) pictures->open(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));

    engine.loadFromModule("Zirah.Pictures", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();

    if (shot) {
        const QString out = parser.value(shotOpt);
        const int delay = qEnvironmentVariableIntValue("ZIRAH_PICTURES_SHOT_DELAY") > 0 ? qEnvironmentVariableIntValue("ZIRAH_PICTURES_SHOT_DELAY") : 3500;
        QTimer::singleShot(delay, &app, [out] {
            int rc = 1;
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                if (auto *qw = qobject_cast<QQuickWindow *>(w); qw && qw->isVisible() && qw->objectName() != QLatin1String("pip")) {
                    rc = qw->grabWindow().save(out) ? 0 : 1;
                    break;
                }
            }
            if (rc) std::fprintf(stderr, "zirah-pictures: couldn't save %s\n", qPrintable(out));
            QCoreApplication::exit(rc);
        });
    }
    zirah::snapshotIfAsked();
    return app.exec();
}
