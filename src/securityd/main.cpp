// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-securityd: Zirah's security service (see service.h). Runs as root,
// started by systemd (zirah-securityd.service).
#include "downloadwatch.h"
#include "fingerbroker.h"
#include "service.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QSocketNotifier>

#include <csignal>
#include <sys/socket.h>
#include <unistd.h>

namespace {
int g_signalFd[2] = {-1, -1};
void onSignal(int) { const char c = 1; (void)!::write(g_signalFd[0], &c, 1); }
}   // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-securityd"));

    // Stop cleanly on SIGTERM: answer open questions and save the day's counts.
    // The pair is the service's alone (close-on-exec): a program it starts
    // (nft, tailscale, systemd-run...) would otherwise have both ends, and a
    // byte written to either would stop the service as cleanly as SIGTERM,
    // with 0, so systemd wouldn't start it again (Restart=on-failure)
    ::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, g_signalFd);
    QSocketNotifier notifier(g_signalFd[1], QSocketNotifier::Read);
    QObject::connect(&notifier, &QSocketNotifier::activated, &app, [] {
        char c;
        (void)!::read(g_signalFd[1], &c, 1);
        QCoreApplication::quit();
    });
    std::signal(SIGTERM, onSignal);
    std::signal(SIGINT, onSignal);

    Service service;
    if (!service.start()) return 1;
    // Fingerprint login: "password or finger" and its rules (fingerbroker.h),
    // when the image has fprintd
    FingerBroker fingers([&service] { return service.level(); }, [&service] { return service.remoteViewing(); });
    fingers.rests = [&service](uint uid) { return service.fingerRests(uid); };
    if (QFileInfo::exists(QStringLiteral("/usr/libexec/fprintd"))) {
        service.onLevelChanged = [&fingers] { fingers.levelChanged(); };
        fingers.start();
    }
    // Big downloads apps in Linux boxes and store apps save into Downloads,
    // for Zirah Downloads to list and check (downloadwatch.h)
    DownloadWatch downloads;
    downloads.start();
    const int rc = app.exec();
    service.stop();
    return rc;
}
