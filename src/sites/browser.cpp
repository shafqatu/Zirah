// zirah-browser: your browser (src/common/browsers.h; Control Panel › Browser).
//
//   zirah-browser login                     at sign-in (wayfire.ini's autostart): a browser
//                                            picked in Welcome (Pending=true) is fetched, and
//                                            Zirah's helpers set up in each installed browser
//   zirah-browser get ID [--make-default]   fetch Chrome, Edge, Brave or Chromium through
//                                            Zirah Store's helper, in a user service of its own
//                                            (zirah-browser-get-ID), so it carries on when
//                                            windows close; Zirah Store shows it as its own job
//   zirah-browser stop ID                   stop fetching it
//   zirah-browser use ID                    make an installed browser (or Firefox) yours
//   zirah-browser status                    everything, as JSON
//   zirah-browser fetch ID [--make-default] the service's own work (get starts it)
//
// While it fetches, $XDG_RUNTIME_DIR/zirah/store-jobs/<flatpak id>.json says
// how far it is ({"state": "starting|waiting|running|stopping|failed",
// "progress", "done", "total", "error"…}); it goes when the browser is there
// or the fetch was stopped, and stays with "failed" until the next try.
#include "browsers.h"
#include "chromiumflags.h"
#include "opener.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QSocketNotifier>
#include <QTimer>

#include <csignal>
#include <cstdio>
#include <sys/socket.h>
#include <unistd.h>

using namespace zirah::browsers;

