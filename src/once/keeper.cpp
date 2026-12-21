// SPDX-License-Identifier: GPL-3.0-or-later
#include "keeper.h"

#include "chromiumflags.h"
#include "made.h"
#include "opener.h"
#include "windowsdrive.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QLocalSocket>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QStandardPaths>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace zirah::once
{
namespace
{
constexpr const char *kWall = "/usr/libexec/zirah/zirah-once-wall";
constexpr const char *kNet = "/usr/libexec/zirah/zirah-once-net";
constexpr const char *kAppsBox = "/usr/libexec/zirah/zirah-apps-box";
constexpr const char *kSatellite = "/usr/libexec/zirah/xwayland-satellite";

QString tr(const char *s) { return QCoreApplication::translate("zirah::Once", s); }

QString lastWords(const QByteArray &text)
{
    QString last;
    for (const QByteArray &l : text.split('\n'))
        if (!l.trimmed().isEmpty()) last = QString::fromUtf8(l.trimmed());
    return last.left(300);
}

QString shellQuote(QString s) { return u'\'' + s.replace(u'\'', QStringLiteral("'\\''")) + u'\''; }

// Whatever's in there: links aren't followed, folders nobody may enter are opened first
void removeTree(const QString &path)
{
    if (path.size() < 8) return;
    QDirIterator it(path, QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    QStringList closed{path};
    while (it.hasNext()) {
        it.next();
        if (!it.fileInfo().isSymLink() && !it.fileInfo().isReadable()) closed << it.filePath();
    }
    for (const QString &d : std::as_const(closed)) ::chmod(QFile::encodeName(d).constData(), 0700);
    QDir(path).removeRecursively();
}

struct Counted { int files = 0; qint64 bytes = 0; };
Counted countTree(const QString &root)
{
    Counted c;
    if (root.isEmpty()) return c;
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext() && c.files < 50000) {
        it.next();
        // What the graphics driver and the fonts keep for every program isn't this one's doing
        if (it.filePath().contains(QLatin1String("/.cache/mesa_shader_cache")) || it.filePath().contains(QLatin1String("/.cache/fontconfig/"))) continue;
        struct stat st{};
        if (::lstat(QFile::encodeName(it.filePath()).constData(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
        ++c.files;
        c.bytes += st.st_size;
    }
    return c;
}

// The keeper's own helpers and what a locker is made of: not what the program started
bool part(const QString &name)
{
    static const QSet<QString> known{
        "zirah-once", "zirah-once-wall", "zirah-once-wal", "zirah-once-net", "zirah-windows", "zirah-windows-wall", "zirah-windows-", "zirah-seal",
        "wine", "wine64", "wineserver", "wine-preloader", "wine64-preloader", "wine64-preloade", "services.exe", "winedevice.exe", "plugplay.exe", "explorer.exe", "rpcss.exe",
        "svchost.exe", "conhost.exe", "start.exe", "wineboot.exe", "tabtip.exe", "winemenubuilder.exe", "rundll32.exe",
        "podman", "conmon", "crun", "catatonit", "podman-init", "sleep", "xwayland-satellite", "xwayland-satell", "Xwayland", "pasta", "pasta.avx2", "passt", "systemd-run",
        "zirah-terminal", "zirah-apps-box"};
    return known.contains(name);
}

// Zirah's own helpers beside its apps and Firefox (what draws a PDF's pages, the add-ons' ends)
bool helper(qint64 pid)
{
    const QString exe = QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(pid));
    return exe.startsWith(QLatin1String("/usr/libexec/")) || (exe.contains(QLatin1String("/zirah-")) && exe.endsWith(QLatin1String("-bridge"))) 
        || (exe.startsWith(QLatin1String("/usr/lib/firefox-esr/")) && !exe.endsWith(QLatin1String("/firefox-esr")));
}

// "zirah-reader" as people know it: "Zirah Reader"
QString shownName(const QString &program)
{
    static const QHash<QString, QString> names = [] {
        QHash<QString, QString> all;
        for (const QFileInfo &i : QDir(QStringLiteral("/usr/share/applications")).entryInfoList({QStringLiteral("org.zirah.*.desktop")}, QDir::Files)) {
            QFile f(i.filePath());
            if (!f.open(QIODevice::ReadOnly)) continue;
            for (const QByteArray &line : f.read(65536).split('\n')) {
                if (!line.startsWith("Exec=")) continue;
                const QString run = QFileInfo(QProcess::splitCommand(QString::fromUtf8(line.mid(5))).value(0)).fileName();
                if (!run.isEmpty() && !all.contains(run)) all.insert(run, appName(i.completeBaseName()));
                break;
            }
        }
        return all;
    }();
    return program.startsWith(QLatin1String("zirah-")) ? names.value(program, program) : program;
}
}

Keeper::Keeper(const QString &id, QObject *parent) : QObject(parent), m_id(id)
{
    m_writeSoon.setSingleShot(true);
    m_writeSoon.setInterval(150);
    connect(&m_writeSoon, &QTimer::timeout, this, &Keeper::write);
    m_look.setInterval(2000);
    connect(&m_look, &QTimer::timeout, this, &Keeper::look);
    m_count.setInterval(5000);
    connect(&m_count, &QTimer::timeout, this, &Keeper::countWritten);
}

Keeper::~Keeper() = default;

// ---- the state file ---------------------------------------------------------------------------

void Keeper::set(const QString &key, const QJsonValue &value)
{
    if (m_state.value(key) == value) return;
    if (value.isUndefined()) m_state.remove(key);
    else m_state.insert(key, value);
    if (!m_writeSoon.isActive()) m_writeSoon.start();
}

void Keeper::step(const QString &text, double progress)
{
    set(QStringLiteral("step"), text);
    set(QStringLiteral("progress"), progress < 0 ? -1.0 : qBound(0.0, progress, 1.0));
}

void Keeper::write()
{
    m_writeSoon.stop();
    if (!writeState(m_state)) qWarning("zirah-once: can't write its state");
}

void Keeper::fail(const QString &why)
{
    if (!going()) return;
    qWarning("zirah-once: %s", qPrintable(why));
    set(QStringLiteral("state"), QStringLiteral("failed"));
    set(QStringLiteral("error"), why);
    m_end = End::Closed;
    write();
    cleanUp(false);
    // Its "Opening" window shows why, and takes the state file away when it's read (it went
    // when the program started, so one that ended at once needs it again)
    if (m_started) launchDetached({QStringLiteral("/usr/bin/zirah-once-window"), QStringLiteral("opening"), m_id}, QStringLiteral("org.zirah.Once"));
    QCoreApplication::exit(0);
}

// ---- running things ------------------------------------------------------------------------------

Keeper::Ran Keeper::run(const QString &program, const QStringList &args, int seconds, const std::function<void(const QByteArray &)> &onLine)
{
    Ran r;
    if (!going()) return r;
    ++m_running;
    QProcess p;
    QEventLoop loop;
    QByteArray pending;
    const auto take = [&] {
        const QByteArray more = p.readAllStandardOutput();
        if (!onLine) {
            r.out += more.left(4 * 1024 * 1024 - r.out.size());
            return;
        }
        pending += more;
        for (qsizetype nl; (nl = pending.indexOf('\n')) >= 0; pending.remove(0, nl + 1)) onLine(pending.left(nl));
        if (pending.size() > 64 * 1024) pending.clear();
    };
    connect(&p, &QProcess::readyReadStandardOutput, &loop, take);
    connect(&p, &QProcess::readyReadStandardError, &loop, [&] { r.err = (r.err + p.readAllStandardError()).right(64 * 1024); });
    connect(&p, &QProcess::finished, &loop, &QEventLoop::quit);
    connect(&p, &QProcess::errorOccurred, &loop, [&](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) loop.quit(); });
    QTimer watch;
    watch.setInterval(200);
    QElapsedTimer since;
    since.start();
    connect(&watch, &QTimer::timeout, &loop, [&] {
        if (going() && since.elapsed() < seconds * 1000LL) return;
        p.terminate();
        if (!p.waitForFinished(2000)) p.kill();
    });
    watch.start();
    p.setStandardInputFile(QProcess::nullDevice());
    p.setChildProcessModifier([] {   // (this one keeps SIGTERM for itself; what it starts must hear it)
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
    });
    p.start(program, args);
    if (p.state() != QProcess::NotRunning) loop.exec();
    p.waitForFinished(1000);
    take();
    if (onLine && !pending.isEmpty()) onLine(pending);
    r.err += p.readAllStandardError();
    if (p.error() == QProcess::FailedToStart) r.err = "couldn't start " + program.toUtf8();
    else if (p.exitStatus() == QProcess::NormalExit) r.code = p.exitCode();
    if (!going()) r.code = -1;
    // Thrown away meanwhile: now that nothing writes there any more
    if (--m_running == 0 && m_endAfter) {
        m_endAfter = false;
        QTimer::singleShot(0, this, &Keeper::end);
    }
    return r;
}

// ---- starting ---------------------------------------------------------------------------------------

void Keeper::begin()
{
    m_hold = std::make_unique<Hold>(m_id, 10);
    m_state = readState(m_id);
    if (!m_hold->held() || m_state.value(QLatin1String("state")).toString() != QLatin1String("starting")) {
        qWarning("zirah-once: nothing to open as %s", qPrintable(m_id));
        QCoreApplication::exit(1);
        return;
    }
    m_original = m_state.value(QLatin1String("file")).toString();
    m_url = m_state.value(QLatin1String("url")).toString();
    const QString kind = m_state.value(QLatin1String("kind")).toString();
    for (const Kind k : {Kind::Windows, Kind::Linux, Kind::Document, Kind::Link})
        if (kindName(k) == kind) m_kind = k;
    m_settings = Settings::load();
    m_home = scratch(m_id) + QStringLiteral("/home");

    // Signing out, or the computer going off: everything goes, nothing is asked
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGTERM);
    sigaddset(&mask, SIGINT);
    ::sigprocmask(SIG_BLOCK, &mask, nullptr);
    const int signalFd = ::signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK);
    auto *stop = new QSocketNotifier(signalFd, QSocketNotifier::Read, this);
    connect(stop, &QSocketNotifier::activated, this, [this, signalFd] {
        signalfd_siginfo si{};
        while (::read(signalFd, &si, sizeof si) == sizeof si) {}
        finish(End::SignedOut);
    });

    // "Let it go online", "Close it and throw it away": from zirah-once, as the same person
    m_door = new QLocalServer(this);
    m_door->setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(socketPath(m_id));
    if (!m_door->listen(socketPath(m_id))) qWarning("zirah-once: can't listen: %s", qPrintable(m_door->errorString()));
    connect(m_door, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *s = m_door->nextPendingConnection()) {
            connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
            auto read = [this, s] {
                if (!s->canReadLine()) return;
                const QByteArray what = s->readLine(64).trimmed();
                s->write("ok\n");
                s->flush();
                s->disconnectFromServer();
                QTimer::singleShot(0, this, [this, what] { answer(what); });
            };
            connect(s, &QLocalSocket::readyRead, this, read);
            read();
        }
    });

    QTimer::singleShot(0, this, &Keeper::start);
}

