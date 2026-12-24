// zirah-keyring: Zirah's login keyring.
//
//   zirah-keyring --daemon            the service (started by systemd; see data/)
//   zirah-keyring --pam-helper MODE [--socket-fd=3]
//                                      run by pam_zirah_keyring.so as the user: the
//                                      password(s) come on stdin (unlock: the login
//                                      password; change: old NUL new), and fd 3 is the
//                                      connection the module opened as root, if it could
//   zirah-keyring --status | --lock | --unlock | --list | …   a small CLI (--help)
//
// The CLI never prints a secret unless asked with --show or --code, and those
// go through the same re-ask prompt as the Passwords app.
#include "boxbuses.h"
#include "broker.h"
#include "callers.h"
#include "control.h"
#include "zirahapi.h"
#include "keyring.h"
#include "keyringclient.h"
#include "prompter.h"
#include "secretservice.h"
#include "secure.h"
#include "testhooks.h"
#include "../capture/trust.hpp"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QFileInfo>
#include <QDBusConnectionInterface>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <termios.h>
#include <unistd.h>

using namespace keyring;

namespace
{
// ---- the PAM helper ------------------------------------------------------------------------------------------------
SecureBytes readStdin()
{
    SecureBytes buf(16 * 1024);
    size_t n = 0;
    while (n < buf.size()) {
        const ssize_t r = ::read(0, buf.data() + n, buf.size() - n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        n += size_t(r);
    }
    buf.truncate(n);
    return buf;
}

// Where a hand-off goes without PAM's connection: the control socket. Test
// builds (testhooks.h) with ZIRAH_KEYRING_TEST_AS_ROOT=1 go to the daemon's
// stand-in for root's connections instead (control.h), for test scripts that
// run this helper or --unlock by hand.
QString handoffSocketPath()
{
    const QString path = controlSocketPath();
    if (keyringTestMode() && qEnvironmentVariable("ZIRAH_KEYRING_TEST_AS_ROOT") == QLatin1String("1"))
        return QFileInfo(path).path() + "/" + QLatin1String(kTestRootSocket);
    return path;
}

// The connection PAM's module opened as root and left as fd 3 (handoff.h), or
// -1. The argument proves nothing (anyone may start this helper with any fd
// 3): the daemon goes by the credentials the kernel kept for the connection.
int inheritedConnection(const char *arg)
{
    if (!arg || std::strcmp(arg, "--socket-fd=3") != 0) return -1;
    int type = 0, domain = 0;
    socklen_t len = sizeof type;
    if (::getsockopt(3, SOL_SOCKET, SO_TYPE, &type, &len) != 0 || type != SOCK_STREAM) return -1;
    len = sizeof domain;
    if (::getsockopt(3, SOL_SOCKET, SO_DOMAIN, &domain, &len) != 0 || domain != AF_UNIX) return -1;
    ::fcntl(3, F_SETFD, FD_CLOEXEC);
    return 3;
}

int pamHelper(const char *mode, const char *socketArg)
{
    // Our parent dropped to the user before exec; exec made us dumpable again.
    ::prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    hardenProcess();
    const int root = inheritedConnection(socketArg);
    SecureBytes input = readStdin();
    ::close(0);
    const QString path = handoffSocketPath();
    if (std::strcmp(mode, "unlock") == 0) {
        // Without PAM's connection, as the user: the keyring then only opens
        // if this password opens it. The user's service manager may still be
        // starting: keep trying for half a minute. Nobody waits for us (PAM
        // didn't).
        const int code = root >= 0 ? controlRequestOn(root, 'U', {&input}, 60000) : controlRequest(path, 'U', {&input}, 30000, 60000);
        return code < 0 ? 1 : 0;
    }
    if (std::strcmp(mode, "unlock-keys") == 0) {
        // After a finger login (pam_zirah_finger): the keyring's own keys,
        // from the finger broker's sealed copy, never the password. Only
        // PAM's connection takes them: without it they go nowhere.
        if (root < 0) return 1;
        const int code = controlRequestOn(root, 'K', {&input}, 60000);
        return code < 0 ? 1 : 0;
    }
    if (std::strcmp(mode, "change") == 0) {
        const auto *nul = static_cast<const unsigned char *>(std::memchr(input.data(), 0, input.size()));
        if (!nul) return 2;
        const size_t oldLen = size_t(nul - input.data());
        SecureBytes oldPw(input.data(), oldLen), newPw(nul + 1, input.size() - oldLen - 1);
        input.clear();
        // A running keyring changes its own files; otherwise change them here.
        // (Without PAM's connection a running keyring says no: it then asks
        // for the old password once, at the next login.)
        const int code = root >= 0 ? controlRequestOn(root, 'C', {&oldPw, &newPw}, 60000)
                                   : controlRequest(path, 'C', {&oldPw, &newPw}, 2000, 60000);
        if (code >= 0) return code == Broker::Opened ? 0 : 1;
        Keyring k(Keyring::defaultDir(qEnvironmentVariable("HOME")));
        k.load();
        if (!k.exists()) return 0;
        return k.changePassword(oldPw, newPw) == Keyring::Result::Ok ? 0 : 1;
    }
    return 2;
}

// ---- the daemon --------------------------------------------------------------------------------------------------------
int runDaemon(QCoreApplication &app)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qCritical("zirah-keyring: no session bus");
        return 1;
    }
    Keyring keyring(Keyring::defaultDir());
    keyring.load();
    Prompter prompter;
    // /usr as merged now, and as each add-on merges it again, kept so that
    // programs started before a merge are still known by their file
    // (callers.h, trust.hpp)
    zirah_trust::remember_system_file(ZIRAH_KEYRING_HELPER);
    CallerResolver::followSystemMerges(&app);
    CallerResolver callers(bus);
    Broker broker(keyring, prompter, callers);

