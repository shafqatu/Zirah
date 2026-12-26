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
#include <string_view>
#include <vector>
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

// The keeper's own environment, with the desktop's two words set or taken out
std::vector<std::string> environmentFor(int stopped, bool plainly)
{
    std::vector<std::string> out;
    for (char **e = environ; e && *e; ++e) {
        const std::string_view v(*e);
        if (v.starts_with("ZIRAH_SHELL_STOPPED=") || (plainly && v.starts_with("QT_QUICK_BACKEND="))) continue;
        out.emplace_back(v);
    }
    if (stopped >= 0) out.push_back("ZIRAH_SHELL_STOPPED=" + std::to_string(stopped));
    if (plainly) out.push_back("QT_QUICK_BACKEND=software");
    return out;
}

// Everything the started program needs is made before fork(): after it the
// child only calls what is safe there (async-signal-safe: no malloc, no
// setenv, no stdio). A keeper with a thread in it (the memory checker's
// preloaded one, scripts/asan/quit.cpp) otherwise had a child stuck between
// fork() and exec() on a lock that thread held, for good: 26 Dec 2026, still
// there 70 minutes later after the keeper itself had gone.
pid_t spawn(const std::vector<std::string> &args, const std::vector<std::string> &environment)
{
    std::vector<char *> argv, envp;
    for (const std::string &a : args) argv.push_back(const_cast<char *>(a.c_str()));
    argv.push_back(nullptr);
    for (const std::string &e : environment) envp.push_back(const_cast<char *>(e.c_str()));
    envp.push_back(nullptr);
    const std::string failed = "zirah-desktop-keeper: can't start " + args.front() + "\n";
    const pid_t pid = ::fork();
    if (pid != 0) return pid;
    ::sigprocmask(SIG_SETMASK, &g_before, nullptr);
    ::execve(argv[0], argv.data(), envp.data());
    [[maybe_unused]] const ssize_t said = ::write(STDERR_FILENO, failed.data(), failed.size());
    ::_exit(127);
}

pid_t start(const char *program, const char *argument, int stopped, bool plainly)
{
    std::vector<std::string> args{program};
    if (argument) args.emplace_back(argument);
    return spawn(args, environmentFor(stopped, plainly));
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

// (a whole path: no search of PATH after fork())
void run(const std::vector<std::string> &words)
{
    std::vector<std::string> environment;
    for (char **e = environ; e && *e; ++e) environment.emplace_back(*e);
    const pid_t pid = spawn(words, environment);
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
                if (id.empty()) run({"/usr/bin/loginctl", "terminate-user", std::to_string(::getuid())});
                else run({"/usr/bin/loginctl", "terminate-session", id});
                wait = 15000;     // (it wasn't done: a desktop after all)
                break;
            }
            case kRestart: run({"/usr/bin/systemctl", "reboot", "--no-wall"}); wait = 60000; break;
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
