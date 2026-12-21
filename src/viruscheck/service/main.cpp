// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-virusd: the service behind "Check for viruses" (virusd.h). Runs as
// root with no rights but to read what it keeps; D-Bus starts it.
//   --tidy   deletes what has been locked away for 30 days (zirah-viruses-tidy.timer)
#include "virusd.h"

#include <QCoreApplication>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-virusd"));
    if (app.arguments().contains(QStringLiteral("--tidy"))) return Viruses::tidy();
    Viruses service;
    return service.start() ? app.exec() : 1;
}
