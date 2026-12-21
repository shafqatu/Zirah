// zirah-downloads-bridge: the Zirah Downloads add-on's native-messaging
// host. Firefox starts it (/usr/lib/mozilla/native-messaging-hosts/
// org.zirah.downloads.json) when the add-on connects, talks to it on stdin
// and stdout, and closes stdin when the add-on goes away. It passes big
// downloads on to Zirah Downloads (org.zirah.Downloads on the session bus).
// It has no network code and logs nothing.
//
// Downloads takes a hand-over only from this program (by /proc/PID/exe) whose
// parent is Firefox, so the bridge makes the D-Bus calls itself, stays
// dumpable (other programs of the same user can't read /proc/PID/exe of a
// process that isn't), and refuses to run under anything but Firefox.
//
// Chrome-type browsers from the Zirah Store (Flatpak) can't start it from
// their sandbox: zirah-browser-shim inside it connects to Zirah's browser
// socket, zirah-browser-host checks the browser and becomes this program
// (src/browser-helpers):
//
//     zirah-downloads-bridge --browser <app id> chrome-extension://<id>/
//
// with that connection as stdin and stdout. Its parent is then systemd, not
// Firefox: every call hands Downloads the connection first (SpeakFor), and
// Downloads reads the browser's sandbox itself.
//
// Test builds (the zirah-downloads-bridge-test target, never installed) also
// read ZIRAH_DOWNLOADS_TEST_PARENT (the program to accept as the parent) and
// ZIRAH_DOWNLOADS_TEST_TIMEOUT_MS (one call's wait; then no waiting for a
// slow start unless ZIRAH_DOWNLOADS_TEST_WAIT_MS says how long). The
// installed program has none of them.
#include "bridge.h"
#include "framing.h"
#include "look.h"

#include <QCoreApplication>
#include <QString>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef ZIRAH_FIREFOX_EXE
#define ZIRAH_FIREFOX_EXE "/usr/lib/firefox-esr/firefox-esr"
#endif

namespace
{
constexpr const char *kAddonId = "downloads@zirah";

void quiet(QtMsgType type, const QMessageLogContext &, const QString &)
{
    // Firefox copies a host's stderr into its Browser Console: say nothing.
    if (type == QtFatalMsg) std::abort();
}

QByteArray exeOf(pid_t pid)
{
    char path[64];
    std::snprintf(path, sizeof path, "/proc/%d/exe", int(pid));
    char target[4096];
    const ssize_t n = ::readlink(path, target, sizeof target - 1);
    return n > 0 ? QByteArray(target, qsizetype(n)) : QByteArray();
}

/** Our parent is Firefox's own program (or, after Firefox was updated while running, its replaced file). */
bool parentIsFirefox()
{
    QByteArray firefox = ZIRAH_FIREFOX_EXE;
#ifdef ZIRAH_DOWNLOADS_BRIDGE_TEST
    if (const char *test = std::getenv("ZIRAH_DOWNLOADS_TEST_PARENT"); test && *test) firefox = test;
#endif
    const QByteArray parent = exeOf(::getppid());
    return !parent.isEmpty() && (parent == firefox || parent == firefox + " (deleted)");
}

/** A Chrome-type browser's name, as Files says who saved a download (the ids are ../browser-helpers/browsers.h's). */
QString browserName(const char *id)
{
    static const struct { const char *id, *name; } names[] = {{"org.chromium.Chromium", "Chromium"},
                                                              {"com.google.Chrome", "Google Chrome"},
                                                              {"com.microsoft.Edge", "Microsoft Edge"},
                                                              {"com.brave.Browser", "Brave"}};
    for (const auto &n : names)
        if (std::strcmp(n.id, id) == 0) return QString::fromLatin1(n.name);
    return QString::fromUtf8(id);
}

int callTimeout()
{
#ifdef ZIRAH_DOWNLOADS_BRIDGE_TEST
    if (const char *test = std::getenv("ZIRAH_DOWNLOADS_TEST_TIMEOUT_MS"); test && std::atoi(test) > 0) return std::atoi(test);
#endif
    return zirah::downloads::Bridge::kCallTimeoutMs;
}

int startWait()
{
#ifdef ZIRAH_DOWNLOADS_BRIDGE_TEST
    if (const char *test = std::getenv("ZIRAH_DOWNLOADS_TEST_WAIT_MS"); test && std::atoi(test) > 0) return std::atoi(test);
    if (const char *test = std::getenv("ZIRAH_DOWNLOADS_TEST_TIMEOUT_MS"); test && std::atoi(test) > 0) return std::atoi(test);
#endif
    return zirah::downloads::Bridge::kStartWaitMs;
}
}

int main(int argc, char *argv[])
{
    qInstallMessageHandler(quiet);
    // A Chrome-type browser's extension, through zirah-browser-host: stdin
    // and stdout are one socket, whose far end Downloads reads itself
    struct stat in{};
    const bool chromeType = argc == 4 && std::strcmp(argv[1], "--browser") == 0;
    if (chromeType && (::fstat(0, &in) != 0 || !S_ISSOCK(in.st_mode))) return 2;
    if (!chromeType && (::isatty(0) || ::isatty(1))) {
        std::fputs("zirah-downloads-bridge: Firefox starts this for the Zirah Downloads add-on; it isn't run by hand.\n", stderr);
        return 2;
    }
    // Firefox passes the host manifest's path and the id of the add-on that
    // connected. The manifest already allows only ours; check anyway.
    if (!chromeType && (argc < 3 || std::strcmp(argv[2], kAddonId) != 0)) return 2;
    if (!chromeType && !parentIsFirefox()) {
        std::fputs("zirah-downloads-bridge: only Firefox (" ZIRAH_FIREFOX_EXE ") may start this.\n", stderr);
        return 2;
    }

    // No core files (one could hold a site's cookies). This doesn't make the
    // process non-dumpable, which Downloads needs it not to be.
    const struct rlimit none{0, 0};
    ::setrlimit(RLIMIT_CORE, &none);
    std::signal(SIGPIPE, SIG_IGN);
    const int flags = ::fcntl(0, F_GETFL);
    if (flags < 0 || ::fcntl(0, F_SETFL, flags | O_NONBLOCK) < 0) return 1;

    QCoreApplication app(argc, argv);
    app.setApplicationName("zirah-downloads-bridge");

    zirah::downloads::Framing io(0, 1);
    zirah::passwords::LookWatcher look;
    zirah::downloads::Bridge bridge(io, look, callTimeout(), startWait());
    if (chromeType) {
        bridge.speakFor(0);
        bridge.setBrowser(browserName(argv[2]));
    }

    io.onMessage = [&bridge](QByteArray &json) { bridge.handle(json); };
    io.onOversized = [&bridge](quint32 length) { bridge.oversized(length); };
    io.onClosed = [&app] { app.quit(); };
    look.onChanged = [&bridge] { bridge.lookChanged(); };

    return app.exec();
}
