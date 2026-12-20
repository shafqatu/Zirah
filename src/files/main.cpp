// ferrix-files: the Ferrix file manager.
#include "activation.h"
#include "cloudsclient.h"
#include "ferrixapp.h"
#include "fileops.h"
#include "fullframes.h"
#include "themeicon.h"
#include "thumbnails.h"
#include "quicklook.h"
#include "oldfile.h"
#include "versionsclient.h"
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QTimer>

int main(int argc, char *argv[])
{
    ferrix::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("ferrix-files");
    app.setOrganizationName("Ferrix");
    app.setApplicationDisplayName(QObject::tr("Files"));
    // The app id Wayfire sees: the frame plugin gives org.ferrix.* windows
    // the theme's outline, shadow and resize margin around their own title area.
    app.setDesktopFileName("org.ferrix.Files");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");
    // Open, Open with and Send to a Nearby Device bring the app forward,
    // also when it's open already (src/common/activation.h)
    ferrix::useActivationTokens();

    QQmlApplicationEngine engine;
    ferrix::registerAppTypes(engine);
    // Apps' icons in Applications, and the generic one for packages without their own
    engine.addImageProvider("themeicon", new ferrix::ThemeIconProvider);
    // Previews of pictures and PDFs (image://thumb/…)
    engine.addImageProvider("thumb", new ThumbnailProvider);
    engine.addImageProvider("page", new PageProvider);   // Quick Look's PDF pages
    engine.addImageProvider("oldpage", new oldfile::PageProvider);   // the shelf of older versions
    registerVersions(engine);
    oldfile::pool()->start([] { oldfile::tidy(); });
    registerClouds(engine);   // the Clouds singleton (cloud drives, src/clouds)
    engine.loadFromModule("Ferrix.Files", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    ferrix::paintWholeFramesForAllWindows();
    // For tests: run one of the window's commands (Main.qml's run(), e.g.
    // "quicklook" on the file given on the command line) once it has settled;
    // FERRIX_SNAPSHOT then takes its picture
    if (const QString command = qEnvironmentVariable("FERRIX_FILES_TEST_RUN"); !command.isEmpty()) {
        QObject *root = engine.rootObjects().constFirst();
        const int delay = qEnvironmentVariableIntValue("FERRIX_FILES_TEST_RUN_DELAY");
        QTimer::singleShot(delay > 0 ? delay : 1500, root, [root, command, &engine] {
            // "copyto FOLDER FILE…" and "moveto FOLDER FILE…": as dragging them there would
            const QStringList words = command.split(u' ');
            if (words.size() > 2 && (words.first() == u"copyto" || words.first() == u"moveto")) {
                auto *ops = engine.singletonInstance<FileOps *>("Ferrix.Files", "FileOps");
                if (words.first() == u"copyto") ops->copyTo(words.mid(2), words.at(1));
                else ops->moveTo(words.mid(2), words.at(1));
                return;
            }
            // Several, a moment apart: "sides:/media/me/STICK;;side:fresh;;side:copy"
            int wait = 0;
            for (const QString &one : command.split(QStringLiteral(";;"))) {
                QTimer::singleShot(wait, root, [root, one] { QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, one)); });
                wait += 900;
            }
        });
    }
    ferrix::snapshotIfAsked();
    return app.exec();
}
