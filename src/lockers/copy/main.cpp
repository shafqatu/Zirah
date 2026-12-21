// zirah-lockers-copy (/usr/libexec/zirah): Lockers' copies in Zirah
// Backup. `zirah-lockers backup|copies|copy-settings|restore …` hands its
// command line to this program (copytool.h has the commands).
#include "copytool.h"

#include <QCoreApplication>
#include <cstdio>

int main(int argc, char *argv[])
{
    // This runs as a systemd service (Lockers' systemd-run, a Zirah Jobs job).
    // Podman keeps the keeper (conmon) of a container it starts inside the
    // service it was started from when INVOCATION_ID is set, and the container
    // would end with this program: one started again after "Stop, then start
    // it", or one put back. Without it, each gets a place of its own (as in
    // zirah-box).
    qunsetenv("INVOCATION_ID");
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-lockers"));
    const QStringList a = app.arguments().mid(1);
    const QString command = a.value(0);
    using namespace lockers::copytool;
    if (command == QLatin1String("backup")) return backupMain(a.mid(1));
    if (command == QLatin1String("copies")) return copiesMain(a.mid(1));
    if (command == QLatin1String("copy-settings")) return settingsMain(a.mid(1));
    if (command == QLatin1String("restore")) return restoreMain(a.mid(1));
    std::fputs("usage:\n"
               "  zirah-lockers backup NAME…                 copy these lockers into Zirah Backup\n"
               "  zirah-lockers copies [--json]               the copies, per locker\n"
               "  zirah-lockers copy-settings NAME COPY       what a copy holds\n"
               "  zirah-lockers restore NAME COPY [--as NEW | --in-place]\n",
               stderr);
    return 2;
}
