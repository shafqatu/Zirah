// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-reader-scanhelper: scanners and phone scanning for Zirah Reader, which
// itself has no network (helper.h has why, and the protocol).
#include "helper.h"

#include <QCoreApplication>
#include <QHostAddress>

#include <csignal>
#include <cstdio>
#include <sys/stat.h>

int main(int argc, char *argv[])
{
    // Pages and scans are the person's own: only their account may read them
    umask(077);
    // Zirah Reader going away shows as stdin closing; a write to it then mustn't kill
    std::signal(SIGPIPE, SIG_IGN);

    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("zirah-reader-scanhelper"));

    QHostAddress testAddress;
    const QStringList args = QCoreApplication::arguments();
    for (qsizetype i = 1; i < args.size(); ++i) {
        if (args[i] == QLatin1String("--test-address") && i + 1 < args.size()) {
            // For tests: serve phones on this address without asking the
            // security service. Loopback only, so it can never open a door
            // to a real network without the trusted-network check.
            testAddress = QHostAddress(args[++i]);
            if (!testAddress.isLoopback()) {
                std::fprintf(stderr, "zirah-reader-scanhelper: --test-address takes a loopback address\n");
                return 2;
            }
        } else {
            std::fprintf(stderr, "Usage: zirah-reader-scanhelper [--test-address 127.0.0.1]\n"
                                 "Started by Zirah Reader; commands on stdin, events on stdout, one JSON object a line.\n");
            return 2;
        }
    }

    Helper helper(testAddress);
    helper.start();
    return app.exec();
}