// A home with nothing in it but the folders people know, how Zirah looks, and the file
bool Keeper::makeHome()
{
    removeTree(scratch(m_id));
    if (!QDir().mkpath(m_home)) return false;
    ::chmod(QFile::encodeName(scratch(m_id)).constData(), 0700);
    ::chmod(QFile::encodeName(m_home).constData(), 0700);
    const QString real = QDir::homePath();
    for (const auto where : {QStandardPaths::DownloadLocation, QStandardPaths::DesktopLocation, QStandardPaths::DocumentsLocation,
                             QStandardPaths::MusicLocation, QStandardPaths::PicturesLocation, QStandardPaths::MoviesLocation}) {
        const QString p = QStandardPaths::writableLocation(where);
        if (!p.startsWith(real + u'/')) continue;
        const QString rel = p.mid(real.size() + 1);
        if (rel.startsWith(u'.') || m_folders.contains(rel)) continue;
        m_folders << rel;
        QDir().mkpath(m_home + u'/' + rel);
    }
    if (m_folders.isEmpty()) {
        m_folders << QStringLiteral("Downloads");
        QDir().mkpath(m_home + QStringLiteral("/Downloads"));
    }
    const QString config = m_home + QStringLiteral("/.config");
    // The hidden folders every home has: some apps may write in theirs but not make them (AppArmor)
    for (const char *d : {"/.config/zirah", "/.local/share/zirah", "/.local/state", "/.cache/zirah"}) QDir().mkpath(m_home + QLatin1String(d));
    for (const char *f : {"user-dirs.dirs", "user-dirs.locale"}) QFile::copy(real + QStringLiteral("/.config/") + QLatin1String(f), config + u'/' + QLatin1String(f));
    copyLook();
    return true;
}

// How Zirah looks, reads and moves: nothing else of the person's settings
void Keeper::copyLook()
{
    const QJsonObject all = readJson(QDir::homePath() + QStringLiteral("/.config/zirah/shell.json"), 1024 * 1024).object();
    QJsonObject look;
    for (const char *k : {"theme", "dark", "accent", "effects", "plain", "reduceMotion", "uiFont", "monoFont", "textSize"})
        if (all.contains(QLatin1String(k))) look.insert(QLatin1String(k), all.value(QLatin1String(k)));
    // The windows' backdrop: Zirah's own pictures only, never a photo of the person's
    QJsonObject papers;
    const QJsonObject every = all.value(QLatin1String("wallpapers")).toObject();
    for (auto it = every.begin(); it != every.end(); ++it)
        if (const QString v = it.value().toString(); !v.contains(u'/') || v.startsWith(QLatin1String("/usr/share/"))) papers.insert(it.key(), v);
    if (!papers.isEmpty()) look.insert(QStringLiteral("wallpapers"), papers);
    const QJsonObject prefs = all.value(QLatin1String("prefs")).toObject();
    QJsonObject some;
    for (auto it = prefs.begin(); it != prefs.end(); ++it)
        if (it.key().startsWith(QLatin1String("a11y.")) || it.key().startsWith(QLatin1String("region."))) some.insert(it.key(), it.value());
    if (!some.isEmpty()) look.insert(QStringLiteral("prefs"), some);
    const QString to = m_home + QStringLiteral("/.config/zirah/shell.json");
    const QJsonDocument doc(look);
    if (readJson(to) != doc) writeJson(to, doc);
}

bool Keeper::copyIn()
{
    if (m_original.isEmpty()) return true;
    const QString folder = m_home + u'/' + m_folders.first();
    m_file = folder + u'/' + QFileInfo(m_original).fileName();
    const Ran r = run(QStringLiteral("cp"), {QStringLiteral("--reflink=auto"), QStringLiteral("--no-preserve=all"), QStringLiteral("--"), m_original, m_file}, 600);
    if (r.code != 0) {
        fail(tr("A copy of it couldn’t be made. Is there enough free space?"));
        return false;
    }
    m_givenStamp = fileStamp(m_file);
    return true;
}

void Keeper::start()
{
    if (!m_original.isEmpty() && !QFileInfo(m_original).isFile()) return fail(tr("“%1” isn’t there any more.").arg(m_state.value(QLatin1String("name")).toString()));
    step(tr("Making a locker for it…"));
    if (!makeHome()) return fail(tr("Its locker couldn’t be made. Is there enough free space?"));
    if (!copyIn()) return;

    // What people call it, and its own picture
    if (m_kind == Kind::Windows || (m_kind == Kind::Linux && !packageKind(m_original).isEmpty())) {
        const Ran r = run(QStringLiteral("/usr/bin/zirah-installer"), {QStringLiteral("--probe"), m_original}, 30);
        const QJsonObject info = QJsonDocument::fromJson(r.out).object();
        if (const QString name = info.value(QLatin1String("name")).toString().simplified().left(120); !name.isEmpty()) set(QStringLiteral("title"), name);
        if (const QString icon = info.value(QLatin1String("icon")).toString(); QFileInfo::exists(icon)) set(QStringLiteral("icon"), icon);
    }
    if (!going()) return;
    switch (m_kind) {
    case Kind::Windows: return startWindows();
    case Kind::Document: return startDocument();
    case Kind::Link: return startLink();
    case Kind::Linux: return startLinux();
    default: return fail(tr("Zirah can’t open this kind of file just this once."));
    }
}

