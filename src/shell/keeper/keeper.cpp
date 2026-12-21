// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-desktop-keeper: starts the desktop (zirah-shell) and starts it again
// when it stops by itself. Open apps have nothing to do with the desktop's
// program, so they stay as they are. Started by Wayfire (wayfire.ini's
// autostart), as the person, in their login session: the desktop is trusted by
// its session's Wayfire (src/capture/program.cpp), not by who started it, so
// this program has no rights of its own and needs none.
//
//   zirah-desktop-keeper [DESKTOP [STRIP]]     (other programs: for the tests)
//
//   - The desktop drew itself this time (zirah-desktop-ready) and then stopped:
//     the next one is told (ZIRAH_SHELL_STOPPED=SIGNAL) and the professor says
//     so. One that stops earlier is only a longer wait behind the wait screen.
//   - Three starts again in five minutes (rules.h), the last one drawn without
//     the graphics chip. After that a strip at the top of the screen says the
//     desktop keeps stopping, with the ways on (zirah-wait-screen --stopped):
//     the apps under it can still be used and their work saved.
//   - Signing out, shutting down or Wayfire gone: nothing is started again.
//
// No Qt: it has to be there when Qt is what fails, and it stays small (a few
// hundred kB) for as long as someone is signed in.
#include "rules.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

