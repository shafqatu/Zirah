// zirah-notes: the Zirah text editor, in the spirit of a classic Notepad.
#include "zirahapp.h"
#include "notesapp.h"
#include "textdoc.h"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QUrl>

int main(int argc, char *argv[])
{
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-notes");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Notes"));
    // The app id Wayfire sees: the frame plugin gives org.zirah.* windows
    // the theme's outline, shadow and resize margin around their own title area.
    app.setDesktopFileName("org.zirah.Notes");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    NotesApp::setEngine(&engine);
    NotesApp *notes = NotesApp::instance();

    QStringList files;
    for (const QString &arg : app.arguments().mid(1)) {
        if (arg.startsWith("-")) continue;
        files << (arg.startsWith("file:") ? QUrl(arg).toLocalFile() : QFileInfo(arg).absoluteFilePath());
    }

    // Unsaved text from Notes windows that didn't close properly (a crash, a
    // power cut): reopen it, so nothing typed is lost. With files to open,
    // only the copies of those files come back.
    QStringList recovered = TextDocument::orphanedStashes();
    bool opened = false;
    for (const QString &file : files) {
        QString id;
        for (const QString &r : recovered)
            if (QDir::cleanPath(TextDocument::stashPath(r)) == QDir::cleanPath(file)) { id = r; break; }
        recovered.removeAll(id);
        notes->newWindow(file, id);
        opened = true;
    }
    if (files.isEmpty()) {
        for (const QString &id : recovered) { notes->newWindow(QString(), id); opened = true; }
        if (!opened) notes->newWindow();
    }
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::snapshotIfAsked();
    return app.exec();
}