    ControlServer control(broker, [&keyring, &broker] {
        return QJsonDocument(QJsonObject{{"exists", keyring.exists()},
                                         {"unlocked", keyring.isOpen()},
                                         {"passwordsOpen", keyring.isPasswordsOpen()},
                                         {"needsOldPassword", broker.needsOldPassword()},
                                         {"collections", QJsonValue::fromVariant(keyring.collectionIds())}})
            .toJson(QJsonDocument::Compact);
    });
    if (!control.listen()) qWarning("zirah-keyring: no control socket; logging in won't unlock the keyring");

    SecretService secrets(broker, bus);
    ZirahApi api(broker, bus);
    // (each running Lockers box's own keyring, when zirah-box-doors asks: boxbuses.h)
    BoxCompartments boxes(broker);
    api.setBoxes(&boxes);
    if (!secrets.registerObject() || !api.registerObject()) {
        qCritical("zirah-keyring: couldn't register the objects on the session bus");
        return 1;
    }
    bus.registerService("org.zirah.Keyring");
    // Last: systemd counts the service as started once it owns this name.
    if (!bus.registerService("org.freedesktop.secrets")) {
        qCritical("zirah-keyring: another keyring owns org.freedesktop.secrets: %s", qPrintable(bus.lastError().message()));
        return 1;
    }

    // Locking the screen or suspending ends every program's grace.
    QDBusConnection system = QDBusConnection::systemBus();
    if (system.isConnected()) {
        system.connect("org.freedesktop.login1", QString(), "org.freedesktop.login1.Session", "Lock", &broker, SLOT(endGrace()));
        system.connect("org.freedesktop.login1", "/org/freedesktop/login1", "org.freedesktop.login1.Manager", "PrepareForSleep",
                       &broker, SLOT(endGrace()));
    }
    // Recently deleted empties itself after 30 days, also in long sessions.
    QTimer purge;
    QObject::connect(&purge, &QTimer::timeout, &keyring, [&keyring] { keyring.purgeExpired(); });
    purge.start(6 * 3600 * 1000);

    return app.exec();
}