namespace
{
using zirahkeeper::Rules;
// What the strip ends with (src/greeter/stopped.cpp)
constexpr int kAgain = 10, kSignOut = 11, kRestart = 12;

int g_signals = -1;
sigset_t g_before;        // the signals as they were, for what's started
bool g_over = false;      // the session is ending

long long now()
{
    timespec t{};
    ::clock_gettime(CLOCK_BOOTTIME, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

std::string env(const char *name)
{
    const char *v = std::getenv(name);
    return v ? v : "";
}

std::string readyFile()
{
    const std::string run = env("XDG_RUNTIME_DIR");
    return run.empty() || run[0] != '/' ? std::string() : run + "/zirah-desktop-ready";
}

// Is there still a Wayfire to show a desktop on?
bool compositorThere()
{
    std::string path = env("WAYLAND_DISPLAY");
    if (path.empty()) return false;
    if (path[0] != '/') path = env("XDG_RUNTIME_DIR") + "/" + path;
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    if (path.size() >= sizeof a.sun_path) return false;
    std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    const bool there = ::connect(fd, reinterpret_cast<sockaddr *>(&a), sizeof a) == 0;
    ::close(fd);
    return there;
}

// Waits up to `ms` (-1: for ever) for a signal. True when a child ended;
// told to end: g_over
bool waitFor(long long ms)
{
    pollfd p{g_signals, POLLIN, 0};
    const int n = ::poll(&p, 1, ms < 0 ? -1 : int(ms));
    bool child = false;
    if (n > 0) {
        signalfd_siginfo si{};
        while (::read(g_signals, &si, sizeof si) == sizeof si) {
            if (si.ssi_signo == SIGCHLD) child = true;
            else g_over = true;
        }
    }
    return child;
}

pid_t start(const char *program, const char *argument, int stopped, bool plainly)
{
    const pid_t pid = ::fork();
    if (pid != 0) return pid;
    ::sigprocmask(SIG_SETMASK, &g_before, nullptr);
    if (stopped >= 0) ::setenv("ZIRAH_SHELL_STOPPED", std::to_string(stopped).c_str(), 1);
    else ::unsetenv("ZIRAH_SHELL_STOPPED");
    if (plainly) ::setenv("QT_QUICK_BACKEND", "software", 1);
    ::execl(program, program, argument, static_cast<char *>(nullptr));
    std::fprintf(stderr, "zirah-desktop-keeper: can't start %s: %s\n", program, std::strerror(errno));
    ::_exit(127);
}

// Until it has ended; its wait status. Told to end meanwhile: it is too.
int waitOut(pid_t pid)
{
    bool asked = false;
    long long by = 0;
    for (;;) {
        int status = 0;
        const pid_t p = ::waitpid(pid, &status, WNOHANG);
        if (p == pid) return status;
        if (p < 0 && errno == ECHILD) return 0;
        if (g_over && !asked) {
            asked = true;
            by = now() + 5000;
            ::kill(pid, SIGTERM);
        } else if (asked && by && now() > by) {
            by = 0;
            ::kill(pid, SIGKILL);
        }
        waitFor(asked ? 200 : -1);
    }
}

void run(const std::initializer_list<const char *> words)
{
    char *argv[8] = {};
    int n = 0;
    for (const char *w : words) if (n < 7) argv[n++] = const_cast<char *>(w);
    const pid_t pid = ::fork();
    if (pid == 0) {
        ::sigprocmask(SIG_SETMASK, &g_before, nullptr);
        ::execvp(argv[0], argv);
        ::_exit(127);
    }
    if (pid > 0) waitOut(pid);
}
}

int main(int argc, char **argv)
{
    const char *desktop = argc > 1 ? argv[1] : "/usr/bin/zirah-shell";
    const char *strip = argc > 2 ? argv[2] : "/usr/bin/zirah-wait-screen";

    sigset_t mine;
    sigemptyset(&mine);
    for (int s : {SIGCHLD, SIGTERM, SIGINT, SIGHUP}) sigaddset(&mine, s);
    ::sigprocmask(SIG_BLOCK, &mine, &g_before);
    g_signals = ::signalfd(-1, &mine, SFD_CLOEXEC | SFD_NONBLOCK);
    if (g_signals < 0) {
        // Nothing to keep it with, but a desktop all the same
        ::sigprocmask(SIG_SETMASK, &g_before, nullptr);
        ::execl(desktop, desktop, static_cast<char *>(nullptr));
        return 127;
    }

    Rules rules;
    int stopped = -1;
    bool plainly = false;
    while (!g_over) {
        const long long began = now();
        const pid_t pid = start(desktop, nullptr, stopped, plainly);
        const int status = pid > 0 ? waitOut(pid) : 0;
        if (g_over || !compositorThere()) break;

        const int signal = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
        const std::string ready = readyFile();
        const bool drawn = !ready.empty() && ::access(ready.c_str(), F_OK) == 0;
        std::fprintf(stderr, "zirah-desktop-keeper: the desktop stopped after %.1f s (%s %d), %s\n", double(now() - began) / 1000,
                     signal ? "signal" : "exit", signal ? signal : WEXITSTATUS(status), drawn ? "drawn" : "not drawn yet");
        stopped = drawn ? signal : -1;
        long long wait = rules.stopped(now());
        plainly = rules.plainly();

        if (wait < 0) {
            // It won't stay: the wait screen goes if it's still there, and the person is told
            if (!drawn && !ready.empty())
                if (const int fd = ::open(ready.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600); fd >= 0) ::close(fd);
            std::fprintf(stderr, "zirah-desktop-keeper: it keeps stopping; asking what to do\n");
            const pid_t s = start(strip, "--stopped", -1, false);
            const int said = s > 0 ? waitOut(s) : 0;
            if (g_over || !compositorThere()) break;
            switch (WIFEXITED(said) ? WEXITSTATUS(said) : -1) {
            case kAgain: wait = 0; break;
            case kSignOut: {
                const std::string id = env("XDG_SESSION_ID");
                if (id.empty()) run({"loginctl", "terminate-user", std::to_string(::getuid()).c_str()});
                else run({"loginctl", "terminate-session", id.c_str()});
                wait = 15000;     // (it wasn't done: a desktop after all)
                break;
            }
            case kRestart: run({"systemctl", "reboot", "--no-wall"}); wait = 60000; break;
            default: wait = 30000; break;      // nothing could be shown: never leave the screen empty for good
            }
            rules.again();
            plainly = false;
            stopped = -1;
        }
        for (const long long until = now() + wait; !g_over && now() < until;) waitFor(until - now());
        if (!compositorThere()) break;
    }
    return 0;
}
