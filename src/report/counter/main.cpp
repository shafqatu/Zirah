// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-weekly: counts for the professor's weekly report (../CONTRACT.md), as
// the person, for that person only. Run by zirah-weekly.timer and by the shell
// before it shows a report.
//   zirah-weekly          count what isn't counted yet
//   zirah-weekly forget   take the names of sites out of every report
#include "count.h"

#include <QCoreApplication>
#include <QDir>
#include <QLockFile>

#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>

int main(int argc, char *argv[])
{
    ::umask(0077);
    if (::getuid() == 0) {
        std::fprintf(stderr, "zirah-weekly: run it as the person it's for\n");
        return 2;
    }
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-weekly"));
    const QStringList args = app.arguments().mid(1);
    if (args.size() > 1 || (args.size() == 1 && args.first() != QLatin1String("forget") && args.first() != QLatin1String("count"))) {
        std::fprintf(stderr, "usage: zirah-weekly [count|forget]\n");
        return 2;
    }
    ::setpriority(PRIO_PROCESS, 0, 10);

    const weekly::Store store;
    if (!QDir().mkpath(store.folder())) {
        std::fprintf(stderr, "zirah-weekly: there's no room for the report's days\n");
        return 1;
    }
    QLockFile lock(store.folder() + QStringLiteral("/count.lock"));
    lock.setStaleLockTime(10 * 60 * 1000);
    if (!lock.tryLock(60000)) return 0;               // one round at a time; that one counts for this one too
    weekly::Gather gather;
    if (args.value(0) == QLatin1String("forget")) {
        store.forgetNames(gather.now().date());
        return 0;
    }
    const weekly::Round r = weekly::count(store, gather);
    if (r.why == QLatin1String("clock")) std::printf("The clock isn't right yet: nothing counted\n");
    else if (r.why == QLatin1String("off")) std::printf("The report is off: nothing counted\n");
    else std::printf("Counted %d days, made %d weeks\n", r.days, r.weeks);
    return 0;
}