// ---- the CLI --------------------------------------------------------------------------------------------------------------
QByteArray readPasswordFromTerminal(const char *prompt)
{
    std::fputs(prompt, stderr);
    std::fflush(stderr);
    termios old{}, quiet{};
    const bool tty = ::tcgetattr(0, &old) == 0;
    if (tty) {
        quiet = old;
        quiet.c_lflag &= ~tcflag_t(ECHO);
        ::tcsetattr(0, TCSAFLUSH, &quiet);
    }
    QByteArray line;
    char c;
    while (::read(0, &c, 1) == 1 && c != '\n') line.append(c);
    if (tty) {
        ::tcsetattr(0, TCSAFLUSH, &old);
        std::fputc('\n', stderr);
    }
    return line;
}

void print(const QString &s) { std::fprintf(stdout, "%s\n", qPrintable(s)); }

int runCli(QCoreApplication &app, const QCommandLineParser &p)
{
    using namespace zirah::keyring;
    int status = 0;
    auto finish = [&app, &status](int code) {
        status = code;
        app.exit(code);
    };
    auto failed = [&finish](const Error &e) {
        if (e.ok()) return false;
        std::fprintf(stderr, "zirah-keyring: %s\n", qPrintable(e.message.isEmpty() ? e.name : e.message));
        finish(1);
        return true;
    };
    Client client;
    if (p.isSet("unlock")) {
        QByteArray typed = readPasswordFromTerminal("Login password: ");
        SecureBytes pw = SecureBytes::take(typed);
        const int code = controlRequest(handoffSocketPath(), 'U', {&pw}, 2000, 30000);
        const char *words[] = {"unlocked", "set up a new keyring", "that password doesn't open the keyring", "failed"};
        std::fprintf(stderr, "zirah-keyring: %s\n", code < 0 ? "the keyring isn't running" : words[qBound(0, code, 3)]);
        return code == 0 || code == 1 ? 0 : 1;
    }
    if (p.isSet("status")) {
        client.status([&](Status s, Error e) {
            if (failed(e)) return;
            print(QStringLiteral("keyring: %1").arg(!s.exists ? "not set up yet" : s.unlocked ? "unlocked" : "locked"));
            print(QStringLiteral("passwords for this program: %1")
                      .arg(s.passwordsUnlocked ? QStringLiteral("unlocked (%1 s left)").arg(s.graceSeconds) : QStringLiteral("locked")));
            if (s.needsOldPassword) print("the login password was changed: the old one is needed once");
            if (!s.unlocked) { finish(0); return; }
            client.counts([&](Counts c, Error e) {
                if (!e.ok()) { finish(0); return; }
                print(QStringLiteral("items: %1 (%2 logins, %3 codes, %4 notes; %5 to check; %6 recently deleted)")
                          .arg(c.all).arg(c.logins).arg(c.codes).arg(c.notes).arg(c.security).arg(c.deleted));
                finish(0);
            });
        });
    } else if (p.isSet("lock")) {
        client.lockAll();
        QTimer::singleShot(300, &app, [&] { finish(0); });
    } else if (p.isSet("lock-passwords")) {
        client.lock();
        QTimer::singleShot(300, &app, [&] { finish(0); });
    } else if (p.isSet("list")) {
        client.unlock("open", {}, [&](bool allowed, Error e) {
            if (failed(e) || !allowed) return;
            client.list(Group::All, p.value("list") == "all" ? QString() : p.value("list"), [&](QList<Entry> items, Error e) {
                if (failed(e)) return;
                for (const Entry &it : items)
                    print(QStringLiteral("%1  %2  %3  %4").arg(it.id, it.title, it.username, it.sites.join(',')));
                finish(0);
            });
        });
    } else if (p.isSet("show")) {
        client.secrets(p.value("show"), "show", [&](Secrets s, Error e) {
            if (failed(e)) return;
            print("password: " + s.password);
            if (!s.notes.isEmpty()) print("notes: " + s.notes);
            if (!s.otpauth.isEmpty()) print("otpauth: " + s.otpauth);
            s.wipe();
            finish(0);
        });
    } else if (p.isSet("code")) {
        client.code(p.value("code"), [&](Code c, Error e) {
            if (failed(e)) return;
            print(QStringLiteral("%1  (%2 s left)").arg(c.code).arg(c.secondsLeft));
            finish(0);
        });
    } else if (p.isSet("generate")) {
        GeneratorOptions o;
        if (p.isSet("length")) {
            o.strong = false;
            o.length = p.value("length").toInt();
            o.symbols = p.isSet("symbols");
        }
        client.generate(o, [&](QString pw, Error e) {
            if (failed(e)) return;
            print(pw);
            finish(0);
        });
    } else if (p.isSet("audit")) {
        client.unlock("audit", {}, [&](bool allowed, Error e) {
            if (failed(e) || !allowed) return;
            client.audit([&](QList<AuditResult> list, Error e) {
                if (failed(e)) return;
                for (const AuditResult &a : list)
                    if (a.weak || a.reused)
                        print(QStringLiteral("%1  %2%3").arg(a.id, a.weak ? "weak " : "", a.reused ? "reused" : ""));
                finish(0);
            });
        });
    } else if (p.isSet("export")) {
        client.exportTo(p.value("export"), [&](int n, Error e) {
            if (failed(e)) return;
            print(QStringLiteral("exported %1 items").arg(n));
            finish(0);
        });
    } else if (p.isSet("import")) {
        client.importFrom(p.value("import"), [&](ImportResult r, Error e) {
            if (failed(e)) return;
            print(QStringLiteral("added %1, skipped %2 already there").arg(r.added).arg(r.skipped));
            finish(0);
        });
    } else if (p.isSet("import-csv")) {
        client.importCsv(p.value("import-csv"), [&](ImportResult r, Error e) {
            if (failed(e)) return;
            print(QStringLiteral("%1 export: added %2, skipped %3 already there, %4 rows with nothing to keep")
                      .arg(r.layout).arg(r.added).arg(r.skipped).arg(r.rejected));
            print("The CSV holds passwords in the clear: move it to the Trash when you're done.");
            finish(0);
        });
    } else {
        std::fputs(qPrintable(p.helpText()), stdout);
        return 0;
    }
    app.exec();
    return status;
}
}

