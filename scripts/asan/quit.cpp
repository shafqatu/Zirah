// Put into each program by scripts/asan-check.sh (LD_PRELOAD), never into an
// image: ZIRAH_QUIT_AFTER_MS after it starts, it asks the program to quit the
// normal way (QCoreApplication::quit, queued into the program's own thread),
// so its windows, sockets and helper processes go as they do when a person
// closes it. That is where the memory checker found the faults of 25 Dec
// 2026 (a socket's last signal reaching an object already half gone).
#include <QCoreApplication>
#include <QMetaObject>
#include <chrono>
#include <cstdlib>
#include <thread>
#include <unistd.h>

__attribute__((constructor)) static void zirahQuitLater()
{
    const char *ms = std::getenv("ZIRAH_QUIT_AFTER_MS");
    if (!ms)
        return;
    const int wait = std::atoi(ms);
    std::thread([wait] {
        using namespace std::chrono_literals;
        std::this_thread::sleep_for(std::chrono::milliseconds(wait));
        if (QCoreApplication *app = QCoreApplication::instance())
            QMetaObject::invokeMethod(app, &QCoreApplication::quit, Qt::QueuedConnection);
        // One that doesn't go within 15 s is reported as such (exit 125)
        std::this_thread::sleep_for(15s);
        _exit(125);
    }).detach();
}