void Keeper::startWindows()
{
    // The account's empty Windows drive (read only inside), made the first time
    step(tr("Making its own Windows…"), 0.2);
    bool ready = false;
    QString why;
    const Ran r = run(QStringLiteral("/usr/bin/zirah-windows"), {QStringLiteral("prepare")}, 600, [&](const QByteArray &line) {
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        if (o.value(QLatin1String("done")).toBool()) ready = true;
        if (o.contains(QLatin1String("error"))) why = o.value(QLatin1String("error")).toString();
        if (const QString t = o.value(QLatin1String("text")).toString(); !t.isEmpty()) step(t, o.value(QLatin1String("progress")).toDouble(-1));
    });
    if (!going()) return;
    if (r.code != 0 || !ready) return fail(why.isEmpty() ? tr("Windows apps couldn’t be made ready on this computer.") : why);
    step(tr("Starting it…"), 0.8);
    startWall({QStringLiteral("/usr/bin/zirah-windows"), QStringLiteral("open"), QStringLiteral("--here"), QDir::homePath() + m_file.mid(m_home.size())},
              {QDir::homePath() + QStringLiteral("/.local/share/zirah/windows/bases")});
}

void Keeper::startDocument()
{
    step(tr("Starting it…"), 0.5);
    QMimeDatabase db;
    const QMimeType type = db.mimeTypeForFile(m_file);
    const QString name = type.name();
    for (const char *archive : {"application/zip", "application/x-tar", "application/x-compressed-tar", "application/x-bzip-compressed-tar", "application/x-xz-compressed-tar",
                                "application/x-zstd-compressed-tar", "application/x-bzip2-compressed-tar", "application/x-7z-compressed", "application/vnd.rar", "application/x-rar",
                                "application/gzip", "application/x-xz", "application/x-bzip", "application/zstd", "application/x-cd-image", "application/x-archive"})
        if (name == QLatin1String(archive)) return startArchive();

    if (type.inherits(QStringLiteral("text/html")) || type.inherits(QStringLiteral("application/xhtml+xml")) || name == QLatin1String("image/svg+xml")) {
        set(QStringLiteral("app"), QStringLiteral("Firefox"));
        m_url = QUrl::fromLocalFile(QDir::homePath() + m_file.mid(m_home.size())).toString();
        return startLink();
    }
    // Only Zirah's own apps: any other may need things of its own the locker doesn't have
    static const QStringList own{QStringLiteral("org.zirah.Reader"), QStringLiteral("org.zirah.Office"), QStringLiteral("org.zirah.Office.Viewer"), QStringLiteral("org.zirah.Pictures"),
                                 QStringLiteral("org.zirah.Video"), QStringLiteral("org.zirah.Audio"), QStringLiteral("org.zirah.Notes")};
    QString id = defaultAppFor(m_file);
    if (!own.contains(id)) {
        id.clear();
        QStringList types{name};
        types << type.allAncestors();
        for (const QString &t : std::as_const(types)) {
            for (const QString &a : appsForType(t))
                if (own.contains(a)) { id = a; break; }
            if (!id.isEmpty()) break;
        }
    }
    const QStringList argv = id.isEmpty() ? QStringList() : appCommand(id, QDir::homePath() + m_file.mid(m_home.size()));
    const QString program = argv.isEmpty() ? QString() : QStandardPaths::findExecutable(argv.first(), {QStringLiteral("/usr/bin")});
    if (program.isEmpty()) return fail(tr("Zirah has no app of its own for this kind of file, so it can’t be opened just this once."));
    set(QStringLiteral("app"), appName(id));
    if (m_state.value(QLatin1String("icon")).toString().isEmpty()) set(QStringLiteral("icon"), appIcon(id));
    m_appProgram = QFileInfo(program).fileName();
    startWall(QStringList{program} + argv.mid(1));
}

// What's inside an archive: Files, in a home with only the archive in it. What's opened
// from there opens in the same locker.
void Keeper::startArchive()
{
    set(QStringLiteral("app"), appName(QStringLiteral("org.zirah.Files")));
    m_appProgram = QStringLiteral("zirah-files");
    m_archive = true;
    // A Windows program in it starts from the account's empty drive when that's ready; otherwise
    // Windows makes one in there (some seconds longer, and only if one is opened)
    QStringList show;
    const QString bases = QDir::homePath() + QStringLiteral("/.local/share/zirah/windows/bases");
    if (const QString name = windowsDriveName(); !name.isEmpty() && QFileInfo::exists(bases + u'/' + name + QStringLiteral("/.zirah-base.json")))
        show << bases;
    startWall({QStringLiteral("/usr/bin/zirah-files"), QStringLiteral("--unpack"), QDir::homePath() + m_file.mid(m_home.size())}, show, true, true);
}

void Keeper::startLink()
{
    step(tr("Starting a fresh Firefox…"), 0.5);
    set(QStringLiteral("app"), QStringLiteral("Firefox"));
    if (m_state.value(QLatin1String("icon")).toString().isEmpty()) set(QStringLiteral("icon"), QStringLiteral("firefox-esr"));
    m_appProgram = QStringLiteral("firefox-esr");
    const QString profile = QStringLiteral("/.once-firefox");
    QDir().mkpath(m_home + profile);
    QFile js(m_home + profile + QStringLiteral("/user.js"));
    if (js.open(QIODevice::WriteOnly)) {
        js.write("// Just this once: a fresh Firefox, thrown away when it closes\n"
                 "user_pref(\"browser.startup.page\", 0);\n"
                 "user_pref(\"browser.startup.homepage_override.mstone\", \"ignore\");\n"
                 "user_pref(\"browser.shell.checkDefaultBrowser\", false);\n"
                 "user_pref(\"browser.aboutwelcome.enabled\", false);\n"
                 "user_pref(\"datareporting.policy.dataSubmissionEnabled\", false);\n"
                 "user_pref(\"toolkit.telemetry.reportingpolicy.firstRun\", false);\n"
                 "user_pref(\"app.normandy.enabled\", false);\n"
                 "user_pref(\"browser.sessionstore.resume_from_crash\", false);\n"
                 // Names are looked up the locker's way, so what it reaches is known
                 "user_pref(\"network.trr.mode\", 5);\n"
                 // and nothing is reached that the person didn't ask for: no start page, no guesses, no "are we online?"
                 "user_pref(\"browser.newtabpage.enabled\", false);\n"
                 "user_pref(\"browser.newtabpage.activity-stream.feeds.topsites\", false);\n"
                 "user_pref(\"browser.newtabpage.activity-stream.feeds.system.topsites\", false);\n"
                 "user_pref(\"browser.newtabpage.activity-stream.default.sites\", \"\");\n"
                 "user_pref(\"browser.topsites.contile.enabled\", false);\n"
                 "user_pref(\"browser.urlbar.speculativeConnect.enabled\", false);\n"
                 "user_pref(\"browser.urlbar.suggest.topsites\", false);\n"
                 "user_pref(\"browser.search.suggest.enabled\", false);\n"
                 "user_pref(\"network.connectivity-service.enabled\", false);\n"
                 "user_pref(\"network.captive-portal-service.enabled\", false);\n"
                 "user_pref(\"network.prefetch-next\", false);\n"
                 "user_pref(\"network.dns.disablePrefetch\", true);\n"
                 "user_pref(\"network.http.speculative-parallel-limit\", 0);\n"
                 "user_pref(\"extensions.getAddons.cache.enabled\", false);\n"
                 "user_pref(\"extensions.update.enabled\", false);\n"
                 "user_pref(\"browser.region.update.enabled\", false);\n"
                 "user_pref(\"services.settings.poll_interval\", 31536000);\n"
                 // What pages may not ask for in a locker with nothing of yours
                 "user_pref(\"permissions.default.camera\", 2);\n"
                 "user_pref(\"permissions.default.microphone\", 2);\n"
                 "user_pref(\"permissions.default.geo\", 2);\n"
                 "user_pref(\"permissions.default.desktop-notification\", 2);\n");
        js.close();
    }
    // A page of the person's own (a saved .html) starts offline like any document
    const bool online = m_kind == Kind::Link;
    startWall({QStringLiteral("/usr/lib/firefox-esr/firefox-esr"), QStringLiteral("--no-remote"), QStringLiteral("--profile"), QDir::homePath() + profile, m_url},
              {}, true, false, online);
}

