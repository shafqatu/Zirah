// zirah-earbuds: the service (user unit zirah-earbuds.service, D-Bus
// org.zirah.Earbuds). See service.h and ../README.md.
#include "service.h"

#include <QCoreApplication>

#include <csignal>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-earbuds"));
    std::signal(SIGPIPE, SIG_IGN);
    earbuds::Service service;
    if (const QString why = service.start(); !why.isEmpty()) {
        qWarning("zirah-earbuds: %s", qPrintable(why));
        return 1;
    }
    return app.exec();
}
