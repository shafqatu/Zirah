// The engine and its D-Bus service on their own, without the window (tests:
// tests/run-tests.sh runs it against tests/peer.py, a LocalSend peer).
#include "engine.h"
#include "service.h"

#include <QCoreApplication>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    Engine engine;
    if (const QString why = engine.start(); !why.isEmpty()) { qCritical("zirah-nearby: %s", qPrintable(why)); return 1; }
    NearbyService service(&engine);
    if (const QString why = service.registerOnBus(); !why.isEmpty()) { qCritical("zirah-nearby: %s", qPrintable(why)); return 1; }
    return app.exec();
}