void Keeper::startWall(const QStringList &program, const QStringList &show, bool sound, bool linger, bool online)
{
    if (!going()) return;
    int say[2], go[2];
    if (::pipe2(say, O_CLOEXEC) != 0 || ::pipe2(go, O_CLOEXEC) != 0) return fail(tr("Its locker couldn’t be made."));
    QStringList args{QStringLiteral("--home"), m_home, QStringLiteral("--say-fd"), QString::number(say[1]), QStringLiteral("--go-fd"), QString::number(go[0])};
    if (sound) args << QStringLiteral("--sound");
    if (linger) args << QStringLiteral("--linger");
    const QString real = QDir::homePath();
    for (const QString &p : QStringList{real + QStringLiteral("/.local/share/fonts"), real + QStringLiteral("/.config/fontconfig")} + show)
        if (QFileInfo::exists(p)) args << QStringLiteral("--show") << p;
    args << QStringLiteral("--") << program;

    // What programs need to know about this computer, and nothing else
    const QProcessEnvironment all = QProcessEnvironment::systemEnvironment();
    QProcessEnvironment env;
    for (const QString &k : all.keys()) {
        static const QSet<QString> fine{"PATH", "HOME", "USER", "LOGNAME", "SHELL", "LANG", "LANGUAGE", "TZ", "WAYLAND_DISPLAY", "XDG_RUNTIME_DIR", "XDG_SESSION_TYPE",
                                        "XDG_CURRENT_DESKTOP", "XDG_DATA_DIRS", "XDG_CONFIG_DIRS", "GDK_BACKEND", "VK_DRIVER_FILES"};
        bool ok = fine.contains(k);
        for (const char *start : {"LC_", "QT_", "QSG_", "XCURSOR_", "MOZ_", "LIBVA_", "MESA_", "__GLX_", "__NV_", "SDL_"}) ok = ok || k.startsWith(QLatin1String(start));
        if (ok) env.insert(k, all.value(k));
    }
    env.insert(QStringLiteral("ZIRAH_ONCE"), m_id);

    m_app = new QProcess(this);
    m_app->setProcessEnvironment(env);
    m_app->setProcessChannelMode(QProcess::ForwardedChannels);   // the journal
    m_app->setStandardInputFile(QProcess::nullDevice());
    const int sayIn = say[1], goOut = go[0];
    m_app->setChildProcessModifier([sayIn, goOut] {
        ::fcntl(sayIn, F_SETFD, 0);
        ::fcntl(goOut, F_SETFD, 0);
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
    });
    connect(m_app, &QProcess::finished, this, [this] { appEnded(); });
    m_app->start(QString::fromLatin1(kWall), args);
    const bool started = m_app->waitForStarted(5000);
    ::close(say[1]);
    ::close(go[0]);
    QByteArray line;
    pollfd w{say[0], POLLIN, 0};
    while (started && !line.contains('\n') && ::poll(&w, 1, 10000) == 1) {
        char buf[64];
        const ssize_t n = ::read(say[0], buf, sizeof buf);
        if (n <= 0) break;
        line.append(buf, n);
    }
    ::close(say[0]);
    m_insidePid = line.startsWith("pid ") ? line.mid(4).trimmed().toLongLong() : 0;
    if (m_insidePid <= 0) {
        ::close(go[1]);
        return fail(tr("Its locker couldn’t be made."));
    }
    if (!startNet(m_insidePid)) {
        ::close(go[1]);
        return fail(tr("Its locker couldn’t be made."));
    }
    if ((online || m_settings.internet == QLatin1String("on")) && !goOnline() && online) {
        ::close(go[1]);
        return fail(tr("It couldn’t be given the internet, which a link needs."));
    }
    const Counted c = countTree(m_home);
    m_filesBefore = c.files;
    m_bytesBefore = c.bytes;
    const char one = 'g';
    const bool told = ::write(go[1], &one, 1) == 1;
    ::close(go[1]);
    if (!told) return fail(tr("Its locker couldn’t be made."));
    opened();
}

// The name lookup inside (zirah-once-net), from which "It tried 2 sites" comes
bool Keeper::startNet(qint64 pid)
{
    m_net = new QProcess(this);
    m_net->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    m_net->setChildProcessModifier([] {
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
    });
    m_net->start(QString::fromLatin1(kNet), {QString::number(pid)});
    QElapsedTimer t;
    t.start();
    while (!m_net->canReadLine() && m_net->state() != QProcess::NotRunning && t.elapsed() < 8000) m_net->waitForReadyRead(500);
    if (m_net->readLine().trimmed() != "ready") return false;
    connect(m_net, &QProcess::readyReadStandardOutput, this, &Keeper::netSaid);
    return true;
}

// "Let it go online": pasta carries the locker's network out through this computer's
// own programs, so the app firewall sees (and may stop) what it does
bool Keeper::goOnline(bool say)
{
    if (m_pasta > 0) return true;
    if (m_insidePid <= 0 || !m_net) return false;
    const QString pidFile = scratch(m_id) + QStringLiteral("/pasta.pid");
    const QString ns = QStringLiteral("/proc/%1/ns/").arg(m_insidePid);
    const Ran r = run(QStringLiteral("/usr/bin/pasta"),
                      {QStringLiteral("--quiet"), QStringLiteral("--config-net"), QStringLiteral("--dns-forward"), QStringLiteral("169.254.1.53"), QStringLiteral("--no-map-gw"),
                       QStringLiteral("-t"), QStringLiteral("none"), QStringLiteral("-u"), QStringLiteral("none"), QStringLiteral("-T"), QStringLiteral("none"), QStringLiteral("-U"), QStringLiteral("none"),
                       QStringLiteral("--pid"), pidFile, QStringLiteral("--userns"), ns + QStringLiteral("user"), QStringLiteral("--netns"), ns + QStringLiteral("net")},
                      20);
    QFile f(pidFile);
    if (f.open(QIODevice::ReadOnly)) m_pasta = f.readAll().trimmed().toLongLong();
    if (r.code != 0 || m_pasta <= 0) {
        qWarning("zirah-once: pasta: %s", qPrintable(lastWords(r.err)));
        m_pasta = 0;
        return false;
    }
    m_net->write("on\n");
    if (say) {
        m_wasOnline = true;
        set(QStringLiteral("online"), true);
        set(QStringLiteral("asks"), false);
    }
    return true;
}

// True once it's certain: what carried the network is gone (and the locker's own end of it is
// taken down by zirah-once-net besides)
bool Keeper::goOffline()
{
    if (m_net) {
        m_net->write("off\n");
        m_net->waitForBytesWritten(1000);
    }
    const bool gone = stopPasta();
    if (gone) set(QStringLiteral("online"), false);
    else qWarning("zirah-once: pasta didn't end");
    return gone;
}

