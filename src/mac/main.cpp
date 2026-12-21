// zirah-mac: Zirah's side of Zirah for Mac (see macd.h)
#include "macd.h"

#include <QCoreApplication>
#include <csignal>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-mac"));
    std::signal(SIGPIPE, SIG_IGN);
    zirahmac::Service service;
    const QString why = service.start();
    if (!why.isEmpty()) {
        qWarning("zirah-mac: %s", qPrintable(why));
        return 1;
    }
    return app.exec();
}