int main(int argc, char *argv[])
{
    // The PAM helper runs before anything else, without Qt's application object.
    if ((argc == 3 || argc == 4) && std::strcmp(argv[1], "--pam-helper") == 0) return pamHelper(argv[2], argc == 4 ? argv[3] : nullptr);

    // The CLI stays an ordinary (dumpable) process: the daemon names the
    // programs that ask by /proc/PID/exe, which it can't read otherwise.
    const bool daemon = argc >= 2 && std::strcmp(argv[1], "--daemon") == 0;
    if (daemon && !hardenProcess())
        qWarning("zirah-keyring: keys can't be locked into memory (memlock limit); they may reach swap");

    QCoreApplication app(argc, argv);
    app.setApplicationName("zirah-keyring");
    QCommandLineParser p;
    p.setApplicationDescription("Zirah's login keyring");
    p.addHelpOption();
    p.addOptions({{"daemon", "Run the keyring service (systemd starts it)"},
                  {"status", "Is the keyring set up, unlocked, and how many items"},
                  {"lock", "Lock the whole keyring"},
                  {"lock-passwords", "Lock the passwords now (end every program's grace)"},
                  {"unlock", "Unlock with the login password typed here (for SSH sessions)"},
                  {"list", "List the passwords' titles, users and sites (no secrets): all, or a search", "search"},
                  {"show", "Show an item's password, notes and code setup key (asks for the login password)", "id"},
                  {"code", "Show an item's current verification code (asks for the login password)", "id"},
                  {"generate", "Print a new strong password"},
                  {"length", "With --generate: a custom length instead of the xxxxxx-xxxxxx-xxxxxx style", "n"},
                  {"symbols", "With --generate --length: include symbols"},
                  {"audit", "List weak and reused passwords (no secrets)"},
                  {"export", "Export everything to an encrypted file (asks for a passphrase)", "file"},
                  {"import", "Import an encrypted export (asks for its passphrase)", "file"},
                  {"import-csv", "Import a CSV from Chrome, Firefox, Safari or Bitwarden", "file"}});
    p.process(app);
    return daemon ? runDaemon(app) : runCli(app, p);
}
