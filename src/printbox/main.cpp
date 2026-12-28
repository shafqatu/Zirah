// zirah-printbox: the printer box (docs/design.md, "The printer box").
//
//   zirah-printbox service            the system bus service (service.cpp)
//   zirah-printbox work JOB …          one job, as the service runs it (work.cpp)
//   zirah-printbox update              the daily look for Debian's updates (its timer)
//   zirah-printbox walls               before the box starts: its walls (root)
//   zirah-printbox usb-agent           USB printers into the box (as its account)
//   zirah-printbox look FILE.deb       what the box would make of a driver (JSON)
#include "work.h"

#include <QCoreApplication>

#include <cstdio>
#include <unistd.h>

namespace printbox
{
int service();
int usbAgent();
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const QStringList a = app.arguments().mid(1);
    const QString what = a.value(0);
    auto rootOnly = [] {
        if (getuid() == 0) return true;
        fprintf(stderr, "zirah-printbox: only root\n");
        return false;
    };
    if (what == QLatin1String("service")) return rootOnly() ? printbox::service() : 1;
    if (what == QLatin1String("usb-agent")) return printbox::usbAgent();
    if (what == QLatin1String("look") && a.size() == 2) return printbox::workLook(a.at(1));
    if (!rootOnly()) return 1;
    if (what == QLatin1String("walls")) return printbox::walls();
    if (what == QLatin1String("update")) return printbox::workUpdate(a.contains(QLatin1String("--anyway")));
    if (what == QLatin1String("work")) {
        const QString job = a.value(1);
        if (job == QLatin1String("install") && a.size() == 4) return printbox::workInstall(a.at(2), a.at(3));
        if (job == QLatin1String("add") && a.size() == 7) return printbox::workAdd(a.at(2), a.at(3), a.at(4), a.at(5), a.at(6));
        if (job == QLatin1String("remove-printer") && a.size() == 3) return printbox::workRemovePrinter(a.at(2));
        if (job == QLatin1String("remove-driver") && a.size() == 3) return printbox::workRemoveDriver(a.at(2));
        if (job == QLatin1String("remove-box") && a.size() == 2) return printbox::workRemoveBox();
        if (job == QLatin1String("update")) return printbox::workUpdate(a.contains(QLatin1String("--anyway")));
    }
    fprintf(stderr, "usage: zirah-printbox service | work JOB … | update | walls | usb-agent | look FILE.deb\n");
    return 2;
}
