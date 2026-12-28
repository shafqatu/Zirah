// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-xscreen --app=APPID -- COMMAND…   (/usr/libexec/zirah)
//
// An X screen of one app's own (G2 on the Gaming board; src/common/xscreen.h
// says who gets one). It starts Zirah's xwayland-satellite on a free display
// (:100 and up) inside a network namespace of its own (bubblewrap's
// --unshare-net), so the X server's abstract socket can't be reached from
// anywhere else; only its file /tmp/.X11-unix/X<n> is there, and Flatpak
// hands that to the one app whose DISPLAY names it. Then it runs COMMAND with
// DISPLAY=:<n>, passes Stop on, and when COMMAND ends it ends the X screen and
// takes its files away. Nothing else: no root, no new rights.
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

namespace
{
const char *kSatellite = "/usr/libexec/zirah/xwayland-satellite";
const char *kBwrap = "/usr/bin/bwrap";
volatile sig_atomic_t g_app = 0;

void forward(int sig)
{
    if (g_app > 0) ::kill(pid_t(g_app), sig);
}

bool exists(const std::string &path)
{
    struct stat st{};
    return ::lstat(path.c_str(), &st) == 0;
}

std::string socketOf(int n) { return "/tmp/.X11-unix/X" + std::to_string(n); }
std::string lockOf(int n) { return "/tmp/.X" + std::to_string(n) + "-lock"; }

void sleepMs(int ms)
{
    timespec t{ms / 1000, (ms % 1000) * 1000000L};
    while (::nanosleep(&t, &t) != 0 && errno == EINTR) {}
}

// Ours (made by our uid) only: another account's screen is never touched
void removeOurs(const std::string &path)
{
    struct stat st{};
    if (::lstat(path.c_str(), &st) == 0 && st.st_uid == ::getuid()) ::unlink(path.c_str());
}

// The X screen on display n: its pid once its socket is there, else 0
pid_t startScreen(int n)
{
    const pid_t pid = ::fork();
    if (pid < 0) return 0;
    if (pid == 0) {
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
        const std::string display = ":" + std::to_string(n);
        std::vector<const char *> args{kBwrap, "--unshare-net", "--die-with-parent", "--dev-bind", "/", "/", "--",
                                       kSatellite, display.c_str(), nullptr};
        ::execv(kBwrap, const_cast<char *const *>(args.data()));
        std::perror("zirah-xscreen: bwrap");
        ::_exit(127);
    }
    for (int waited = 0; waited < 10000; waited += 50) {
        int status = 0;
        if (::waitpid(pid, &status, WNOHANG) == pid) return 0;   // gone already (display taken)
        if (exists(socketOf(n))) return pid;
        sleepMs(50);
    }
    ::kill(pid, SIGTERM);
    ::waitpid(pid, nullptr, 0);
    return 0;
}

void stopScreen(pid_t pid, int n)
{
    if (pid <= 0) return;
    ::kill(pid, SIGTERM);
    for (int waited = 0; waited < 3000; waited += 50) {
        if (::waitpid(pid, nullptr, WNOHANG) == pid) { pid = 0; break; }
        sleepMs(50);
    }
    if (pid > 0) { ::kill(pid, SIGKILL); ::waitpid(pid, nullptr, 0); }
    removeOurs(socketOf(n));
    removeOurs(lockOf(n));
}
} // namespace

int main(int argc, char **argv)
{
    int first = -1;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--") == 0) { first = i + 1; break; }
        if (std::strncmp(argv[i], "--app=", 6) != 0) {
            std::fprintf(stderr, "usage: zirah-xscreen --app=APPID -- COMMAND…\n");
            return 2;
        }
    }
    if (first < 0 || first >= argc) {
        std::fprintf(stderr, "usage: zirah-xscreen --app=APPID -- COMMAND…\n");
        return 2;
    }

    // A free display: no socket, no lock file. Two starting at once may pick
    // the same; the second X screen then can't take it and the next is tried
    pid_t screen = 0;
    int n = 100;
    if (::access(kSatellite, X_OK) == 0 && ::access(kBwrap, X_OK) == 0) {
        for (int tries = 0; n < 300 && tries < 8; ++n) {
            if (exists(socketOf(n)) || exists(lockOf(n))) continue;
            ++tries;
            screen = startScreen(n);
            if (screen > 0) break;
        }
    }
    if (screen > 0) ::setenv("DISPLAY", (":" + std::to_string(n)).c_str(), 1);
    else std::fprintf(stderr, "zirah-xscreen: no X screen could start; the app starts without one\n");

    struct sigaction sa{};
    sa.sa_handler = forward;
    ::sigemptyset(&sa.sa_mask);
    for (int sig : {SIGTERM, SIGINT, SIGHUP}) ::sigaction(sig, &sa, nullptr);

    const pid_t app = ::fork();
    if (app < 0) { stopScreen(screen, n); return 1; }
    if (app == 0) {
        struct sigaction dfl{};
        dfl.sa_handler = SIG_DFL;
        for (int sig : {SIGTERM, SIGINT, SIGHUP}) ::sigaction(sig, &dfl, nullptr);
        ::execvp(argv[first], argv + first);
        std::perror("zirah-xscreen");
        ::_exit(127);
    }
    g_app = app;
    int status = 0;
    while (::waitpid(app, &status, 0) < 0 && errno == EINTR) {}
    g_app = 0;
    stopScreen(screen, n);
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 1;
}
