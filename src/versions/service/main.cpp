// zirah-versiond: keeps older versions of people's files (service.h). Runs
// as root, started by systemd (zirah-versiond.service); everything it keeps
// is in /var/lib/zirah/versions, root's alone.
#include "service.h"

#include <QCoreApplication>
#include <QSocketNotifier>

#include <csignal>
#include <cstddef>
#include <cstring>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace
{
int g_signal[2] = {-1, -1};
void onSignal(int) { const char c = 1; (void)!::write(g_signal[0], &c, 1); }

// "Still answering", to systemd: without it for a while, systemd ends the
// service, and the kernel lets every waiting program through
void alive()
{
    static const QByteArray to = qgetenv("NOTIFY_SOCKET");
    if (to.isEmpty() || size_t(to.size()) >= sizeof(sockaddr_un::sun_path)) return;
    static const int fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    std::memcpy(a.sun_path, to.constData(), size_t(to.size()));
    if (to.startsWith('@')) a.sun_path[0] = '\0';
    (void)::sendto(fd, "WATCHDOG=1", 10, MSG_NOSIGNAL, reinterpret_cast<sockaddr *>(&a), socklen_t(offsetof(sockaddr_un, sun_path) + size_t(to.size())));
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-versiond"));
    // Thousands of files are held open, as places only
    rlimit files{};
    if (::getrlimit(RLIMIT_NOFILE, &files) == 0) {
        files.rlim_cur = files.rlim_max;
        ::setrlimit(RLIMIT_NOFILE, &files);
    }
    ::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, g_signal);
    QSocketNotifier stop(g_signal[1], QSocketNotifier::Read);
    QObject::connect(&stop, &QSocketNotifier::activated, &app, &QCoreApplication::quit);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGINT, onSignal);

    versions::Service service(qEnvironmentVariable("STATE_DIRECTORY", QStringLiteral("/var/lib/zirah/versions")));
    if (!service.start(alive)) return 1;
    return app.exec();
}