namespace
{
constexpr const char *kHelper = "/usr/libexec/zirah-store-helper";

QString tr(const char *s) { return QCoreApplication::translate("zirah-browser", s); }

void say(const QJsonObject &o)
{
    std::fputs(QJsonDocument(o).toJson(QJsonDocument::Compact).constData(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

int usage()
{
    std::fputs("usage: zirah-browser login | get ID [--make-default] | stop ID | use ID | status\n"
               "       (ID: firefox, chrome, edge, brave or chromium)\n", stderr);
    return 2;
}

QJsonObject readJob(const Browser &b)
{
    QFile f(jobFile(b));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

// A pick that won't come (stopped, or not made for this computer): the choice goes
// back to where links open now, Firefox unless another browser was already in use
void settle()
{
    const QString now = yours();
    setChoice(now.isEmpty() ? QStringLiteral("firefox") : now, false);
}

// Where links open now, by name (for what's said when a pick can't come yet)
QString nowName()
{
    const Browser *b = find(yours());
    return b ? b->name : QStringLiteral("Firefox");
}

void writeJob(const Browser &b, const QJsonObject &o)
{
    QDir().mkpath(jobsDir());
    QSaveFile f(jobFile(b));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    f.commit();
}

bool unitActive(const QString &unit)
{
    return QProcess::execute(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("--quiet"), QStringLiteral("is-active"),
                                                           unit + QStringLiteral(".service")}) == 0;
}

// A note from Zirah, as the desktop's other notes (org.freedesktop.Notifications)
void notify(const QString &summary, const QString &body)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                    QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    QVariantMap hints{{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.ControlPanel")}};
    m << tr("Control Panel") << uint(0) << QStringLiteral("org.zirah.ControlPanel") << summary << body << QStringList() << hints << int(-1);
    QDBusConnection::sessionBus().call(m, QDBus::Block, 3000);
}

// After a browser arrives: Wayland's and typing switches (chromiumflags.h),
// Zirah's helpers, and yours if it was asked for
void afterInstall(const Browser &b, bool makeIt)
{
    zirah::chromium::applyToFlatpak(b.flatpakId);
    setupHelpers(b);
    const Choice c = readChoice();
    const bool yoursNow = makeIt || (c.pending && c.browser == b.id);
    if (yoursNow) {
        QString error;
        if (makeDefault(b, &error)) {
            notify(tr("%1 is ready").arg(b.name), c.webApps ? tr("Links open in %1 now, and so do your web apps.").arg(b.name)
                                                            : tr("Links open in %1 now.").arg(b.name));
            return;
        }
        std::fprintf(stderr, "zirah-browser: %s\n", qPrintable(error));
    }
    notify(tr("%1 is ready").arg(b.name), tr("It’s in your apps. To make it your browser, open Control Panel › Browser."));
}

// ---- get: the user service that fetches it --------------------------------------------------

int get(const Browser &b, bool makeIt)
{
    if (b.builtIn()) return 0;
    if (!availableHere(b)) {
        std::fprintf(stderr, "zirah-browser: %s isn't made for this computer's kind of chip\n", qPrintable(b.name));
        return 1;
    }
    if (installed(b)) {
        afterInstall(b, makeIt);
        return 0;
    }
    if (unitActive(jobUnit(b))) return 0;   // on its way already
    QStringList args{QStringLiteral("--user"), QStringLiteral("--quiet"), QStringLiteral("--collect"), QStringLiteral("--unit=") + jobUnit(b),
                     QStringLiteral("--slice=app.slice"), QStringLiteral("--description=Getting ") + b.name + QStringLiteral(" from Flathub"),
                     // Stop: only zirah-browser hears it, and closes the helper's pipe (the helper is root's)
                     QStringLiteral("--property=KillMode=mixed"), QStringLiteral("--property=TimeoutStopSec=45"),
                     QStringLiteral("--"), QStringLiteral("/usr/bin/zirah-browser"), QStringLiteral("fetch"), b.id};
    if (makeIt) args << QStringLiteral("--make-default");
    // Shown at once, before the service starts
    writeJob(b, {{"id", b.flatpakId}, {"browser", b.id}, {"name", b.name}, {"state", QStringLiteral("starting")}, {"progress", 0},
                 {"total", double(b.downloadBytes)}, {"done", 0}, {"makeDefault", makeIt}, {"started", double(QDateTime::currentSecsSinceEpoch())}});
    if (QProcess::execute(QStringLiteral("systemd-run"), args) != 0) {
        writeJob(b, {{"id", b.flatpakId}, {"browser", b.id}, {"name", b.name}, {"state", QStringLiteral("failed")},
                     {"error", tr("The download couldn’t start.")}});
        return 1;
    }
    return 0;
}

int stop(const Browser &b)
{
    if (b.builtIn()) return 0;
    if (!unitActive(jobUnit(b))) {
        // Nothing running: a failed try is forgotten
        QFile::remove(jobFile(b));
        return 0;
    }
    return QProcess::execute(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("--no-block"), QStringLiteral("stop"),
                                                           jobUnit(b) + QStringLiteral(".service")}) == 0 ? 0 : 1;
}

// Unix signals into the event loop
int sigFds[2] = {-1, -1};
void onSignal(int) { const char c = 1; (void)!::write(sigFds[0], &c, 1); }

int fetch(const Browser &b, bool makeIt)
{
    if (b.builtIn() || !availableHere(b)) return 1;
    QJsonObject job{{"id", b.flatpakId}, {"browser", b.id}, {"name", b.name}, {"state", QStringLiteral("starting")}, {"progress", 0},
                    {"total", double(b.downloadBytes)}, {"done", 0}, {"makeDefault", makeIt}, {"started", double(QDateTime::currentSecsSinceEpoch())}};
    writeJob(b, job);

    bool stopping = false;
    QString lastError;
    QProcess helper;
    helper.setProgram(QStringLiteral("/usr/bin/pkexec"));
    helper.setArguments({QString::fromLatin1(kHelper), QStringLiteral("browser"), b.flatpakId});
    helper.setProcessChannelMode(QProcess::SeparateChannels);
    QElapsedTimer sinceWrite;
    sinceWrite.start();
    int lastPercent = -1;
    QObject::connect(&helper, &QProcess::readyReadStandardOutput, [&] {
        while (helper.canReadLine()) {
            const QJsonObject o = QJsonDocument::fromJson(helper.readLine()).object();
            if (o.contains(QStringLiteral("error"))) {
                lastError = o.value(QStringLiteral("error")).toString();
                continue;
            }
            if (stopping) continue;
            const QString st = o.value(QStringLiteral("status")).toString();
            job.insert(QStringLiteral("state"), st == QLatin1String("waiting") ? QStringLiteral("waiting") : QStringLiteral("running"));
            if (o.contains(QStringLiteral("progress"))) job.insert(QStringLiteral("progress"), o.value(QStringLiteral("progress")).toInt());
            if (o.value(QStringLiteral("total")).toDouble() > 0) job.insert(QStringLiteral("total"), o.value(QStringLiteral("total")).toDouble());
            if (o.contains(QStringLiteral("done"))) job.insert(QStringLiteral("done"), o.value(QStringLiteral("done")).toDouble());
            const int percent = job.value(QStringLiteral("progress")).toInt();
            if (percent != lastPercent || sinceWrite.elapsed() > 400) {
                writeJob(b, job);
                lastPercent = percent;
                sinceWrite.restart();
            }
        }
    });
    QObject::connect(&helper, &QProcess::finished, qApp, [] { QCoreApplication::exit(0); });

    // Stop (systemctl stop): close the helper's pipe; it stops the download and ends
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, sigFds) == 0) {
        auto *sn = new QSocketNotifier(sigFds[1], QSocketNotifier::Read, qApp);
        QObject::connect(sn, &QSocketNotifier::activated, [&] {
            char c;
            (void)!::read(sigFds[1], &c, 1);
            if (stopping) return;
            stopping = true;
            job.insert(QStringLiteral("state"), QStringLiteral("stopping"));
            writeJob(b, job);
            helper.closeWriteChannel();
            // The helper (root's) stops at once, or as soon as it's its turn
            // (another change waiting first): either way, this is done
            QTimer::singleShot(10000, qApp, [] { QCoreApplication::exit(0); });
        });
        std::signal(SIGTERM, onSignal);
        std::signal(SIGINT, onSignal);
    }
    helper.start();
    if (!helper.waitForStarted(10000)) {
        writeJob(b, {{"id", b.flatpakId}, {"browser", b.id}, {"name", b.name}, {"state", QStringLiteral("failed")}, {"error", tr("The download couldn’t start.")}});
        return 1;
    }
    QCoreApplication::exec();
    if (helper.state() != QProcess::NotRunning) helper.waitForFinished(stopping ? 1000 : 5000);
    if (stopping && helper.state() != QProcess::NotRunning) {
        // Root's helper can't be stopped from here; it stops by itself when its turn comes
        QFile::remove(jobFile(b));
        const Choice c = readChoice();
        if (c.pending && c.browser == b.id) settle();
        ::_exit(0);
    }
    // Nothing of ours runs as the helper's QProcess goes at the end of this function
    // (its handlers use locals already gone by then)
    helper.disconnect();
    const int code = helper.exitStatus() == QProcess::NormalExit ? helper.exitCode() : -1;

    if (code == 0 && installed(b)) {
        QFile::remove(jobFile(b));
        afterInstall(b, makeIt);
        return 0;
    }
    const Choice c = readChoice();
    if (stopping || code == 4) {
        // Stopped: not wanted now. Picked in Welcome, links stay where they open now
        QFile::remove(jobFile(b));
        if (c.pending && c.browser == b.id) settle();
        return 0;
    }
    QString why = lastError;
    if (code == 126 || code == 127) why = tr("Zirah wasn’t allowed to install it.");
    else if (why.isEmpty()) why = tr("Flathub couldn’t be reached.");
    job.insert(QStringLiteral("state"), QStringLiteral("failed"));
    job.insert(QStringLiteral("error"), why);
    writeJob(b, job);
    // Picked in Welcome: tried again at the next sign-in; where links open now until then
    notify(tr("%1 couldn’t be downloaded").arg(b.name),
           c.pending && c.browser == b.id ? tr("Links keep opening in %1, and Zirah tries again next time you sign in. %2").arg(nowName(), why)
                                          : tr("Links keep opening where they did. %1").arg(why));
    std::fprintf(stderr, "zirah-browser: getting %s failed (%d): %s\n", qPrintable(b.name), code, qPrintable(why));
    return 1;
}

// ---- login -------------------------------------------------------------------------------

int login()
{
    Choice c = readChoice();
    const QString y = yours();
    if (c.pending) {
        const Browser *b = find(c.browser);
        if (!b || !availableHere(*b)) {
            settle();
        } else if (installed(*b)) {
            afterInstall(*b, true);
        } else {
            // A failed try from last time is tried again
            const QJsonObject job = readJob(*b);
            if (job.value(QStringLiteral("state")).toString() == QLatin1String("failed")) QFile::remove(jobFile(*b));
            get(*b, true);
        }
    } else if (!y.isEmpty() && y != c.browser) {
        // Changed elsewhere (Control Panel › Software's "Web pages and links")
        setChoice(y, false);
    }
    // Zirah's helpers in every browser that's here (they set themselves up again if needed)
    for (const Browser &b : all())
        if (!b.builtIn() && installed(b)) setupHelpers(b);
    // A job whose service is gone (the computer turned off while it ran) isn't running
    for (const Browser &b : all()) {
        if (b.builtIn()) continue;
        const QString state = readJob(b).value(QStringLiteral("state")).toString();
        if (!state.isEmpty() && state != QLatin1String("failed") && !unitActive(jobUnit(b))) QFile::remove(jobFile(b));
    }
    return 0;
}

int status()
{
    const Choice c = readChoice();
    QJsonArray list;
    for (const Browser &b : all()) {
        QJsonObject o{{"id", b.id}, {"name", b.name}, {"flatpak", b.flatpakId}, {"installed", installedWhere(b)},
                      {"availableHere", availableHere(b)}, {"downloadBytes", double(b.downloadBytes)}, {"diskBytes", double(b.diskBytes)}};
        const QJsonObject job = readJob(b);
        if (!job.isEmpty()) o.insert(QStringLiteral("job"), job);
        list << o;
    }
    QJsonObject moved;
    for (auto it = c.moved.cbegin(); it != c.moved.cend(); ++it) moved.insert(it.key(), it.value());
    say({{"choice", c.browser}, {"pending", c.pending}, {"webApps", c.webApps}, {"moved", moved}, {"yours", yours()},
         {"linksDefault", linksDefault()}, {"followTarget", followTarget()}, {"arch", arch()}, {"helpers", helpersProgram()},
         {"browsers", list}});
    return 0;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-browser"));
    const QStringList args = app.arguments().mid(1);
    const QString cmd = args.value(0);
    if (cmd == QLatin1String("login")) return login();
    if (cmd == QLatin1String("status")) return status();
    const Browser *b = find(args.value(1));
    if (!b) return usage();
    const bool makeIt = args.contains(QStringLiteral("--make-default"));
    if (cmd == QLatin1String("get")) return get(*b, makeIt);
    if (cmd == QLatin1String("fetch")) return fetch(*b, makeIt);
    if (cmd == QLatin1String("stop")) return stop(*b);
    if (cmd == QLatin1String("use")) {
        if (b->builtIn()) {
            // Firefox: the default for web pages again
            for (const QString &t : {QStringLiteral("x-scheme-handler/https"), QStringLiteral("x-scheme-handler/http"), QStringLiteral("text/html"),
                                     QStringLiteral("application/xhtml+xml")})
                zirah::setDefaultApp(t, b->desktopId);
            setChoice(b->id, false);
            return 0;
        }
        QString error;
        if (!makeDefault(*b, &error)) {
            std::fprintf(stderr, "zirah-browser: %s\n", qPrintable(error));
            return 1;
        }
        return 0;
    }
    return usage();
}
