// zirah-terminal: the Zirah terminal.
//   zirah-terminal [--working-directory DIR] [-e COMMAND [ARGS...]]
//   zirah-terminal --shop-box        a repair shop's side: the shop's box (shopbox.h)
#include "zirahapp.h"
#include "shopbox.h"
#include "terminalapp.h"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <csignal>

int main(int argc, char *argv[])
{
    if (argc == 2 && qstrcmp(argv[1], "--shop-box") == 0) return ShopBox::run(argc, argv);
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-terminal");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Terminal"));
    app.setDesktopFileName("org.zirah.Terminal");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");
    // Writing to a terminal whose program has gone must not end the app.
    std::signal(SIGPIPE, SIG_IGN);

    QString directory;
    QStringList command;
    bool directoryGiven = false;
    const QStringList args = app.arguments();
    for (int i = 1; i < args.size(); ++i) {
        const QString &a = args.at(i);
        if (a == "-e" || a == "-x" || a == "--") { command = args.mid(i + 1); break; }
        if ((a == "--working-directory" || a == "-w") && i + 1 < args.size()) { directory = args.at(++i); directoryGiven = true; }
        else if (a.startsWith("--working-directory=")) { directory = a.section('=', 1); directoryGiven = true; }
    }
    // "-e 'ls -l'" (one string) as some launchers pass it
    if (command.size() == 1 && command.first().contains(' ')) command = QProcess::splitCommand(command.first());
    if (directory.isEmpty()) directory = QDir::currentPath();

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    TerminalApp::setEngine(&engine);
    // Started plainly (not for a folder or a command): the tabs from last time
    // come back, when Settings › Behaviour keeps them
    int restored = 0;
    if (command.isEmpty() && !directoryGiven) {
        for (const QVariant &w : TerminalApp::instance()->takeSession()) {
            TerminalApp::instance()->newWindow(QString(), {}, w.toMap());
            ++restored;
        }
    }
    if (restored == 0) TerminalApp::instance()->newWindow(directory, command);
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::snapshotIfAsked();
    return app.exec();
}
