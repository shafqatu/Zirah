// zirah-spelld: Zirah's spelling service (src/spell/service/server.h). Started
// by zirah-spell.socket when an app first checks a word; it ends by itself
// after two minutes with nobody connected.
//
//   zirah-spelld [--socket PATH] [--dicts DIR] [--config DIR] [--home DIR] [--catalog DIR]
//
// (the options are for tests: by default $XDG_RUNTIME_DIR/zirah-spell/socket,
// /usr/share/hunspell, ~/.config/zirah, the home folder and the add-on catalog,
// /usr/share/zirah/addons)
#include "server.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>

#include <cstdio>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("zirah-spelld"));
    QCommandLineParser p;
    p.addOption({QStringLiteral("socket"), QStringLiteral("Listen here"), QStringLiteral("PATH")});
    p.addOption({QStringLiteral("dicts"), QStringLiteral("hunspell's lists"), QStringLiteral("DIR")});
    p.addOption({QStringLiteral("config"), QStringLiteral("Zirah's settings folder"), QStringLiteral("DIR")});
    p.addOption({QStringLiteral("home"), QStringLiteral("The home folder (Office's and Firefox's lists)"), QStringLiteral("DIR")});
    p.addOption({QStringLiteral("catalog"), QStringLiteral("The add-on catalog (its language packs)"), QStringLiteral("DIR")});
    p.process(app);

    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QString socket = p.isSet(QStringLiteral("socket")) ? p.value(QStringLiteral("socket")) : runtime + QStringLiteral("/zirah-spell/socket");
    const QString config = p.isSet(QStringLiteral("config")) ? p.value(QStringLiteral("config"))
                                                             : QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah");
    const QString home = p.isSet(QStringLiteral("home")) ? p.value(QStringLiteral("home")) : QDir::homePath();
    const QString dicts = p.isSet(QStringLiteral("dicts")) ? p.value(QStringLiteral("dicts")) : QStringLiteral("/usr/share/hunspell");

    const QString catalog = p.isSet(QStringLiteral("catalog")) ? p.value(QStringLiteral("catalog")) : QStringLiteral("/usr/share/zirah/addons");

    zirah::spell::Server server(config, home, dicts, catalog);
    if (!server.listen(socket)) {
        std::fprintf(stderr, "zirah-spelld: can't listen on %s\n", qPrintable(socket));
        return 1;
    }
    return app.exec();
}