bool Keeper::stopPasta()
{
    if (m_pasta <= 0) return true;
    const auto there = [this] {
        QFile f(QStringLiteral("/proc/%1/comm").arg(m_pasta));
        return f.open(QIODevice::ReadOnly) && f.readAll().startsWith("pas");   // (pasta, pasta.avx2, passt.avx2)
    };
    for (const int signal : {SIGTERM, SIGKILL}) {
        if (there()) ::kill(pid_t(m_pasta), signal);
        for (int i = 0; i < 50 && there(); ++i) ::usleep(10000);
    }
    if (there()) return false;
    m_pasta = 0;
    return true;
}

void Keeper::opened()
{
    m_started = true;
    m_state.remove(QStringLiteral("step"));
    m_state.remove(QStringLiteral("progress"));
    set(QStringLiteral("state"), QStringLiteral("open"));
    set(QStringLiteral("started"), double(QDateTime::currentSecsSinceEpoch()));
    write();
    m_since.start();
    m_look.start();
    m_count.start();
    QTimer::singleShot(700, this, &Keeper::look);
}

// ---- Linux apps: a fresh Debian or Fedora box from a saved copy ---------------------------------------

Keeper::Ran Keeper::inside(const QString &script, bool root, int seconds, const std::function<void(const QByteArray &)> &onLine)
{
    return run(QStringLiteral("podman"),
               {QStringLiteral("exec"), QStringLiteral("--user"), root ? QStringLiteral("root") : QString::number(::getuid()), QStringLiteral("--workdir"), root ? QStringLiteral("/") : QDir::homePath(),
                container(), QStringLiteral("sh"), QStringLiteral("-c"), script},
               seconds, onLine);
}

