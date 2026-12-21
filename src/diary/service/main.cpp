// zirah-diaryd: keeps the locker diary (service.h). Runs as root, started by
// systemd (zirah-diaryd.service); what it keeps is in /var/lib/zirah/diary,
// root's alone.
#include "service.h"

#include "../../capture/trust.hpp"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QSocketNotifier>

#include <csignal>
#include <cstdio>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
int g_signal[2] = {-1, -1};
void onSignal(int) { const char c = 1; (void)!::write(g_signal[0], &c, 1); }

// --try UID SECONDS: what's seen of a person's files for a while, on standard
// output, with nothing kept (measuring, and the tests by hand)
int tryOut(QCoreApplication &app, uint uid, int seconds)
{
    diary::WhoIs who;
    diary::Opens opens(&who);
    QString why;
    if (!opens.start(&why)) {
        std::fprintf(stderr, "%s\n", qPrintable(why));
        return 1;
    }
    QObject::connect(&opens, &diary::Opens::opened, &app, [](const diary::Who &w, const QString &path, bool changed, const QDateTime &) {
        std::printf("%s %s %s\n", qPrintable(w.portal ? QStringLiteral("(portal)") : w.key), changed ? "changed" : "opened", qPrintable(path));
        std::fflush(stdout);
    });
    opens.watchPerson(uid, Identities::homeOf(uid));
    QTimer::singleShot(seconds * 1000, &app, &QCoreApplication::quit);
    const int rc = app.exec();
    std::fprintf(stderr, "heard of %lld openings, dropped %d times\n", static_cast<long long>(opens.heard()), opens.missed());
    return rc;
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-diaryd"));
    ::umask(0077);
    if (argc == 4 && std::string_view(argv[1]) == "--try") return tryOut(app, uint(atoi(argv[2])), atoi(argv[3]));

    // Recognised after an add-on has joined /usr too (trust.hpp)
    for (const char *program : {"/usr/bin/zirah-shell", "/usr/bin/zirah-diary", "/usr/bin/zirah-open", "/usr/libexec/xdg-desktop-portal-zirah-apps", "/usr/libexec/zirah/zirah-travel-engine"}) zirah_trust::remember_system_file(program);

    ::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, g_signal);
    QSocketNotifier stop(g_signal[1], QSocketNotifier::Read);
    QObject::connect(&stop, &QSocketNotifier::activated, &app, &QCoreApplication::quit);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGINT, onSignal);

    diary::Service service(qEnvironmentVariable("STATE_DIRECTORY", QStringLiteral("/var/lib/zirah/diary")));
    if (!service.start()) return 1;
    const int rc = app.exec();
    service.stop();
    return rc;
}
