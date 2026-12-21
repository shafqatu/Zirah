// zirah-passwords-bridge: the Zirah Passwords add-on's native-messaging
// host. Firefox starts it (/usr/lib/mozilla/native-messaging-hosts/
// org.zirah.passwords.json) when the add-on connects, talks to it on stdin
// and stdout, and closes stdin when the add-on goes away. It answers from
// the Zirah keyring (org.zirah.Keyring, through the keyring's client
// library). It has no network code and logs nothing.
//
// It must be started by Firefox itself and stay dumpable: the keyring names
// whoever asks by /proc/PID/exe and, for a helper like this one, by the app
// that started it ("Firefox ESR wants to fill your password for …"); it
// can't read either for a process that made itself non-dumpable.
//
// Chrome-type browsers from the Zirah Store (Flatpak) can't start it: their
// sandbox has none of Zirah's programs. There, zirah-browser-shim inside
// the sandbox connects to Zirah's browser socket, zirah-browser-host checks
// the browser and becomes this program (src/browser-helpers):
//
//     zirah-passwords-bridge --browser <app id> chrome-extension://<id>/
//
// with that connection as stdin and stdout. Then the keyring can't tell the
// browser from the process tree (the parent is systemd), so every call hands
// it the connection (Client::speakFor) and it reads the browser's sandbox
// itself. The messages are the same.
#include "bridge.h"
#include "framing.h"
#include "look.h"

#include <keyringclient.h>

#include <QCoreApplication>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
constexpr const char *kAddonId = "passwords@zirah";

void quiet(QtMsgType type, const QMessageLogContext &, const QString &)
{
    // Firefox copies a host's stderr into its Browser Console: say nothing.
    if (type == QtFatalMsg) std::abort();
}
}

int main(int argc, char *argv[])
{
    qInstallMessageHandler(quiet);
    // A Chrome-type browser's extension, through zirah-browser-host: stdin
    // and stdout are one socket, whose far end the keyring reads itself
    struct stat in{};
    const bool chromeType = argc == 4 && std::strcmp(argv[1], "--browser") == 0;
    if (chromeType && (::fstat(0, &in) != 0 || !S_ISSOCK(in.st_mode))) return 2;
    if (!chromeType && (::isatty(0) || ::isatty(1))) {
        std::fputs("zirah-passwords-bridge: Firefox starts this for the Zirah Passwords add-on; it isn't run by hand.\n", stderr);
        return 2;
    }
    // Firefox passes the host manifest's path and the id of the add-on that
    // connected. The manifest already allows only ours; check anyway.
    if (!chromeType && (argc < 3 || std::strcmp(argv[2], kAddonId) != 0)) return 2;

    // No core files (one could hold a password). This doesn't make the
    // process non-dumpable, which the keyring needs it not to be.
    const struct rlimit none{0, 0};
    ::setrlimit(RLIMIT_CORE, &none);
    std::signal(SIGPIPE, SIG_IGN);
    const int flags = ::fcntl(0, F_GETFL);
    if (flags < 0 || ::fcntl(0, F_SETFL, flags | O_NONBLOCK) < 0) return 1;

    QCoreApplication app(argc, argv);
    app.setApplicationName("zirah-passwords-bridge");

    zirah::passwords::Framing io(0, 1);
    zirah::passwords::LookWatcher look;
    zirah::keyring::Client keyring;
    if (chromeType) keyring.speakFor(0);
    zirah::passwords::Bridge bridge(io, keyring, look);

    io.onMessage = [&bridge](QByteArray &json) { bridge.handle(json); };
    io.onOversized = [&bridge](quint32 length) { bridge.oversized(length); };
    io.onClosed = [&app] { app.quit(); };
    look.onChanged = [&bridge] { bridge.lookChanged(); };

    return app.exec();
}