void Keeper::startLinux()
{
    const QString kind = packageKind(m_file);
    const QString system = kind == QLatin1String("rpm") ? QStringLiteral("fedora") : QStringLiteral("debian");
    set(QStringLiteral("app"), QString());

    // The saved copy, made the first time (that needs the internet, and takes a few minutes)
    step(system == QLatin1String("fedora") ? tr("Making a fresh Fedora box…") : tr("Making a fresh Debian box…"), 0.05);
    QString image, why;
    run(QString::fromLatin1(kAppsBox), {QStringLiteral("once-image"), system}, 3600, [&](const QByteArray &line) {
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        if (o.contains(QLatin1String("image"))) image = o.value(QLatin1String("image")).toString();
        if (o.contains(QLatin1String("error"))) why = o.value(QLatin1String("error")).toString();
        if (const QString t = o.value(QLatin1String("text")).toString(); !t.isEmpty()) step(t, o.value(QLatin1String("progress")).toDouble(-1));
    });
    if (!going()) return;
    if (image.isEmpty()) return fail(why.isEmpty() ? tr("The box for it couldn’t be made.") : why);

    step(system == QLatin1String("fedora") ? tr("Making a fresh Fedora box…") : tr("Making a fresh Debian box…"), 0.3);
    const QString home = QDir::homePath(), uid = QString::number(::getuid()), in = QStringLiteral("/run/user/") + uid;
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR", in);
    const QString wl = qEnvironmentVariable("WAYLAND_DISPLAY", QStringLiteral("wayland-1"));
    const QString resolv = scratch(m_id) + QStringLiteral("/resolv.conf");
    QFile r(resolv);
    if (r.open(QIODevice::WriteOnly)) {
        r.write("# Just this once: this locker's own (zirah-once-net)\nnameserver 127.0.0.53\noptions edns0 trust-ad\n");
        r.close();
        r.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    }
    // Everything of it stays in this service's own cgroup (--cgroups=disabled), by which the desktop knows
    // its windows and the firewall its connections. No network at all; none of your folders.
    QStringList args{QStringLiteral("run"), QStringLiteral("--detach"), QStringLiteral("--rm"), QStringLiteral("--pull"), QStringLiteral("never"), QStringLiteral("--name"), container(),
                     QStringLiteral("--hostname"), QStringLiteral("zirah"), QStringLiteral("--label"), QStringLiteral("org.zirah.once=") + m_id,
                     QStringLiteral("--cgroups"), QStringLiteral("disabled"), QStringLiteral("--network"), QStringLiteral("none"), QStringLiteral("--userns"), QStringLiteral("keep-id"),
                     QStringLiteral("--init"), QStringLiteral("--security-opt"), QStringLiteral("no-new-privileges"),
                     QStringLiteral("--volume"), m_home + u':' + home, QStringLiteral("--volume"), resolv + QStringLiteral(":/etc/resolv.conf:ro"),
                     QStringLiteral("--volume"), runtime + u'/' + wl + u':' + in + QStringLiteral("/wayland-0"),
                     QStringLiteral("--volume"), QStringLiteral("/usr/share/fonts:/usr/local/share/fonts/zirah:ro"), QStringLiteral("--workdir"), home};
    for (const QString &e : {QStringLiteral("HOME=") + home, QStringLiteral("XDG_RUNTIME_DIR=") + in, QStringLiteral("WAYLAND_DISPLAY=wayland-0"), QStringLiteral("DISPLAY=:0"),
                             QStringLiteral("XDG_SESSION_TYPE=wayland"), QStringLiteral("QT_QPA_PLATFORM=wayland;xcb"), QStringLiteral("GDK_BACKEND=wayland,x11"),
                             QStringLiteral("_JAVA_AWT_WM_NONREPARENTING=1"),   // (Java's windows stay empty without it, as in zirah-box)
                             QStringLiteral("SDL_VIDEODRIVER=wayland,x11"), QStringLiteral("MOZ_ENABLE_WAYLAND=1"), QStringLiteral("ELECTRON_OZONE_PLATFORM_HINT=wayland"),
                             QStringLiteral("LANG=C.UTF-8"), QStringLiteral("ZIRAH_ONCE=") + m_id})
        args << QStringLiteral("--env") << e;
    if (QFileInfo::exists(runtime + QStringLiteral("/pulse/zirah-box")))
        args << QStringLiteral("--volume") << runtime + QStringLiteral("/pulse/zirah-box:") + in + QStringLiteral("/pulse/native")
             << QStringLiteral("--env") << QStringLiteral("PULSE_SERVER=unix:") + in + QStringLiteral("/pulse/native");
    if (QFileInfo::exists(QStringLiteral("/dev/dri"))) args << QStringLiteral("--device") << QStringLiteral("/dev/dri");
    const bool x11 = QFileInfo(QString::fromLatin1(kSatellite)).isExecutable();
    if (x11) args << QStringLiteral("--volume") << QString::fromLatin1(kSatellite) + QStringLiteral(":/usr/local/libexec/zirah/xwayland-satellite:ro");
    args << image << QStringLiteral("sleep") << QStringLiteral("infinity");
    m_container = true;
    const Ran made = run(QStringLiteral("podman"), args, 120);
    if (!going()) return;
    if (made.code != 0) {
        qWarning("zirah-once: podman: %s", made.err.constData());
        return fail(tr("The box for it couldn’t be made."));
    }
    const Ran facts = run(QStringLiteral("podman"), {QStringLiteral("container"), QStringLiteral("inspect"), container()}, 30);
    const QJsonObject c = QJsonDocument::fromJson(facts.out).array().at(0).toObject();
    m_insidePid = c.value(QLatin1String("State")).toObject().value(QLatin1String("Pid")).toInteger();
    m_upper = c.value(QLatin1String("GraphDriver")).toObject().value(QLatin1String("Data")).toObject().value(QLatin1String("UpperDir")).toString();
    if (m_insidePid <= 0 || !startNet(m_insidePid)) return fail(tr("The box for it couldn’t be made."));
    // The person's own folder for sockets in there, and X for apps that only draw with it
    inside(QStringLiteral("chown %1 /run/user/%1; chmod 0700 /run/user/%1; mkdir -p /tmp/.X11-unix; chmod 1777 /tmp/.X11-unix").arg(uid), true, 30);
    if (x11) {
        QString size = qEnvironmentVariable("XCURSOR_SIZE", QStringLiteral("24")), theme = qEnvironmentVariable("XCURSOR_THEME", QStringLiteral("Adwaita"));
        run(QStringLiteral("podman"), {QStringLiteral("exec"), QStringLiteral("--detach"), QStringLiteral("--user"), uid, QStringLiteral("--env"), QStringLiteral("XCURSOR_SIZE=") + size,
                                       QStringLiteral("--env"), QStringLiteral("XCURSOR_THEME=") + theme, container(), QStringLiteral("/usr/local/libexec/zirah/xwayland-satellite"), QStringLiteral(":0")}, 30);
    }

    QStringList program;
    bool terminal = false;
    const QString there = home + m_file.mid(m_home.size());
    if (kind == QLatin1String("deb") || kind == QLatin1String("rpm")) {
        if (!installPackage(kind, &program, &terminal)) return;
    } else if (kind == QLatin1String("appimage")) {
        if (!unpackAppImage(&program)) return;
    } else {
        // A script or a plain program, in a terminal: what it says is what people want to see
        QFile::setPermissions(m_file, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        program = {QStringLiteral("sh"), QStringLiteral("-c"),
                   QStringLiteral("printf '\\033]0;%s\\007' %3; cd ~; %1; r=$?; echo; echo %2; read -r _; exit $r")
                       .arg(shellQuote(there), shellQuote(tr("It has ended. Press Enter to close it.")), shellQuote(m_state.value(QLatin1String("name")).toString()))};
        m_programs << m_state.value(QLatin1String("name")).toString();   // (it may be over before anyone looks)
        set(QStringLiteral("programs"), QJsonArray{*m_programs.begin()});
        terminal = true;
    }
    if (!going()) return;
    step(tr("Starting it…"), 0.95);
    if (m_settings.internet == QLatin1String("on")) goOnline();
    const Counted a = countTree(m_home), b = countTree(m_upper);
    m_filesBefore = a.files + b.files;
    m_bytesBefore = a.bytes + b.bytes;
    runInside(program, terminal);
}

// A package goes into this box only. The parts it needs come from Debian or Fedora first, while
// nothing of the package has run; then the network goes, and the package (and its scripts) go in.
bool Keeper::installPackage(const QString &kind, QStringList *program, bool *terminal)
{
    const bool deb = kind == QLatin1String("deb");
    const QString file = shellQuote(QDir::homePath() + m_file.mid(m_home.size())), pkg = deb ? QStringLiteral("/var/cache/once.deb") : QStringLiteral("/var/cache/once.rpm");
    if (inside(QStringLiteral("cp %1 %2 && chmod 0644 %2").arg(file, pkg), true, 300).code != 0) {
        fail(tr("The package couldn’t be put in the box."));
        return false;
    }
    const QString title = m_state.value(QLatin1String("title")).toString();
    step(tr("Looking at what %1 needs…").arg(title), 0.4);
    const QString package = QString::fromUtf8(inside(deb ? QStringLiteral("dpkg-deb -f %1 Package").arg(pkg) : QStringLiteral("rpm -qp --qf '%{NAME}' ") + pkg, true, 60).out).trimmed();
    static const QRegularExpression plain(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9+._-]*$"));
    if (!plain.match(package).hasMatch()) {
        fail(tr("That isn’t a software package Zirah can open."));
        return false;
    }
    // Is it enough as it is? (An empty answer: it needs more, or these lists are too old to say)
    // (Nothing can be fetched by then: the locker has no network again. Not --no-download, with which
    // apt can't put in a file of one's own)
    const QString offline = deb ? QStringLiteral("export DEBIAN_FRONTEND=noninteractive; apt-get -y -q install ") + pkg : QStringLiteral("dnf -y -q -C install ") + pkg;
    const bool enough = deb && inside(QStringLiteral("apt-get -s install %1 | grep -c '^Inst '").arg(pkg), true, 60).out.trimmed() == "1";
    if (!enough) {
        step(tr("Getting the parts %1 needs…").arg(title), 0.45);
        m_quietNet = true;   // this is Zirah getting parts, not the program
        const bool on = goOnline(false);
        const Ran r = on ? inside(deb ? QStringLiteral("export DEBIAN_FRONTEND=noninteractive; apt-get -q update >/dev/null 2>&1; apt-get -y -q -o APT::Sandbox::User=root --download-only install ") + pkg
                                      : QStringLiteral("dnf -y -q --setopt=keepcache=1 install --downloadonly ") + pkg, true, 1800)
                         : Ran();
        const bool off = goOffline();
        m_quietNet = false;
        if (!going()) return false;
        if (!off) {
            fail(tr("Its locker couldn’t be closed off from the internet, so it wasn’t opened."));
            return false;
        }
        if (r.code != 0) {
            qWarning("zirah-once: %s", r.err.constData());
            fail(on && !r.err.contains("resolv") ? tr("The parts %1 needs couldn’t be found.").arg(title) : tr("The parts %1 needs couldn’t be fetched. Is this computer online?").arg(title));
            return false;
        }
    }
    step(tr("Putting %1 in its box…").arg(title), 0.7);
    const Ran put = inside(offline + QStringLiteral(" </dev/null 2>&1"), true, 1800);
    if (!going()) return false;
    if (put.code != 0) {
        qWarning("zirah-once: %s", put.out.constData());
        fail(tr("%1 couldn’t be put in its box.").arg(title));
        return false;
    }
    // Its app entry, else a command of its own, else a shell beside it
    const QString list = deb ? QStringLiteral("dpkg -L ") + package : QStringLiteral("rpm -ql ") + package;
    const Ran entry = inside(QStringLiteral("for f in /usr/share/applications/%2.desktop $(%1 | grep '^/usr/share/applications/.*\\.desktop$'); do test -f \"$f\" || continue; grep -qi '^NoDisplay=true' \"$f\" && continue; sed -n '/^\\[Desktop Entry\\]/,/^\\[Desktop Action/p' \"$f\"; break; done").arg(list, package), true, 60);
    QString exec;
    for (const QByteArray &line : entry.out.split('\n')) {
        if (exec.isEmpty() && line.startsWith("Exec=")) exec = QString::fromUtf8(line.mid(5));
        if (line.startsWith("Name=") && m_state.value(QLatin1String("title")).toString() == m_state.value(QLatin1String("name")).toString()) set(QStringLiteral("title"), QString::fromUtf8(line.mid(5)).simplified().left(120));
        if (line.trimmed().toLower() == "terminal=true") *terminal = true;
    }
    if (!exec.isEmpty()) {
        if (inside(QStringLiteral("%1 | grep -qE '/(chrome-sandbox|chrome_100_percent\\.pak|resources/app\\.asar)$'").arg(list), true, 60).code == 0)
            exec = zirah::chromium::withSwitches(exec, QProcess::splitCommand(exec).value(0));
        for (QString a : QProcess::splitCommand(exec)) {
            if (a.size() == 2 && a.startsWith(u'%') && a != QLatin1String("%%")) continue;
            *program << a.replace(QLatin1String("%%"), QLatin1String("%"));
        }
    }
    if (program->isEmpty()) {
        const QString command = QString::fromUtf8(inside(list + QStringLiteral(" | grep -m1 -E '^/usr/(local/)?(s?bin|games)/'"), true, 60).out).trimmed();
        *terminal = true;
        *program = {QStringLiteral("bash"), QStringLiteral("-c"), QStringLiteral("cd ~; %1; exec bash").arg(command.isEmpty() ? QStringLiteral("true") : shellQuote(command) + QStringLiteral(" --help"))};
    }
    return true;
}

// A single-file app, unpacked in its own home: quicker to start, and its own name and picture are there
bool Keeper::unpackAppImage(QStringList *program)
{
    QFile::setPermissions(m_file, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    step(tr("Unpacking it…"), 0.6);
    const QString there = QDir::homePath() + m_file.mid(m_home.size());
    const Ran r = inside(QStringLiteral("mkdir -p ~/.once-app && cd ~/.once-app && %1 --appimage-extract >/dev/null 2>&1 && test -e squashfs-root/AppRun").arg(shellQuote(there)), false, 600);
    if (!going()) return false;
    const QString folder = m_home + QStringLiteral("/.once-app/squashfs-root");
    if (r.code != 0) {
        *program = {QStringLiteral("env"), QStringLiteral("APPIMAGE_EXTRACT_AND_RUN=1"), there};
        return true;
    }
    QString exec = u'"' + QDir::homePath() + QStringLiteral("/.once-app/squashfs-root/AppRun\"");
    if (zirah::chromium::folderLooksChromium(folder, 4)) exec = zirah::chromium::withSwitches(exec, QStringLiteral("AppRun"));
    *program = QProcess::splitCommand(exec);
    return true;
}

void Keeper::runInside(const QStringList &program, bool terminal)
{
    const QString uid = QString::number(::getuid());
    QStringList args{QStringLiteral("exec"), QStringLiteral("--user"), uid, QStringLiteral("--workdir"), QDir::homePath()};
    if (terminal) args << QStringLiteral("--interactive") << QStringLiteral("--tty");
    args << container() << program;
    m_app = new QProcess(this);
    m_app->setProcessChannelMode(QProcess::ForwardedChannels);
    m_app->setStandardInputFile(QProcess::nullDevice());
    m_app->setChildProcessModifier([] {
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
    });
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("ZIRAH_ONCE"), m_id);
    m_app->setProcessEnvironment(env);
    connect(m_app, &QProcess::finished, this, [this] { appEnded(); });
    if (terminal) {
        m_appProgram = QStringLiteral("zirah-terminal");
        m_app->start(QStringLiteral("/usr/bin/zirah-terminal"), QStringList{QStringLiteral("-e"), QStringLiteral("podman")} + args);
    } else {
        m_app->start(QStringLiteral("podman"), args);
    }
    if (!m_app->waitForStarted(10000)) return fail(tr("It didn’t start."));
    opened();
}

// ---- watching what it does ---------------------------------------------------------------------------------

void Keeper::netSaid()
{
    while (m_net->canReadLine()) {
        const QList<QByteArray> f = m_net->readLine(400).trimmed().split(' ');
        if (f.size() != 3 || f.at(0) != "N" || m_quietNet) continue;
        const QString name = QString::fromLatin1(f.at(2));
        const bool allowed = f.at(1) == "1";
        // Firefox's own checks aren't the page's doing
        if (m_appProgram == QLatin1String("firefox-esr") && (name.endsWith(QLatin1String(".mozilla.org")) || name.endsWith(QLatin1String(".mozilla.com")) || name.endsWith(QLatin1String(".mozilla.net"))
                                                             || name.endsWith(QLatin1String(".firefox.com")) || name == QLatin1String("mozilla.org")))
            continue;
        QJsonArray tried = m_state.value(QLatin1String("tried")).toArray();
        bool seen = false;
        for (qsizetype i = 0; i < tried.size(); ++i) {
            QJsonObject o = tried.at(i).toObject();
            if (o.value(QLatin1String("name")).toString() != name) continue;
            // A lookup asks twice (IPv4, IPv6), and programs try again: once is enough to say
            o.insert(QStringLiteral("times"), o.value(QLatin1String("times")).toInt() + 1);
            if (allowed) o.insert(QStringLiteral("allowed"), true);
            tried[i] = o;
            seen = true;
            break;
        }
        if (!seen && tried.size() < 40) tried << QJsonObject{{"name", name}, {"times", 1}, {"allowed", allowed}};
        set(QStringLiteral("tried"), tried);
        if (!allowed && m_settings.internet == QLatin1String("ask")) set(QStringLiteral("asks"), true);
    }
}

QString Keeper::programName(qint64 pid) const
{
    const QString proc = QStringLiteral("/proc/%1/").arg(pid);
    QFile c(proc + QStringLiteral("cmdline"));
    const QByteArray line = c.open(QIODevice::ReadOnly) ? c.read(8192) : QByteArray();
    const QList<QByteArray> argv = line.split('\0');
    // A Windows program: its own name, however it was started ("C:\…\setup.exe", "H:\…")
    for (qsizetype i = 0; i < qMin<qsizetype>(argv.size(), 3); ++i) {
        const QString a = QString::fromUtf8(argv.at(i));
        const QString base = a.section(u'\\', -1).section(u'/', -1);
        if (base.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive)) return base.left(80);
    }
    // A script by its own name, and not the shell that waits for it
    static const QSet<QByteArray> shells{"sh", "bash", "dash", "/bin/sh", "/bin/bash", "/usr/bin/sh", "/usr/bin/bash", "/usr/bin/python3", "/usr/bin/perl", "python3", "perl"};
    if (shells.contains(argv.value(0))) {
        if (argv.value(1) == "-c" && argv.value(2).startsWith("printf '\\033]0;")) return {};
        if (argv.value(1).startsWith('/')) return QString::fromUtf8(argv.value(1)).section(u'/', -1).left(80);
    }
    if (line.contains("-contentproc") || argv.value(1) == "--type=zygote" || argv.value(1).startsWith("--type=")) return {};   // a browser's helpers
    const QString exe = QFileInfo(QFile::symLinkTarget(proc + QStringLiteral("exe"))).fileName().remove(QStringLiteral(" (deleted)"));
    if (!exe.isEmpty()) return exe.left(80);
    QFile comm(proc + QStringLiteral("comm"));
    return comm.open(QIODevice::ReadOnly) ? QString::fromUtf8(comm.read(64)).trimmed() : QString();
}

