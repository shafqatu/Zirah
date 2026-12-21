// zirah-pim: Zirah's calendars and contacts service, one per person
// (service.h). Started with the session by systemd (zirah-pim.service), it
// starts again behind zirah-seal's walls (spec "pim": the network, its two
// sockets' folders and the keyring's socket; no screen, no session bus).
//
//   zirah-pim              the service
//   zirah-pim --check      open the store and quit (the image's self-test)
#include "seal.h"
#include "service.h"

#include <QCoreApplication>

#include <cstdio>
#include <cstring>

int main(int argc, char *argv[])
{
    zirah::seal("pim", argc, argv);
    QCoreApplication app(argc, argv);
    app.setApplicationName("zirah-pim");
    app.setOrganizationName("Zirah");
    PimService service;
    QString error;
    if (!service.start(&error)) {
        std::fprintf(stderr, "zirah-pim: %s\n", qPrintable(error));
        return 1;
    }
    if (argc > 1 && std::strcmp(argv[1], "--check") == 0) {
        std::printf("zirah-pim: store and sockets ready\n");
        return 0;
    }
    return app.exec();
}