void Keeper::look()
{
    if (!m_started || !going()) return;
    copyLook();   // a new look while it's open reaches its Zirah apps too

    // Everything in this service's cgroup
    static const QString group = [] {
        QFile f(QStringLiteral("/proc/self/cgroup"));
        return f.open(QIODevice::ReadOnly) ? QStringLiteral("/sys/fs/cgroup") + QString::fromUtf8(f.readAll()).section(u':', 2).trimmed() : QString();
    }();
    QStringList files{group + QStringLiteral("/cgroup.procs")};
    QDirIterator it(group, {QStringLiteral("cgroup.procs")}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) files << it.next();
    int others = 0;
    QSet<QString> now;
    for (const QString &path : std::as_const(files)) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        for (const QByteArray &line : f.readAll().split('\n')) {
            const qint64 pid = line.toLongLong();
            if (pid <= 0 || pid == ::getpid()) continue;
            QString name = programName(pid);
            if (name.isEmpty() || part(name)) continue;
            ++others;
            if (!m_container && helper(pid)) continue;
            if (!m_appProgram.isEmpty() && name == m_appProgram) name = m_state.value(QLatin1String("app")).toString();
            else if (!m_container) name = shownName(name);
            if (!name.isEmpty()) now << name;
        }
    }
    const qsizetype before = m_programs.size();
    for (const QString &n : std::as_const(now)) if (m_programs.size() < 30) m_programs << n;
    if (m_programs.size() != before) {
        QStringList list(m_programs.begin(), m_programs.end());
        list.sort(Qt::CaseInsensitive);
        set(QStringLiteral("programs"), QJsonArray::fromStringList(list));
    }
    // A Linux app that starts another and ends itself: over when nothing of it is left
    if (m_container && (!m_app || m_app->state() == QProcess::NotRunning)) {
        if (others == 0) { if (++m_emptyLooks >= 2) over(); }
        else m_emptyLooks = 0;
    }
    // A fresh Firefox: the page in front asks for a password (Zirah Passwords' add-on says so, zirah-passwords-bridge)
    if (m_appProgram == QLatin1String("firefox-esr")) {
        const QJsonObject page = readJson(m_home + QStringLiteral("/.zirah-once-page.json"), 4096).object();
        const QString host = page.value(QLatin1String("host")).toString();
        static const QRegularExpression plain(QStringLiteral("^[a-z0-9.-]{1,253}$"));
        if (page.value(QLatin1String("password")).toBool() && plain.match(host).hasMatch())
            set(QStringLiteral("page"), QJsonObject{{"host", host}, {"password", true}, {"known", false}, {"saved", false}});
        else set(QStringLiteral("page"), QJsonValue(QJsonValue::Undefined));
        if (page.value(QLatin1String("password")).toBool()) m_pageSeen = host;
    }
}

void Keeper::countWritten()
{
    if (!m_started) return;
    const Counted a = countTree(m_home), b = countTree(m_upper);
    // The most there was at one time: some programs (the Windows ones) clear up after themselves as they end
    m_filesMost = qMax(m_filesMost, a.files + b.files - m_filesBefore);
    m_bytesMost = qMax(m_bytesMost, a.bytes + b.bytes - m_bytesBefore);
    set(QStringLiteral("written"), QJsonObject{{"files", m_filesMost}, {"bytes", double(m_bytesMost)}});
}

// ---- the end ---------------------------------------------------------------------------------------------------

void Keeper::answer(const QByteArray &what)
{
    if (what == "online" && m_started) {
        if (!goOnline()) tell(tr("It couldn’t go online"), tr("“%1” stays without the internet.").arg(m_state.value(QLatin1String("title")).toString()), false);
    } else if (what == "offline" && m_started) {
        goOffline();
    } else if (what == "close") {
        finish(m_started ? End::Closed : End::Thrown);
    } else if (what == "throw") {
        finish(End::Thrown);
    }
}

void Keeper::appEnded()
{
    if (!going()) return;
    if (!m_started) return;   // startWall() says why
    m_broke = m_since.elapsed() < 5000 && (m_app->exitStatus() != QProcess::NormalExit || m_app->exitCode() != 0);
    if (m_container) {
        m_emptyLooks = 0;
        QTimer::singleShot(400, this, &Keeper::look);
        return;
    }
    over();
}

// The program has ended by itself: as it should, or it never really started
void Keeper::over()
{
    if (m_broke) fail(tr("It ended as soon as it started. It may need something its locker doesn’t have."));
    else finish(End::Closed);
}

void Keeper::finish(End how)
{
    if (!going()) return;
    m_end = how;
    m_look.stop();
    m_count.stop();
    if (m_running > 0) m_endAfter = true;   // run() ends what it waits for, then calls end()
    else end();
}

void Keeper::end()
{
    End how = m_end;
    if (how != End::SignedOut) {
        set(QStringLiteral("state"), QStringLiteral("closing"));
        write();
    }
    // Everything in it, first asked, then not
    if (m_app && m_app->state() != QProcess::NotRunning) {
        m_app->terminate();
        if (!m_app->waitForFinished(how == End::Closed ? 7000 : how == End::SignedOut ? 3000 : 1000)) {
            m_app->kill();
            m_app->waitForFinished(2000);
        }
    }
    stopPasta();
    if (m_net) {
        m_net->closeWriteChannel();
        if (!m_net->waitForFinished(1000)) m_net->kill();
    }
    countWritten();
    const bool ran = m_started;
    // Logging out can close a program's windows first: there's nobody to show its card to
    if (how == End::Closed) {
        QLocalSocket s;
        const QString wl = qEnvironmentVariable("WAYLAND_DISPLAY", QStringLiteral("wayland-1"));
        s.connectToServer(wl.startsWith(u'/') ? wl : qEnvironmentVariable("XDG_RUNTIME_DIR") + u'/' + wl);
        if (!s.waitForConnected(1000)) how = End::SignedOut;
    }

    // What it made, looked at while everything else goes
    QJsonArray made;
    if (ran && how == End::Closed && m_settings.files == QLatin1String("ask"))
        for (const Made &m : gather(m_home, m_folders, madeFolder(m_id), m_file, m_givenStamp, m_archive ? qint64(m_state.value(QLatin1String("started")).toDouble()) : 0))
            made << QJsonObject{{"name", m.name}, {"bytes", double(m.bytes)}, {"check", m.look.warn ? "warn" : "ok"}, {"text", m.look.text}};
    const double now = double(QDateTime::currentSecsSinceEpoch());
    if (ran)
        addToDiary({{"id", m_id}, {"kind", m_state.value(QLatin1String("kind"))}, {"name", m_state.value(QLatin1String("name"))}, {"title", m_state.value(QLatin1String("title"))},
                    {"app", m_state.value(QLatin1String("app"))}, {"started", m_state.value(QLatin1String("started"))}, {"ended", now}, {"online", m_wasOnline},
                    {"tried", m_state.value(QLatin1String("tried")).toArray()}, {"written", m_state.value(QLatin1String("written")).toObject()},
                    {"programs", m_state.value(QLatin1String("programs")).toArray()}, {"kept", QJsonArray()}, {"password", !m_pageSeen.isEmpty()}});
    cleanUp(!made.isEmpty());

    const QString title = m_state.value(QLatin1String("title")).toString();
    const bool installable = m_kind == Kind::Windows || (m_kind == Kind::Linux && !packageKind(m_original).isEmpty());
    if (ran && how == End::Closed && (!made.isEmpty() || installable)) {
        m_state.insert(QStringLiteral("state"), QStringLiteral("gone"));
        m_state.insert(QStringLiteral("ended"), now);
        m_state.insert(QStringLiteral("made"), made);
        m_state.insert(QStringLiteral("installable"), installable);
        m_state.remove(QStringLiteral("page"));
        m_state.insert(QStringLiteral("asks"), false);
        write();
        m_hold.reset();   // the card's from now on
        if (!launchDetached({QStringLiteral("/usr/bin/zirah-once-window"), QStringLiteral("gone"), m_id}, QStringLiteral("org.zirah.Once"))) removeTree(scratch(m_id));
    } else {
        QFile::remove(statePath(m_id));
        if (ran && how != End::SignedOut)
            tell(tr("%1 is gone").arg(title), tr("Nothing of it is left on this computer. What it tried is in Security Center."), true);
        m_hold.reset();
        QFile::remove(lockPath(m_id));
    }
    QCoreApplication::exit(0);
}

void Keeper::cleanUp(bool keepMade)
{
    if (m_net && m_net->state() != QProcess::NotRunning) {
        m_net->kill();
        m_net->waitForFinished(1000);
    }
    stopPasta();
    if (m_app && m_app->state() != QProcess::NotRunning) {
        m_app->kill();
        m_app->waitForFinished(2000);
    }
    if (m_container) QProcess::execute(QStringLiteral("podman"), {QStringLiteral("rm"), QStringLiteral("--force"), QStringLiteral("--time"), QStringLiteral("2"), QStringLiteral("--ignore"), container()});
    if (m_door) m_door->close();
    QLocalServer::removeServer(socketPath(m_id));
    const QString all = scratch(m_id);
    if (!keepMade) removeTree(all);
    else
        for (const QFileInfo &i : QDir(all).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
            if (i.fileName() == QLatin1String("made")) continue;
            if (i.isDir() && !i.isSymLink()) removeTree(i.filePath());
            else QFile::remove(i.filePath());
        }
    // What a package's own scripts (the box's root) wrote in its home belongs to one of the box's
    // numbers: Podman takes it away
    const QString home = all + QStringLiteral("/home");
    if (m_container && QFileInfo::exists(home)) QProcess::execute(QStringLiteral("podman"), {QStringLiteral("unshare"), QStringLiteral("rm"), QStringLiteral("-rf"), QStringLiteral("--"), home});
    if (!keepMade) QDir().rmdir(all);
}

void Keeper::tell(const QString &title, const QString &text, bool good)
{
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                       QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    QVariantMap hints{{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.Once")}};
    if (good) hints.insert(QStringLiteral("transient"), true);
    call << tr("Just this once") << uint(0) << QStringLiteral("org.zirah.Once") << title.left(200) << text << QStringList() << hints << 6000;
    QDBusConnection::sessionBus().call(call, QDBus::Block, 2000);
}
}
