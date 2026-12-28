// zirah-apps-box: the Debian apps box and the Fedora box, the Linux boxes
// (Lockers, rootless Podman) that software packages install into. Zirah's
// own system is sealed (read-only /usr), so a .deb, an .rpm or a single-file
// app (AppImage) never goes into it; it goes into a box of the person's own,
// made by itself the first time.
//
// A box here is an ordinary Lockers box (label org.zirah.box=1, its own home
// in ~/Linux files/NAME), with label org.zirah.box.apps=SYSTEM, made from the
// plain distribution image (debian:13, fedora:45). It sees the visible
// folders read and write (Desktop, Documents, Downloads, Music, Pictures,
// Videos, at the same paths), never the dotfiles or other apps' data; it gets
// the session's windows (Wayland), sound and microphone (PipeWire), the
// cameras, the GPU and the network. The person has no sudo inside; packages
// go in as the box's root (which is the person outside, through user
// namespaces). Its apps are exported as Lockers does, as
// ~/.local/share/applications/zirah-box-BOX-APP.desktop with the box's badge
// (X-Zirah-Box*), plus X-Zirah-Box-Package so removing knows what to take
// out. What was installed is kept in ~/.local/share/zirah/boxes/BOX/apps.json
// (sizes, the parts each package brought, the repositories it added).
//
// Commands print one JSON object per line as they go
//   {"stage": "auth|image|walls|package|apps|remove|update", "progress": 0..1, "text": …}
// and end with {"done": true, …} (exit 0) or {"error": "…"} (exit 1):
//
//   zirah-apps-box size SYSTEM            before making a box: its download size (asks the registry)
//   zirah-apps-box install FILE [--sha256 SUM] [--name NAME]
//                                          .deb → Debian apps box, .rpm → Fedora box, AppImage → kept in
//                                          the Debian apps box. Asks for an administrator's password first
//                                          (polkit org.zirah.software.box), makes the box if needed.
//   zirah-apps-box once-image debian|fedora   the saved copy fresh boxes for "Open it just this once"
//                                          (src/once) start from, made the first time: {"image": NAME}
//   zirah-apps-box remove DESKTOP-ID      takes the app out of its box, with the parts only it needed;
//                                          the box goes with its last app (its home stays)
//                                          An app of any other box (one the person made in Lockers) is
//                                          uninstalled in that box, with its own package manager
//                                          (boxremove.h): --as STATE and --with NAMES are what "look" said
//                                          and the person saw; anything else than that isn't done
//   zirah-apps-box look DESKTOP-ID        for such an app: what would happen (one JSON object)
//   zirah-apps-box rest BOX               stops a box "look" had to start, unless something runs in it
//   zirah-apps-box update [SYSTEM]        apt/dnf upgrade in each apps box (the daily user timer;
//                                          waits on metered networks unless --anyway)
//   zirah-apps-box list                   everything installed in apps boxes, with sizes (one JSON object)
//   zirah-apps-box walls SYSTEM --mic on|off   mic and camera for the box (Lockers' switch): the box is
//                                          made again from a snapshot of itself, so nothing installed is lost
//
// ZIRAH_APPS_BOX_SAMPLE=FILE: "list" prints that file instead (pictures without Podman).
#include "boxremove.h"
#include "boxshm.h"
#include "boxuse.h"
#include "chromiumflags.h"
#include "doorsrules.h"
#include "registry.h"
#include "unixhttp.h"
#include "../common/diarytell.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

#include <cstdio>
#include <fcntl.h>
#include <functional>
#include <sys/file.h>
#include <unistd.h>

using namespace lockers;

namespace
{
// ---- the two boxes ---------------------------------------------------------------------
struct Kind
{
    QString key, box, title, os, image, letter, hue, pm;
};
const Kind &debian()
{
    static const Kind k{"debian", "debian-apps", "Debian apps box", "Debian 13", "docker.io/library/debian:13", "D", "#BE123C", "apt"};
    return k;
}
const Kind &fedora()
{
    static const Kind k{"fedora", "fedora-apps", "Fedora box", "Fedora 45", "registry.fedoraproject.org/fedora:45", "F", "#2563EB", "dnf"};
    return k;
}
const Kind *kindFor(const QString &key)
{
    if (key == "debian" || key == "debian-apps") return &debian();
    if (key == "fedora" || key == "fedora-apps") return &fedora();
    return nullptr;
}

// Single-file apps expect a desktop's usual libraries; the first one kept or
// opened puts them in the Debian apps box
const QStringList kAppImageBase{
    "libgtk-3-0t64", "libnss3", "libasound2t64", "libgbm1", "libgl1", "libegl1", "libgl1-mesa-dri", "libxkbcommon0",
    "libfontconfig1", "libx11-xcb1", "libxss1", "libsecret-1-0", "libnotify4", "libwayland-client0", "libwayland-egl1",
    "libwayland-cursor0", "libdbus-1-3", "libglib2.0-0t64", "libxtst6", "libdrm2", "libcups2t64", "libatk-bridge2.0-0t64",
    "libgdk-pixbuf-2.0-0", "libpulse0", "zlib1g", "librsvg2-common", "ca-certificates"};

// ---- output -------------------------------------------------------------------------------
void say(const QJsonObject &o)
{
    std::fputs(QJsonDocument(o).toJson(QJsonDocument::Compact).constData(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}
int fail(const QString &why)
{
    say({{"error", why}});
    return 1;
}
void stage(const QString &name, double progress, const QString &text, QJsonObject extra = {})
{
    extra.insert("stage", name);
    if (progress >= 0) extra.insert("progress", qBound(0.0, progress, 1.0));
    if (!text.isEmpty()) extra.insert("text", text);
    say(extra);
}
QString tr(const char *s) { return QCoreApplication::translate("AppsBox", s); }

QString niceSize(qint64 b)
{
    if (b < 1000 * 1000) return tr("%1 kB").arg(qMax<qint64>(1, b / 1000));
    if (b < 1000LL * 1000 * 1000) return tr("%1 MB").arg(qRound64(b / 1e6));
    return tr("%1 GB").arg(QString::number(b / 1e9, 'f', 1));
}

// ---- running things --------------------------------------------------------------------
struct Ran
{
    int code = -1;
    QByteArray out, err;
};
Ran run(const QString &program, const QStringList &args, int timeoutMs = -1)
{
    Ran r;
    QProcess p;
    p.start(program, args);
    if (!p.waitForStarted(10000)) { r.err = "couldn't start " + program.toUtf8(); return r; }
    p.closeWriteChannel();
    if (!p.waitForFinished(timeoutMs)) { p.kill(); p.waitForFinished(2000); r.err = "timed out"; return r; }
    r.code = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    r.out = p.readAllStandardOutput();
    r.err = p.readAllStandardError();
    return r;
}
Ran podman(const QStringList &args, int timeoutMs = -1) { return run("podman", args, timeoutMs); }
// As root inside the box (the person outside)
Ran inBox(const Kind &k, const QString &script, int timeoutMs = -1)
{
    return podman({"exec", "--user", "root", k.box, "sh", "-c", script}, timeoutMs);
}

// The Debian apps box installs without recommended extras (0.9.7): for the
// apps opened in Zirah and for their updates. Written at every install and
// update, so boxes made before it have it too.
const QString kNoRecommends = QStringLiteral(
    "printf 'APT::Install-Recommends \"false\";\\nAPT::Install-Suggests \"false\";\\n' > /etc/apt/apt.conf.d/90zirah-no-recommends; ");

// Packages that add their maker's repository write its key with gpg as they
// install ("… | gpg --dearmor > /usr/share/keyrings/microsoft.gpg", VS Code's
// postinst). debian:13 has no gpg, so the file came out empty, apt turned the
// repository off ("… InRelease is not signed") and the app never updated with
// the box (28 Dec 2026). The Debian apps box has gpg since 0.9.11 (kGpg: made
// with it, or before the next .deb for older boxes), and zirah_keys mends the
// keys left empty before then: for each key a repository names that is empty
// or missing, the packages whose own set-up names it run it again
// (dpkg-reconfigure), with gpg, once the empty file is gone (their set-up
// writes a key only when there is no file). It prints a line for each key it
// wrote. As the box's root.
const QString kGpg = QStringLiteral(
    "command -v gpg >/dev/null 2>&1 || DEBIAN_FRONTEND=noninteractive apt-get install -y -q --no-install-recommends gpg >/dev/null 2>&1 || true; ");
const QString kRepairKeys = QStringLiteral(
    "zirah_keys() {\n"
    "  for f in /etc/apt/sources.list /etc/apt/sources.list.d/*.list /etc/apt/sources.list.d/*.sources; do\n"
    "    [ -f \"$f\" ] || continue\n"
    "    sed -n -e 's/^[[:space:]]*[Ss]igned-[Bb]y:[[:space:]]*\\(\\/[^[:space:],]*\\).*/\\1/p' -e 's/.*[[ ]signed-by=\\(\\/[^] ,]*\\).*/\\1/p' \"$f\"\n"
    "  done | sort -u | while read -r key; do\n"
    "    [ ! -s \"$key\" ] || continue\n"
    "    pkgs=$(grep -l -F -- \"$key\" /var/lib/dpkg/info/*.postinst 2>/dev/null | sed 's|.*/||; s|\\.postinst$||' | sort -u)\n"
    "    [ -n \"$pkgs\" ] || continue\n"
    "    command -v gpg >/dev/null 2>&1 || DEBIAN_FRONTEND=noninteractive apt-get install -y -q --no-install-recommends gpg >/dev/null 2>&1 || continue\n"
    "    if [ -f \"$key\" ] && [ ! -s \"$key\" ]; then rm -f \"$key\"; fi\n"
    "    for p in $pkgs; do DEBIAN_FRONTEND=noninteractive dpkg-reconfigure -f noninteractive \"$p\" </dev/null >/dev/null 2>&1 || true; done\n"
    "    [ ! -s \"$key\" ] || echo \"zirah-keys: $key written again by\" $pkgs\n"
    "  done\n"
    "}\n");

// The packages `inside` (a .deb in the box) would bring with recommended
// extras that it doesn't without, and their size installed (apt's own figures)
QStringList leftOutBy(const Kind &k, const QString &inside, qint64 *bytes)
{
    auto installs = [&](const QString &how) {
        QStringList names;
        for (const QByteArray &l : inBox(k, "apt-get -s " + how + " install " + inside).out.split('\n'))
            if (l.startsWith("Inst ")) names << QString::fromUtf8(l.split(' ').value(1));
        return names;
    };
    const QStringList without = installs(QStringLiteral("-o APT::Install-Recommends=false"));
    QStringList left;
    for (const QString &n : installs(QStringLiteral("-o APT::Install-Recommends=true")))
        if (!without.contains(n) && QRegularExpression("^[A-Za-z0-9][A-Za-z0-9+._:-]*$").match(n).hasMatch()) left << n;
    *bytes = 0;
    if (left.isEmpty()) return left;
    for (const QByteArray &l : inBox(k, "apt-cache show --no-all-versions " + left.join(' ') + " 2>/dev/null").out.split('\n'))
        if (l.startsWith("Installed-Size:")) *bytes += l.mid(15).trimmed().toLongLong() * 1024;
    return left;
}

// What the last install in a box left out, for its page in Lockers (boxesdoors.cpp)
void sayLeftOut(const Kind &k, const QString &app, const QString &package, const QStringList &left, qint64 bytes)
{
    const QString file = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/lockers-left-out.json");
    QFile in(file);
    QJsonObject all = in.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(in.read(256 * 1024)).object() : QJsonObject();
    in.close();
    all.insert(k.box, QJsonObject{{"app", app}, {"package", package}, {"count", int(left.size())}, {"bytes", bytes},
                                  {"packages", QJsonArray::fromStringList(left.mid(0, 40))}, {"at", QDateTime::currentMSecsSinceEpoch()}});
    QDir().mkpath(QFileInfo(file).path());
    QSaveFile out(file);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(all).toJson(QJsonDocument::Compact));
        out.commit();
    }
}

// Runs and hands each line of standard output to onLine as it comes; returns the exit code
int runLines(const QString &program, const QStringList &args, const std::function<void(const QByteArray &)> &onLine, QByteArray *err = nullptr)
{
    QProcess p;
    p.start(program, args);
    if (!p.waitForStarted(10000)) return -1;
    p.closeWriteChannel();
    QByteArray pending;
    while (p.state() != QProcess::NotRunning || p.bytesAvailable()) {
        if (!p.bytesAvailable()) p.waitForReadyRead(500);
        pending += p.readAllStandardOutput();
        if (err) *err += p.readAllStandardError();
        int nl;
        while ((nl = pending.indexOf('\n')) >= 0) {
            onLine(pending.left(nl));
            pending.remove(0, nl + 1);
        }
        if (p.state() == QProcess::NotRunning && !p.bytesAvailable()) break;
    }
    p.waitForFinished(-1);
    pending += p.readAllStandardOutput();
    if (err) *err += p.readAllStandardError();
    for (const QByteArray &l : pending.split('\n'))
        if (!l.isEmpty()) onLine(l);
    return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
}

QString lastWords(const QByteArray &text, int lines = 3)
{
    QStringList out;
    for (const QByteArray &l : text.split('\n'))
        if (!l.trimmed().isEmpty()) out << QString::fromUtf8(l.trimmed());
    return out.mid(qMax(0, int(out.size()) - lines)).join('\n');
}

QString shellQuote(const QString &s)
{
    QString q = s;
    q.replace('\'', "'\\''");
    return '\'' + q + '\'';
}

// ---- where things are --------------------------------------------------------------------
QString appsDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/applications"; }
QString boxData(const Kind &k) { return QDir::homePath() + "/.local/share/zirah/boxes/" + k.box; }
QString boxHome(const Kind &k) { return QDir::homePath() + "/Linux files/" + k.box; }
QString recordPath(const Kind &k) { return boxData(k) + "/apps.json"; }

QJsonObject loadRecord(const Kind &k)
{
    QFile f(recordPath(k));
    if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}
void saveRecord(const Kind &k, const QJsonObject &o)
{
    QDir().mkpath(boxData(k));
    QSaveFile f(recordPath(k));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    f.commit();
}

QHash<QString, QString> parseEntry(const QByteArray &text)
{
    QHash<QString, QString> kv;
    bool in = false;
    for (const QByteArray &raw : text.split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.startsWith('[')) { in = line == "[Desktop Entry]"; continue; }
        if (!in || line.isEmpty() || line.startsWith('#')) continue;
        const int eq = line.indexOf('=');
        if (eq > 0 && !kv.contains(line.left(eq).trimmed())) kv.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
    }
    return kv;
}
QHash<QString, QString> readEntryFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 256 * 1024) return {};
    return parseEntry(f.readAll());
}

QString desktopIdFor(const QString &box, const QString &appKey)
{
    QString key = appKey;
    key.replace(QRegularExpression("[^A-Za-z0-9_.-]"), "_");
    return "zirah-box-" + box + '-' + key;
}

void setPinned(const QString &desktopId, bool on)
{
    QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Shell", "/org/zirah/Shell", "org.zirah.Shell", "SetPinned");
    m.setArguments({desktopId, on});
    QDBusConnection::sessionBus().call(m, QDBus::Block, 3000);
}

// The network: metered? (written by the security service; no file: not metered)
QString meteredName()
{
    QFile f(qEnvironmentVariable("ZIRAH_NET_FILE", QStringLiteral("/run/zirah-net/network.json")));
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QJsonObject o = QJsonDocument::fromJson(f.read(64 * 1024)).object();
    if (!o.value("metered").toBool(false)) return {};
    if (!o.value("waits").toObject().value("downloads").toBool(true)) return {};
    const QString name = o.value("name").toString();
    return name.isEmpty() ? tr("This network") : name;
}

// ---- the box itself --------------------------------------------------------------------
struct BoxState
{
    bool exists = false, running = false;
    QString id, imageId;
    QStringList uses;
    QString made;
};
BoxState inspect(const QString &box)
{
    BoxState s;
    const Ran r = podman({"container", "inspect", box});
    if (r.code != 0) return s;
    const QJsonObject c = QJsonDocument::fromJson(r.out).array().at(0).toObject();
    const QJsonObject labels = c.value("Config").toObject().value("Labels").toObject();
    if (labels.value("org.zirah.box").toString() != "1") return s;   // something else has the name
    s.exists = true;
    s.running = c.value("State").toObject().value("Running").toBool();
    s.id = c.value("Id").toString();
    s.imageId = c.value("Image").toString();
    s.uses = labels.value("org.zirah.box.uses").toString().split(',', Qt::SkipEmptyParts);
    s.made = c.value("Created").toString();
    return s;
}
BoxState inspect(const Kind &k) { return inspect(k.box); }

// The diary of apps in lockers (src/diary), told without a word of its own: what
// this program prints is read by whoever started it
void tellDiary(const QStringList &args)
{
    QProcess p;
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(QProcess::nullDevice());
    p.start(QStringLiteral("/usr/bin/zirah-diary"), args);
    p.waitForFinished(60 * 60 * 1000);   // (a big box's copy takes a while; cut short is safe)
}

// A putting back to an earlier day that was left in the middle is finished before this
// program holds the box's lock, which that needs for itself. False: it can't be, so nothing
// is done in the box (the person is told why; src/diary)
bool putBackDone(const QString &box)
{
    if (!zirah::putBackLeft(QStringLiteral("box_") + box)) return true;
    tellDiary({QStringLiteral("ready"), QStringLiteral("box:") + box});
    return !zirah::putBackLeft(QStringLiteral("box_") + box);
}

// Starts it (or restarts it once when it was started before this login: its
// window and sound sockets are the session's), the way zirah-box does
bool startBox(const QString &box, QString *why = nullptr)
{
    if (!putBackDone(box)) return false;
    // As long as this program works in it, "Stop when I'm not using it" leaves
    // the box alone (its lock, shared; boxidle.cpp)
    static QSet<QString> held;
    if (!held.contains(box)) {
        const QString lock = boxLockFile(box);
        QDir().mkpath(QFileInfo(lock).path());
        const int fd = open(QFile::encodeName(lock).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (fd >= 0 && flock(fd, LOCK_SH) == 0) held << box;
        else if (fd >= 0) close(fd);
    }
    const Ran r = run("zirah-box", {"run", box, "true"}, 120000);
    if (r.code != 0 && why) *why = lastWords(r.err, 1);
    return r.code == 0;
}
bool startBox(const Kind &k) { return startBox(k.box); }

bool pullImage(const Kind &k)
{
    if (podman({"image", "exists", k.image}).code == 0) {
        stage("image", 1, tr("%1 is here already").arg(k.os));
        return true;
    }
    stage("image", 0, tr("Getting %1…").arg(k.os));
    QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (runtime.isEmpty()) runtime = "/run/user/" + QString::number(getuid());
    const QString sock = runtime + "/podman/podman.sock";
    if (!QFileInfo::exists(sock)) {
        const Ran r = podman({"pull", "--quiet", k.image});
        if (r.code != 0) { say({{"error", tr("Couldn't get %1: %2").arg(k.os, lastWords(r.err, 1))}}); return false; }
        stage("image", 1, tr("%1 is here").arg(k.os));
        return true;
    }
    // Docker's create-image call reports each part's bytes as they arrive
    const ImageRef ref = ImageRef::parse(k.image);
    QUrlQuery q;
    q.addQueryItem("fromImage", ref.registry + '/' + ref.repo);
    q.addQueryItem("tag", ref.tag);
    QEventLoop loop;
    QHash<QString, QPair<qint64, qint64>> parts;
    QString error;
    bool ok = false;
    QElapsedTimer lastSaid;
    lastSaid.start();
    auto *h = new UnixHttp(sock);
    QObject::connect(h, &UnixHttp::line, [&](const QByteArray &line) {
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        if (o.contains("error")) { error = o.value("error").toString(); return; }
        const QString id = o.value("id").toString(), status = o.value("status").toString();
        const QJsonObject d = o.value("progressDetail").toObject();
        if (id.size() >= 8) {
            auto &p = parts[id];
            if (d.contains("total")) p.second = qint64(d.value("total").toDouble());
            if (d.contains("current")) p.first = qint64(d.value("current").toDouble());
            if ((status.contains("complete", Qt::CaseInsensitive) || status.contains("exists", Qt::CaseInsensitive)) && p.second) p.first = p.second;
        }
        qint64 cur = 0, total = 0;
        for (const auto &p : std::as_const(parts)) { cur += p.first; total += p.second; }
        if (total > 0 && lastSaid.elapsed() > 300) {
            lastSaid.restart();
            stage("image", double(cur) / total, tr("Getting %1: %2 of %3").arg(k.os, niceSize(cur), niceSize(total)),
                  {{"bytes", double(cur)}, {"total", double(total)}});
        }
    });
    QObject::connect(h, &UnixHttp::finished, [&](int status, const QByteArray &body) {
        if (status != 200 && error.isEmpty()) error = QString::fromUtf8(body).trimmed().left(200);
        ok = error.isEmpty();
        loop.quit();
    });
    QObject::connect(h, &UnixHttp::failed, [&](const QString &why) {
        error = why;
        loop.quit();
    });
    h->post("/images/create?" + q.toString(QUrl::FullyEncoded));
    loop.exec();
    if (!ok || podman({"image", "exists", k.image}).code != 0) {
        say({{"error", tr("Couldn't get %1: %2").arg(k.os, error.isEmpty() ? tr("the download stopped") : error)}});
        return false;
    }
    stage("image", 1, tr("%1 is here").arg(k.os));
    return true;
}

// The visible folders, at the same paths, read and write
QStringList visibleFolders()
{
    QStringList out;
    for (const auto loc : {QStandardPaths::DesktopLocation, QStandardPaths::DocumentsLocation, QStandardPaths::DownloadLocation,
                           QStandardPaths::MusicLocation, QStandardPaths::PicturesLocation, QStandardPaths::MoviesLocation}) {
        const QString p = QStandardPaths::writableLocation(loc);
        if (!p.isEmpty() && p != QDir::homePath() && QFileInfo(p).isDir() && !out.contains(p)) out << p;
    }
    return out;
}

QStringList createArgs(const Kind &k, const QString &image, bool mic)
{
    const QString home = QDir::homePath();
    const QString uid = QString::number(getuid());
    QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (runtime.isEmpty()) runtime = "/run/user/" + uid;
    const QString inRun = "/run/user/" + uid;
    QDir().mkpath(boxHome(k));
    QStringList uses{"windows", "sound", "network"};
    QStringList args{"create", "--name", k.box, "--hostname", k.box,
                     "--label", "org.zirah.box=1", "--label", "org.zirah.box.system=" + k.os,
                     "--label", "org.zirah.box.home=" + boxHome(k), "--label", "org.zirah.lockers=1",
                     "--label", "org.zirah.box.apps=" + k.key,
                     "--annotation", "org.zirah.box=1", "--annotation", "org.zirah.box.system=" + k.os,
                     "--userns", "keep-id", "--init",
                     // A desktop's /dev/shm, not Podman's 64 MB (boxshm.h)
                     shmSizeArg(),
                     "--volume", boxHome(k) + ':' + home,
                     "--env", "XDG_RUNTIME_DIR=" + inRun, "--env", "HOME=" + home,
                     "--env", "LANG=" + qEnvironmentVariable("LANG", "C.UTF-8"), "--workdir", home};
    for (const QString &f : visibleFolders()) args << "--volume" << f + ':' + f;
    const QString wl = qEnvironmentVariable("WAYLAND_DISPLAY", "wayland-1");
    const QString sock = wl.startsWith('/') ? wl : runtime + '/' + wl;
    args << "--volume" << sock + ':' + inRun + "/wayland-0" << "--env" << "WAYLAND_DISPLAY=wayland-0"
         << "--env" << "XDG_SESSION_TYPE=wayland" << "--env" << "QT_QPA_PLATFORM=wayland;xcb" << "--env" << "GDK_BACKEND=wayland,x11"
         << "--env" << "SDL_VIDEODRIVER=wayland,x11" << "--env" << "MOZ_ENABLE_WAYLAND=1" << "--env" << "ELECTRON_OZONE_PLATFORM_HINT=wayland"
         << "--volume" << "/usr/share/fonts:/usr/local/share/fonts/zirah:ro";
    // Sound. With the microphone off the box gets only Zirah's sound door
    // for boxes (pipewire-pulse's restricted address, where recording is
    // blocked), never PipeWire itself
    const QString nomic = runtime + "/pulse/zirah-box";
    if (mic) {
        if (QFileInfo::exists(runtime + "/pipewire-0")) args << "--volume" << runtime + "/pipewire-0:" + inRun + "/pipewire-0";
        if (QFileInfo::exists(runtime + "/pulse/native"))
            args << "--volume" << runtime + "/pulse/native:" + inRun + "/pulse/native" << "--env" << "PULSE_SERVER=unix:" + inRun + "/pulse/native";
        // Cameras, as they are now
        for (const QFileInfo &v : QDir("/dev").entryInfoList({"video*"}, QDir::System))
            args << "--device" << v.filePath();
        uses << "mic";
    } else if (QFileInfo::exists(nomic)) {
        args << "--volume" << nomic + ':' + inRun + "/pulse/native" << "--env" << "PULSE_SERVER=unix:" + inRun + "/pulse/native";
    }
    if (QFileInfo::exists("/dev/dri")) { args << "--device" << "/dev/dri"; uses << "gpu"; }
    args << "--label" << "org.zirah.box.uses=" + uses.join(',');
    args << image << "sleep" << "infinity";
    return args;
}

// As the box's root, once: the person's runtime folder, quiet package
// installs, the person's language, fresh package lists
bool setUpBox(const Kind &k)
{
    stage("walls", 0.1, tr("Setting up the box: your visible folders, windows, sound"));
    if (!startBox(k)) { say({{"error", tr("The box didn't start.")}}); return false; }
    const QString lang = qEnvironmentVariable("LANG", "C.UTF-8");
    const QString script = QStringLiteral(
        "set -e\n"
        "u=$(getent passwd %1 | cut -d: -f1)\n"
        "[ -n \"$u\" ] || { echo 'Your account is missing in the box' >&2; exit 1; }\n"
        "mkdir -p /run/user/%1 && chown %1:$(id -g \"$u\") /run/user/%1 && chmod 0700 /run/user/%1\n"
        "echo %2 > /etc/hostname 2>/dev/null || true\n"
        "mkdir -p /var/cache/zirah-install && chmod 0700 /var/cache/zirah-install\n")
        .arg(getuid()).arg(k.box);
    QString pm;
    if (k.pm == "apt")
        pm = kNoRecommends + "\n" + QStringLiteral(
                 "printf 'Dpkg::Options { \"--force-confdef\"; \"--force-confold\"; };\\nAPT::Get::Assume-Yes \"true\";\\n' > /etc/apt/apt.conf.d/50zirah\n"
                 "export DEBIAN_FRONTEND=noninteractive\n"
                 "apt-get update -q >/dev/null\n") +
             kGpg + "\n" + QStringLiteral(
                 "case %1 in C|C.*|POSIX) ;; *) apt-get install -y -q --no-install-recommends locales >/dev/null &&"
                 " { grep -q \"^%1 \" /etc/locale.gen || echo \"%1 UTF-8\" >> /etc/locale.gen; } && locale-gen >/dev/null || true ;; esac\n")
                 .arg(lang);
    else
        pm = QStringLiteral("dnf -y -q makecache >/dev/null 2>&1 || true\n"
                            "case %1 in C|C.*|POSIX) ;; *) dnf -y -q install glibc-langpack-%2 >/dev/null 2>&1 || true ;; esac\n")
                 .arg(lang, lang.section('_', 0, 0).section('.', 0, 0));
    // Apps that only draw with X11 work in it from the start (26 Dec 2026, the user: "enable
    // x11 by default", "it should be installed"): Xwayland and what Zirah's xwayland-satellite
    // needs, the packages Lockers' "Apps that need X11" adds (Boxes::setX11). Debian 13's and
    // Fedora's are new enough for it. A box without them still works, X11 apps aside
    const bool x11 = QFileInfo(QStringLiteral("/usr/libexec/zirah/xwayland-satellite")).isExecutable();
    if (x11)
        pm += k.pm == "apt"
            ? QStringLiteral("apt-get install -y -q --no-install-recommends xwayland libxcb1 libxcb-cursor0 libegl1 libegl-mesa0 libgl1-mesa-dri >/dev/null 2>&1 || true\n")
            : QStringLiteral("dnf -y -q install xorg-x11-server-Xwayland libxcb xcb-util-cursor mesa-libEGL mesa-dri-drivers >/dev/null 2>&1 || true\n");
    stage("walls", 0.35, tr("Setting up the box: your visible folders, windows, sound"));
    const Ran r = inBox(k, script + pm, 20 * 60 * 1000);
    if (r.code != 0) { say({{"error", tr("Couldn't set the box up: %1").arg(lastWords(r.err, 2))}}); return false; }
    // On Lockers' list of boxes with their own X server (zirah-box starts it for their apps)
    if (x11 && inBox(k, QStringLiteral("command -v Xwayland >/dev/null")).code == 0) {
        const QString list = QDir::homePath() + "/.config/zirah/lockers/x11-boxes";
        QFile old(list);
        QStringList boxes;
        if (old.open(QIODevice::ReadOnly))
            for (const QByteArray &l : old.read(65536).split('\n'))
                if (!l.trimmed().isEmpty()) boxes << QString::fromUtf8(l.trimmed());
        if (!boxes.contains(k.box)) {
            boxes << k.box;
            QDir().mkpath(QFileInfo(list).path());
            QSaveFile f(list);
            if (f.open(QIODevice::WriteOnly)) { f.write((boxes.join('\n') + '\n').toUtf8()); f.commit(); }
        }
    }
    stage("walls", 1, tr("The box is ready"));
    return true;
}

// The box, made the first time
bool ensureBox(const Kind &k, bool *made = nullptr)
{
    if (made) *made = false;
    const BoxState s = inspect(k);
    if (s.exists) {
        if (!startBox(k)) { say({{"error", tr("The %1 didn't start.").arg(k.title)}}); return false; }
        return true;
    }
    if (made) *made = true;
    stage("making", -1, tr("Making the %1").arg(k.title), {{"box", k.title}, {"os", k.os}});
    if (!pullImage(k)) return false;
    stage("walls", 0, tr("Setting up the box: your visible folders, windows, sound"));
    const QJsonObject rec = loadRecord(k);
    const bool mic = rec.value("mic").toBool(true);
    const Ran c = podman(createArgs(k, k.image, mic));
    if (c.code != 0) { say({{"error", tr("Couldn't make the box: %1").arg(lastWords(c.err, 1))}}); return false; }
    if (!setUpBox(k)) {
        podman({"rm", "--force", k.box});
        return false;
    }
    QJsonObject r = rec;
    r.insert("system", k.key);
    r.insert("made", QDateTime::currentDateTime().toString(Qt::ISODate));
    if (!r.contains("apps")) r.insert("apps", QJsonArray());
    saveRecord(k, r);
    return true;
}

// ---- the administrator's password --------------------------------------------------------
bool authorized(const QString &what)
{
    stage("auth", -1, tr("Waiting for an administrator’s password…"));
    // polkit asks the session's agent (the shell) on this process's behalf
    // (no details: polkit takes them only from root; the message names the action)
    Q_UNUSED(what)
    const Ran r = run("pkcheck", {"--action-id", "org.zirah.software.box", "--process", QString::number(getpid()),
                                  "--allow-user-interaction"},
                      10 * 60 * 1000);
    if (r.code == 0) return true;
    if (r.code == 2 || r.code == 1) say({{"error", tr("Nothing was installed: the password wasn’t given.")}, {"auth", "no"}});
    else say({{"error", tr("Nothing was installed: the password couldn’t be checked.")}, {"auth", "error"}});
    return false;
}

// ---- exporting apps --------------------------------------------------------------------
QString copyIcon(const Kind &k, const QString &iconName, const QString &hostRoot = {})
{
    if (iconName.isEmpty()) return {};
    const QString iconDir = boxData(k) + "/icons";
    QDir().mkpath(iconDir);
    QString path;
    if (iconName.startsWith('/')) {
        path = iconName;
    } else {
        const Ran f = podman({"exec", k.box, "sh", "-c", QStringLiteral(
            "for s in scalable 512x512 256x256 128x128 96x96 64x64 48x48; do\n"
            "  for e in svg png; do f=/usr/share/icons/hicolor/$s/apps/%1.$e; [ -f \"$f\" ] && { echo \"$f\"; exit 0; }; done\n"
            "done\n"
            "for e in svg png xpm; do f=/usr/share/pixmaps/%1.$e; [ -f \"$f\" ] && { echo \"$f\"; exit 0; }; done\n"
            "exit 1\n").arg(QString(iconName).remove(QRegularExpression("[^A-Za-z0-9_.+-]")))});
        if (f.code != 0) return {};
        path = QString::fromUtf8(f.out).trimmed();
    }
    const QString dest = iconDir + '/' + QFileInfo(path).fileName();
    if (!hostRoot.isEmpty() && path.startsWith(QDir::homePath() + '/')) {
        // Inside the box's home: that is a folder on this computer
        QFile::remove(dest);
        return QFile::copy(boxHome(k) + path.mid(QDir::homePath().size()), dest) ? dest : QString();
    }
    return podman({"cp", k.box + ':' + path, dest}).code == 0 ? dest : QString();
}

// "Apps in your Linux boxes" written again (zirah-box-doors router), not waited for
void routerChanged()
{
    QProcess::startDetached(QStringLiteral("/usr/libexec/zirah/zirah-box-doors"), {QStringLiteral("router")});
}

// Writes an app's entry the way Lockers does, with what removing needs
QString writeEntry(const Kind &k, const QString &key, const QHash<QString, QString> &kv, const QString &exec, const QString &icon,
                   const QString &package, const QString &kind)
{
    const QString id = desktopIdFor(k.box, key);
    QStringList lines{"[Desktop Entry]", "Type=Application", "Name=" + kv.value("Name")};
    for (auto it = kv.cbegin(); it != kv.cend(); ++it)
        if (it.key().startsWith("Name[") || it.key().startsWith("Comment[") || it.key().startsWith("GenericName[")) lines << it.key() + '=' + it.value();
    if (!kv.value("Comment").isEmpty()) lines << "Comment=" + kv.value("Comment");
    if (!kv.value("GenericName").isEmpty()) lines << "GenericName=" + kv.value("GenericName");
    lines << "Icon=" + (icon.isEmpty() ? QStringLiteral("application-x-executable") : icon)
          << "Exec=zirah-box run " + k.box + ' ' + exec
          << "TryExec=zirah-box"
          << "Terminal=" + QString(kv.value("Terminal") == "true" ? "true" : "false");
    // Its kinds of link (x-scheme-handler/…) aren't the computer's: they come
    // through "Apps in your Linux boxes" to the box that asked (doorsrules.h)
    QStringList schemes;
    for (const char *key2 : {"Categories", "MimeType", "Keywords"}) {
        const QString value = qstrcmp(key2, "MimeType") == 0 ? lockers::doors::documentTypes(kv.value(key2), &schemes) : kv.value(key2);
        if (!value.isEmpty()) lines << QString::fromLatin1(key2) + '=' + value;
    }
    lines << "StartupWMClass=" + kv.value("StartupWMClass", key)
          << "X-Zirah-Box=" + k.box << "X-Zirah-Box-App=" + key << "X-Zirah-Box-System=" + k.os
          << "X-Zirah-Box-Letter=" + k.letter << "X-Zirah-Box-Hue=" + k.hue
          << "X-Zirah-Box-Package=" + package << "X-Zirah-Installed=" + kind;
    if (!schemes.isEmpty()) lines << "X-Zirah-Box-Schemes=" + schemes.join(';') + ';';
    QDir().mkpath(appsDir());
    QSaveFile f(appsDir() + '/' + id + ".desktop");
    if (!f.open(QIODevice::WriteOnly)) return {};
    f.write((lines.join('\n') + '\n').toUtf8());
    return f.commit() ? id : QString();
}

// The app entries a package put in the box, exported; returns their ids
QJsonArray exportPackage(const Kind &k, const QString &package, bool pinFirst)
{
    const QString list = k.pm == "apt" ? "dpkg -L " + shellQuote(package) : "rpm -ql " + shellQuote(package);
    const Ran r = podman({"exec", k.box, "sh", "-c",
                          list + " 2>/dev/null | grep -E '^/usr/share/applications/[^/]+\\.desktop$' | while read -r f; do "
                                 "[ -f \"$f\" ] && { echo \"@@ENTRY $f\"; cat \"$f\"; echo; }; done"});
    // A Chromium-based browser or an Electron app: its command gets Wayland's
    // and the input method's switches (Zirah has no X11; typing goes
    // through Fcitx and text-input-v3: chromiumflags.h)
    const bool chromium = podman({"exec", k.box, "sh", "-c",
                                  list + " 2>/dev/null | grep -q -E '/(chrome-sandbox|app\\.asar|libcef\\.so|chrome_crashpad_handler)$'"}).code == 0;
    QJsonArray out;
    for (const QString &part : QString::fromUtf8(r.out).split("@@ENTRY ", Qt::SkipEmptyParts)) {
        const QString path = part.section('\n', 0, 0).trimmed();
        const QString key = QFileInfo(path).completeBaseName();
        const QHash<QString, QString> kv = parseEntry(part.section('\n', 1).toUtf8());
        if (kv.value("Type", "Application") != "Application" || kv.value("NoDisplay") == "true" || kv.value("Hidden") == "true") continue;
        if (kv.value("Name").isEmpty() || kv.value("Exec").isEmpty()) continue;
        const QString icon = copyIcon(k, kv.value("Icon"));
        QString exec = kv.value("Exec");
        if (chromium || zirah::chromium::commandLooksChromium(exec))
            exec = zirah::chromium::withSwitches(exec, exec.section(' ', 0, 0).remove('"'));
        const QString id = writeEntry(k, key, kv, exec, icon, package, k.pm == "apt" ? "deb" : "rpm");
        if (id.isEmpty()) continue;
        if (pinFirst && out.isEmpty()) setPinned(id, true);
        out << QJsonObject{{"id", id}, {"name", kv.value("Name")}, {"icon", icon}};
    }
    return out;
}

// A package with no window of its own: its programs as commands in Zirah
// Terminal (~/.local/bin scripts, as Lockers writes them), never taking the
// place of a command Zirah has
QJsonArray addCommands(const Kind &k, const QString &package)
{
    const QString list = k.pm == "apt" ? "dpkg -L " + shellQuote(package) : "rpm -ql " + shellQuote(package);
    const Ran r = podman({"exec", k.box, "sh", "-c", list + " 2>/dev/null | grep -E '^/usr/bin/[^/]+$' | head -n 5"});
    QJsonArray out;
    const QString dir = QDir::homePath() + "/.local/bin";
    QStringList path = qEnvironmentVariable("PATH", "/usr/local/bin:/usr/bin:/bin").split(':', Qt::SkipEmptyParts);
    path.removeAll(dir);
    path.removeIf([](const QString &p) { return p.endsWith(QLatin1String("/zirah/box-commands")); });   // other boxes' (boxanswers.h)
    for (const QString &file : QString::fromUtf8(r.out).split('\n', Qt::SkipEmptyParts)) {
        const QString name = QFileInfo(file).fileName();
        if (!QRegularExpression("^[A-Za-z0-9_.+-]+$").match(name).hasMatch()) continue;
        if (!QStandardPaths::findExecutable(name, path).isEmpty()) continue;   // Zirah has its own
        const QString target = dir + '/' + name;
        if (QFileInfo::exists(target)) {
            QFile old(target);
            if (!old.open(QIODevice::ReadOnly) || !QString::fromUtf8(old.read(4096)).contains("# zirah-box ")) continue;
        }
        QDir().mkpath(dir);
        QSaveFile f(target);
        if (!f.open(QIODevice::WriteOnly)) continue;
        f.write(QStringLiteral("#!/bin/sh\n# zirah-box %1\n# %2 from the %3 (installed by Zirah's Installer)\nexec zirah-box cmd --box %1 %2 \"$@\"\n")
                    .arg(k.box, name, k.title).toUtf8());
        if (!f.commit()) continue;
        QFile::setPermissions(target, QFile::permissions(target) | QFile::ExeOwner | QFile::ExeGroup | QFile::ExeOther);
        out << name;
    }
    return out;
}

void removeCommands(const Kind &k, const QJsonArray &commands)
{
    for (const auto &c : commands) {
        const QString path = QDir::homePath() + "/.local/bin/" + c.toString();
        QFile f(path);
        if (c.toString().contains('/') || !f.open(QIODevice::ReadOnly)) continue;
        const bool ours = QString::fromUtf8(f.read(4096)).contains("# zirah-box " + k.box + "\n");
        f.close();
        if (ours) QFile::remove(path);
    }
}

// ---- package sizes ------------------------------------------------------------------------
QHash<QString, qint64> installedSizes(const Kind &k)
{
    QHash<QString, qint64> out;
    const Ran r = k.pm == "apt" ? podman({"exec", k.box, "dpkg-query", "-W", "-f", "${db:Status-Abbrev}\t${Package}\t${Installed-Size}\n"})
                                : podman({"exec", k.box, "rpm", "-qa", "--qf", "ii \t%{NAME}\t%{SIZE}\n"});
    for (const QByteArray &l : r.out.split('\n')) {
        const QList<QByteArray> f = l.split('\t');
        if (f.size() < 3 || !f.at(0).startsWith("ii")) continue;
        out.insert(QString::fromUtf8(f.at(1)), f.at(2).toLongLong() * (k.pm == "apt" ? 1024 : 1));
    }
    return out;
}
QStringList repoFiles(const Kind &k)
{
    const Ran r = k.pm == "apt" ? podman({"exec", k.box, "sh", "-c", "ls /etc/apt/sources.list.d/ 2>/dev/null"})
                                : podman({"exec", k.box, "sh", "-c", "ls /etc/yum.repos.d/ 2>/dev/null"});
    return QString::fromUtf8(r.out).split('\n', Qt::SkipEmptyParts);
}
// The host of a repository file the package added ("code.example.com")
QString repoHost(const Kind &k, const QString &file)
{
    const QString dir = k.pm == "apt" ? "/etc/apt/sources.list.d/" : "/etc/yum.repos.d/";
    const Ran r = podman({"exec", k.box, "cat", dir + file});
    static const QRegularExpression url("(https?)://([A-Za-z0-9.-]+)");
    const auto m = url.match(QString::fromUtf8(r.out));
    return m.hasMatch() ? m.captured(2) : QString();
}

// Updates sizes of every recorded app (and drops apps whose package is gone)
void refreshSizes(const Kind &k, QJsonObject &rec)
{
    const QHash<QString, qint64> sizes = installedSizes(k);
    QJsonArray apps;
    for (const auto &v : rec.value("apps").toArray()) {
        QJsonObject a = v.toObject();
        if (a.value("kind").toString() == "appimage") {
            qint64 b = 0;
            const QString folder = boxHome(k) + '/' + a.value("folder").toString();
            QProcess du;
            du.start("du", {"-sb", folder});
            du.waitForFinished(20000);
            b = du.readAllStandardOutput().split('\t').value(0).toLongLong();
            if (!QFileInfo(folder).isDir()) continue;
            a.insert("bytes", double(b));
        } else {
            const QString pkg = a.value("package").toString();
            if (!sizes.contains(pkg)) continue;
            qint64 b = sizes.value(pkg);
            for (const auto &p : a.value("parts").toArray())
                b += sizes.value(p.toString());
            a.insert("bytes", double(b));
        }
        apps << a;
    }
    rec.insert("apps", apps);
}

// ---- installing a package ----------------------------------------------------------------
QString sha256Of(const QString &path)
{
    QFile f(path);
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!f.open(QIODevice::ReadOnly) || !h.addData(&f)) return {};
    return QString::fromLatin1(h.result().toHex());
}

// A private copy first: nobody can change it after it's checked
QString privateCopy(const QString &file, const QString &sha, QString *why, const QString &ext)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/zirah/apps-box";
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    // (a name of Zirah's own, ending as apt and dnf want: it goes into commands in the box)
    const QString copy = dir + '/' + QUuid::createUuid().toString(QUuid::WithoutBraces) + '.' + ext;
    if (!QFile::copy(file, copy)) { *why = tr("The package couldn’t be copied (is the disk full?)."); return {}; }
    if (!sha.isEmpty() && sha256Of(copy) != sha) {
        QFile::remove(copy);
        *why = tr("The package changed after you looked at it, so nothing was installed.");
        return {};
    }
    return copy;
}

int installPackage(const Kind &k, const QString &file, const QString &sha)
{
    QString why;
    const QString copy = privateCopy(file, sha, &why, k.pm == "apt" ? QStringLiteral("deb") : QStringLiteral("rpm"));
    if (copy.isEmpty()) return fail(why);
    struct Gone { QString f; ~Gone() { QFile::remove(f); } } gone{copy};
    QString package;
    bool made = false;
    if (!ensureBox(k, &made)) return 1;
    const QString inside = "/var/cache/zirah-install/" + QFileInfo(copy).fileName();
    inBox(k, "mkdir -p /var/cache/zirah-install && chmod 0700 /var/cache/zirah-install");
    if (podman({"cp", copy, k.box + ':' + inside}).code != 0) return fail(tr("The package couldn’t be put in the box."));
    // Its name, read inside the box (the package is from anyone: nothing of
    // it is parsed out here, unconfined)
    package = QString::fromUtf8((k.pm == "apt" ? inBox(k, "dpkg-deb -f " + inside + " Package")
                                               : inBox(k, "rpm -qp --qf '%{NAME}' " + inside)).out).trimmed();
    if (!QRegularExpression("^[A-Za-z0-9][A-Za-z0-9+._-]*$").match(package).hasMatch()) package.clear();
    if (package.isEmpty()) {
        inBox(k, "rm -f " + inside);
        return fail(tr("That isn’t a software package Zirah can install."));
    }
    // gpg first, for a package that writes its repository's key (kGpg), in a box
    // made before it had it: before what's there is counted, or gpg would be
    // one of the parts this package brought
    if (k.pm == "apt")
        inBox(k, kNoRecommends + "find /var/lib/apt/lists -maxdepth 1 -name '*Packages*' -mmin -360 | grep -q . || apt-get update -q >/dev/null 2>&1; " + kGpg);
    const QHash<QString, qint64> before = installedSizes(k);
    const QStringList reposBefore = repoFiles(k);

    int parts = 0;
    int code = 0;
    QByteArray err;
    QStringList leftOut;
    qint64 leftOutBytes = 0;
    stage("package", 0, tr("Looking at what %1 needs…").arg(package));
    if (k.pm == "apt") {
        // Fresh lists, unless they're from the last few hours
        inBox(k, kNoRecommends + "find /var/lib/apt/lists -maxdepth 1 -name '*Packages*' -mmin -360 | grep -q . || apt-get update -q >/dev/null 2>&1");
        leftOut = leftOutBy(k, inside, &leftOutBytes);
        const Ran sim = inBox(k, "apt-get -s --no-install-recommends install " + inside);
        for (const QByteArray &l : sim.out.split('\n'))
            if (l.startsWith("Inst ")) ++parts;
        parts = qMax(0, parts - 1);
        stage("package", 0.02, parts ? tr("%1 and %2 parts it needs").arg(package).arg(parts) : package, {{"parts", parts}, {"package", package}});
        double dl = 0, pm = 0;
        const bool downloads = parts > 0;
        QElapsedTimer lastSaid;
        lastSaid.start();
        code = runLines("podman",
                        {"exec", "--user", "root", k.box, "sh", "-c",
                         "export DEBIAN_FRONTEND=noninteractive; apt-get install -y -q --no-install-recommends -o APT::Status-Fd=3 " + inside +
                             " 3>&1 >/var/cache/zirah-install/apt.log 2>&1 || { r=$?; echo @@FAIL; tail -n 8 /var/cache/zirah-install/apt.log; exit $r; }"},
                        [&](const QByteArray &line) {
                            const QList<QByteArray> f = line.split(':');
                            if (line.startsWith("@@FAIL")) return;
                            if (f.size() >= 4 && (f.at(0) == "dlstatus" || f.at(0) == "pmstatus")) {
                                const double pct = f.at(2).toDouble() / 100.0;
                                const QString text = QString::fromUtf8(line).section(QLatin1Char(':'), 3);
                                if (f.at(0) == "dlstatus") dl = pct; else { pm = pct; dl = 1; }
                                const double overall = downloads ? 0.5 * dl + 0.5 * pm : pm;
                                if (lastSaid.elapsed() > 250) {
                                    lastSaid.restart();
                                    stage("package", 0.02 + 0.96 * overall, text, {{"parts", parts}});
                                }
                            } else if (!line.trimmed().isEmpty()) {
                                err += line + '\n';
                            }
                        });
    } else {
        stage("package", 0.02, package, {{"package", package}});
        int n = 0, total = 0;
        static const QRegularExpression step("^\\[\\s*(\\d+)/(\\d+)\\]");
        code = runLines("podman", {"exec", "--user", "root", k.box, "sh", "-c", "dnf -y install " + inside + " 2>&1"},
                        [&](const QByteArray &line) {
                            const QString l = QString::fromUtf8(line).trimmed();
                            const auto m = step.match(l);
                            if (m.hasMatch()) {
                                n = m.captured(1).toInt();
                                total = qMax(total, m.captured(2).toInt());
                                if (!parts && total) {
                                    parts = qMax(0, total - 1);
                                }
                                stage("package", 0.02 + 0.96 * (total ? double(n) / total : 0), l.section(']', 1).trimmed(), {{"parts", parts}});
                            }
                            err += line + '\n';
                        });
    }
    inBox(k, "rm -f " + inside + (k.pm == "apt" ? QStringLiteral("; apt-get clean") : QStringLiteral("; dnf clean packages >/dev/null 2>&1")));
    if (code != 0) {
        const QString said = lastWords(err, 4);
        return fail(tr("%1 couldn’t be installed in the box.").arg(package) + (said.isEmpty() ? QString() : '\n' + said));
    }

    // A key its set-up couldn't write (no gpg, the network was down for it): mended
    if (k.pm == "apt") inBox(k, kRepairKeys + "zirah_keys", 10 * 60 * 1000);
    stage("apps", 0.5, tr("Putting it in Apps…"));
    const QHash<QString, qint64> after = installedSizes(k);
    QJsonArray newParts;
    for (auto it = after.cbegin(); it != after.cend(); ++it)
        if (!before.contains(it.key()) && it.key() != package) newParts << it.key();
    QString repo;
    for (const QString &f : repoFiles(k))
        if (!reposBefore.contains(f)) { repo = repoHost(k, f); if (!repo.isEmpty()) break; }
    const QJsonArray apps = exportPackage(k, package, true);
    const QJsonArray commands = apps.isEmpty() ? addCommands(k, package) : QJsonArray();
    if (k.pm == "apt") sayLeftOut(k, apps.isEmpty() ? package : apps.first().toObject().value("name").toString(), package, leftOut, leftOutBytes);

    QJsonObject rec = loadRecord(k);
    QJsonArray list;
    QJsonObject old;
    for (const auto &v : rec.value("apps").toArray()) {
        if (v.toObject().value("package").toString() == package) old = v.toObject();
        else list << v;
    }
    QJsonObject app{{"package", package}, {"kind", k.pm == "apt" ? "deb" : "rpm"}, {"file", QFileInfo(file).fileName()},
                    {"installed", QDateTime::currentDateTime().toString(Qt::ISODate)}, {"apps", apps}};
    // An update of an app already here keeps the parts it brought the first time
    QJsonArray allParts = old.value("parts").toArray();
    for (const auto &p : newParts) if (!allParts.contains(p)) allParts << p;
    app.insert("parts", allParts);
    app.insert("commands", commands);
    if (apps.isEmpty()) app.insert("name", QFileInfo(file).completeBaseName().section('_', 0, 0));
    app.insert("repo", repo.isEmpty() ? old.value("repo").toString() : repo);
    if (!apps.isEmpty()) app.insert("name", apps.first().toObject().value("name"));
    if (!apps.isEmpty()) app.insert("icon", apps.first().toObject().value("icon"));
    const QString version = QString::fromUtf8(k.pm == "apt" ? podman({"exec", k.box, "dpkg-query", "-W", "-f", "${Version}", package}).out
                                                             : podman({"exec", k.box, "rpm", "-q", "--qf", "%{VERSION}", package}).out).trimmed();
    app.insert("version", version.section(':', -1).section('-', 0, 0));
    list << app;
    rec.insert("apps", list);
    refreshSizes(k, rec);
    saveRecord(k, rec);
    if (!made) tellDiary({QStringLiteral("noticed"), QStringLiteral("box:") + k.box});
    say({{"done", true}, {"package", package}, {"apps", apps}, {"commands", commands}, {"made", made}, {"parts", parts}, {"repo", repo}, {"box", k.box}});
    return 0;
}

// ---- single-file apps -------------------------------------------------------------------
// What they expect of a desktop, in the Debian apps box (once)
bool appImageBase(const Kind &k)
{
    const Ran have = inBox(k, "test -f /var/lib/zirah-appimage-base");
    if (have.code == 0) return true;
    stage("package", 0.05, tr("Adding what single-file apps expect…"));
    const Ran r = inBox(k, "export DEBIAN_FRONTEND=noninteractive; "
                           "find /var/lib/apt/lists -maxdepth 1 -name '*Packages*' -mmin -360 | grep -q . || apt-get update -q >/dev/null 2>&1; "
                           "apt-get install -y -q --no-install-recommends " + kAppImageBase.join(' ') + " >/var/cache/zirah-install/base.log 2>&1 "
                           "&& touch /var/lib/zirah-appimage-base && apt-get clean || { tail -n 4 /var/cache/zirah-install/base.log >&2; exit 1; }",
                        30 * 60 * 1000);
    if (r.code != 0) { say({{"error", tr("Couldn’t add what single-file apps need: %1").arg(lastWords(r.err, 2))}}); return false; }
    return true;
}

QString safeName(const QString &name)
{
    QString out;
    for (const QChar c : name) out += (c.isLetterOrNumber() || c == ' ' || c == '-' || c == '_' || c == '.') ? c : QChar('-');
    out = out.trimmed();
    while (out.startsWith('.')) out.remove(0, 1);
    return out.isEmpty() ? QStringLiteral("App") : out.left(80);
}

int keepAppImage(const QString &file, const QString &sha, const QString &nameIn)
{
    const Kind &k = debian();
    QString why;
    const QString copy = privateCopy(file, sha, &why, QStringLiteral("AppImage"));
    if (copy.isEmpty()) return fail(why);
    struct Gone { QString f; ~Gone() { QFile::remove(f); } } gone{copy};
    if (!ensureBox(k)) return 1;
    if (!appImageBase(k)) return 1;
    const QString name = safeName(nameIn.isEmpty() ? QFileInfo(file).completeBaseName() : nameIn);
    stage("package", 0.5, tr("Unpacking %1…").arg(name));
    // Into the box's own Applications folder (in its home), unpacked once
    // there so it starts quickly; it runs inside the box, as you
    const QString apps = boxHome(k) + "/Applications";
    QDir().mkpath(apps);
    const QString work = apps + "/.unpack-" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    QDir().mkpath(work);
    if (!QFile::copy(copy, work + "/app.AppImage")) return fail(tr("There isn’t enough space to copy it."));
    QFile::setPermissions(work + "/app.AppImage", QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    const QString homeIn = QDir::homePath();
    const QString workIn = homeIn + work.mid(boxHome(k).size());
    const Ran x = podman({"exec", "--user", QString::number(getuid()), "--workdir", workIn, k.box, "./app.AppImage", "--appimage-extract"},
                         10 * 60 * 1000);
    QFile::remove(work + "/app.AppImage");
    if (x.code != 0 || !QFileInfo(work + "/squashfs-root/AppRun").exists()) {
        QDir(work).removeRecursively();
        return fail(tr("%1 couldn’t be unpacked. It may be damaged.").arg(name));
    }
    const QString folder = apps + '/' + name;
    QDir(folder).removeRecursively();
    if (!QDir().rename(work + "/squashfs-root", folder)) {
        QDir(work).removeRecursively();
        return fail(tr("Couldn’t put %1 in Applications.").arg(name));
    }
    QDir(work).removeRecursively();
    stage("apps", 0.8, tr("Putting it in Apps…"));
    // Its own entry (in the unpacked folder's top), else one made here
    QHash<QString, QString> kv;
    for (const QFileInfo &fi : QDir(folder).entryInfoList({"*.desktop"}, QDir::Files)) {
        kv = readEntryFile(fi.filePath());
        if (!kv.value("Name").isEmpty()) break;
    }
    if (kv.value("Name").isEmpty()) kv.insert("Name", name);
    QString icon;
    const QString iconName = kv.value("Icon");
    for (const QString &cand : {folder + '/' + iconName + ".png", folder + '/' + iconName + ".svg", folder + "/.DirIcon"}) {
        const QFileInfo fi(cand);
        if (!iconName.isEmpty() && fi.exists() && fi.size() < 4 * 1024 * 1024) {
            QDir().mkpath(boxData(k) + "/icons");
            const QString ext = fi.canonicalFilePath().endsWith(".svg") ? ".svg" : ".png";
            const QString dest = boxData(k) + "/icons/" + safeName(name) + ext;
            QFile::remove(dest);
            if (QFile::copy(fi.canonicalFilePath(), dest)) { icon = dest; break; }
        }
    }
    QString args = kv.value("Exec").section(' ', 1);   // its field codes (%U…)
    QString exec = '"' + homeIn + "/Applications/" + name + "/AppRun\"" + (args.isEmpty() ? QString() : ' ' + args);
    // An Electron or Chromium AppImage: Wayland's and the input method's switches (chromiumflags.h)
    if (zirah::chromium::folderLooksChromium(folder, 4)) exec = zirah::chromium::withSwitches(exec, QStringLiteral("AppRun"));
    const QString key = "appimage-" + name.toLower().replace(' ', '-');
    const QString id = writeEntry(k, key, kv, exec, icon, QString(), "appimage");
    if (id.isEmpty()) return fail(tr("Couldn’t add it to Apps."));
    setPinned(id, true);
    QJsonObject rec = loadRecord(k);
    QJsonArray list;
    for (const auto &v : rec.value("apps").toArray())
        if (v.toObject().value("folder").toString() != "Applications/" + name) list << v;
    list << QJsonObject{{"kind", "appimage"}, {"name", kv.value("Name")}, {"folder", "Applications/" + name}, {"file", QFileInfo(file).fileName()},
                        {"installed", QDateTime::currentDateTime().toString(Qt::ISODate)}, {"icon", icon},
                        {"apps", QJsonArray{QJsonObject{{"id", id}, {"name", kv.value("Name")}, {"icon", icon}}}}};
    rec.insert("apps", list);
    refreshSizes(k, rec);
    saveRecord(k, rec);
    say({{"done", true}, {"apps", QJsonArray{QJsonObject{{"id", id}, {"name", kv.value("Name")}}}}, {"box", k.box}});
    return 0;
}

// ---- "Open it just this once" (src/once) --------------------------------------------------
// A fresh box in seconds needs a saved copy: the plain distribution with what
// apps expect of a desktop (and an X server for those that only draw with
// X11), and its package lists, so a package that needs nothing more goes in
// without the internet. Nothing is ever installed into it afterwards: each
// once-locker is a new container from it, thrown away when it closes.
const QStringList kOnceFedora{
    "gtk3", "nss", "alsa-lib", "mesa-libgbm", "mesa-libGL", "mesa-libEGL", "mesa-dri-drivers", "libxkbcommon", "fontconfig", "libX11-xcb",
    "libXScrnSaver", "libsecret", "libnotify", "libwayland-client", "libwayland-egl", "libwayland-cursor", "dbus-libs", "glib2", "libXtst",
    "libdrm", "cups-libs", "at-spi2-atk", "gdk-pixbuf2", "pulseaudio-libs", "librsvg2", "ca-certificates", "xorg-x11-server-Xwayland",
    "xcb-util-cursor", "procps-ng", "findutils", "which"};
constexpr int kOnceDays = 7;   // older copies are made again by the daily update (its Debian or Fedora has moved on)

QString onceImage(const Kind &k) { return "localhost/zirah-once/" + k.key + ":current"; }
QString onceRecord(const Kind &k) { return QDir::homePath() + "/.local/share/zirah/once/image-" + k.key + ".json"; }

bool makeOnceImage(const Kind &k)
{
    if (!pullImage(k)) return false;
    const QString name = "zirah-once-make-" + k.key;
    podman({"rm", "--force", "--ignore", name});
    stage("package", 0.02, tr("Adding what apps expect…"));
    const QString script = k.pm == "apt"
        ? QStringLiteral("set -e; export DEBIAN_FRONTEND=noninteractive\n"
                         "printf 'Dpkg::Options { \"--force-confdef\"; \"--force-confold\"; };\\nAPT::Get::Assume-Yes \"true\";\\n' > /etc/apt/apt.conf.d/50zirah\n"
                         "apt-get update -q >/dev/null\napt-get -y -q full-upgrade >/dev/null\n"
                         "apt-get install -y -q --no-install-recommends -o APT::Status-Fd=3 ") + (QStringList(kAppImageBase) << "xwayland" << "libxcb-cursor0" << "procps").join(' ')
              + " 3>&1 >/tmp/once.log 2>&1 || { tail -n 4 /tmp/once.log >&2; exit 1; }\napt-get clean; rm -f /tmp/once.log; mkdir -p /usr/local/libexec/zirah"
        : "set -e\ndnf -y -q --refresh upgrade >/dev/null\ndnf -y install --setopt=install_weak_deps=False " + kOnceFedora.join(' ')
              + " 2>&1\ndnf clean packages >/dev/null 2>&1; mkdir -p /usr/local/libexec/zirah";
    QElapsedTimer lastSaid;
    lastSaid.start();
    double dl = 0, pm = 0;
    QByteArray err;
    static const QRegularExpression step("^\\[\\s*(\\d+)/(\\d+)\\]");
    const int code = runLines("podman", {"run", "--name", name, "--pull", "never", k.image, "sh", "-c", script},
                              [&](const QByteArray &line) {
                                  const QList<QByteArray> f = line.split(':');
                                  if (f.size() >= 4 && f.at(0) == "dlstatus") dl = f.at(2).toDouble() / 100;
                                  else if (f.size() >= 4 && f.at(0) == "pmstatus") dl = 1, pm = f.at(2).toDouble() / 100;
                                  else if (const auto m = step.match(QString::fromUtf8(line).trimmed()); m.hasMatch() && m.captured(2).toInt() > 0)
                                      dl = 1, pm = m.captured(1).toDouble() / m.captured(2).toDouble();
                                  if (lastSaid.elapsed() < 300) return;
                                  lastSaid.restart();
                                  stage("package", 0.05 + 0.4 * dl + 0.45 * pm, tr("Adding what apps expect…"));
                              }, &err);
    bool ok = code == 0;
    if (ok) {
        stage("walls", 0.92, tr("Saving the box for next time…"));
        const QString old = QString::fromUtf8(podman({"image", "inspect", "--format", "{{.Id}}", onceImage(k)}).out).trimmed();
        ok = podman({"commit", "--quiet", "--change", "CMD [\"sleep\",\"infinity\"]", name, onceImage(k)}, 30 * 60 * 1000).code == 0;
        if (ok && !old.isEmpty()) podman({"rmi", old});   // (refused while a once-locker still runs from it; it goes next time)
    }
    podman({"rm", "--force", "--ignore", name});
    if (!ok) { say({{"error", tr("The box couldn’t be made: %1").arg(lastWords(err, 2))}}); return false; }
    QDir().mkpath(QFileInfo(onceRecord(k)).path());
    QSaveFile f(onceRecord(k));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject{{"made", QDateTime::currentDateTime().toString(Qt::ISODate)}, {"image", onceImage(k)}}).toJson());
        f.commit();
    }
    return true;
}

int onceImageFor(const Kind &k)
{
    // One at a time: a second file opened meanwhile waits for the same copy
    const QString lock = onceRecord(k) + ".lock";
    QDir().mkpath(QFileInfo(lock).path());
    const int fd = open(QFile::encodeName(lock).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0) {
        stage("image", -1, tr("Getting %1…").arg(k.os));
        flock(fd, LOCK_EX);
    }
    if (podman({"image", "exists", onceImage(k)}).code != 0 && !makeOnceImage(k)) return 1;
    say({{"done", true}, {"image", onceImage(k)}});
    return 0;
}

// ---- removing ---------------------------------------------------------------------------
int removeBoxIfEmpty(const Kind &k, QJsonObject &rec, bool *gone)
{
    *gone = false;
    if (!rec.value("apps").toArray().isEmpty()) return 0;
    // Apps someone added in Lockers keep it
    if (!QDir(appsDir()).entryList({"zirah-box-" + k.box + "-*.desktop"}, QDir::Files).isEmpty()) return 0;
    stage("remove", 0.9, tr("The box goes with its last app…"));
    const BoxState s = inspect(k);
    podman({"rm", "--force", "--time", "3", k.box});
    if (!s.imageId.isEmpty()) podman({"rmi", s.imageId});
    podman({"image", "prune", "--force"});
    QDir(boxData(k)).removeRecursively();
    *gone = true;
    return 0;
}

int removeApp(const QString &desktopIdIn)
{
    QString desktopId = desktopIdIn;
    if (desktopId.endsWith(".desktop")) desktopId.chop(8);
    if (desktopId.contains('/')) return fail(tr("That isn’t an app."));
    QHash<QString, QString> kv;
    // A package with no app entry: pkg:BOX:PACKAGE (Control Panel › Software)
    if (desktopId.startsWith("pkg:")) {
        kv.insert("X-Zirah-Box", desktopId.section(':', 1, 1));
        kv.insert("X-Zirah-Box-Package", desktopId.section(':', 2));
        desktopId.clear();
    } else {
        kv = readEntryFile(appsDir() + '/' + desktopId + ".desktop");
    }
    const QString box = kv.value("X-Zirah-Box");
    const Kind *kp = kindFor(box);
    if (!kp || box != kp->box) return fail(tr("That app isn’t in an apps box."));
    const Kind &k = *kp;
    QJsonObject rec = loadRecord(k);
    // Which recorded app it belongs to
    QJsonObject app;
    QJsonArray rest;
    for (const auto &v : rec.value("apps").toArray()) {
        bool mine = false;
        for (const auto &a : v.toObject().value("apps").toArray())
            if (a.toObject().value("id").toString() == desktopId) mine = true;
        if (!mine && !kv.value("X-Zirah-Box-Package").isEmpty() && v.toObject().value("package").toString() == kv.value("X-Zirah-Box-Package"))
            mine = true;
        if (mine) app = v.toObject();
        else rest << v;
    }
    QString package = app.value("package").toString();
    if (package.isEmpty()) package = kv.value("X-Zirah-Box-Package");
    const qint64 freed = qint64(app.value("bytes").toDouble());
    stage("remove", 0.1, tr("Taking it out of the box…"));
    QStringList ids;
    for (const auto &a : app.value("apps").toArray()) ids << a.toObject().value("id").toString();
    if (!desktopId.isEmpty() && !ids.contains(desktopId)) ids << desktopId;
    removeCommands(k, app.value("commands").toArray());
    if (kv.value("X-Zirah-Installed") == "appimage" || app.value("kind").toString() == "appimage") {
        const QString folder = app.value("folder").toString();
        if (folder.startsWith("Applications/") && !folder.contains("..")) QDir(boxHome(k) + '/' + folder).removeRecursively();
    } else {
        if (package.isEmpty() || !QRegularExpression("^[A-Za-z0-9][A-Za-z0-9+._-]*$").match(package).hasMatch())
            return fail(tr("Zirah doesn’t know which package that app came in."));
        if (!startBox(k)) return fail(tr("The %1 didn’t start.").arg(k.title));
        // Its package, and the parts only it needed
        const QString script = k.pm == "apt"
            ? "export DEBIAN_FRONTEND=noninteractive; apt-get purge -y -q " + package + " >/var/cache/zirah-install/rm.log 2>&1 && "
              "apt-get autoremove --purge -y -q >>/var/cache/zirah-install/rm.log 2>&1 && apt-get clean || { tail -n 4 /var/cache/zirah-install/rm.log >&2; exit 1; }"
            : "dnf -y remove " + package + " >/tmp/zirah-rm.log 2>&1 || { tail -n 4 /tmp/zirah-rm.log >&2; exit 1; }";
        const Ran r = inBox(k, "mkdir -p /var/cache/zirah-install; " + script, 15 * 60 * 1000);
        if (r.code != 0) return fail(tr("Couldn’t take %1 out of the box: %2").arg(package, lastWords(r.err, 2)));
        // A repository it added goes too (apt keeps it after a purge)
        if (k.pm == "apt" && !app.value("repo").toString().isEmpty())
            inBox(k, "grep -l " + shellQuote(app.value("repo").toString()) + " /etc/apt/sources.list.d/* 2>/dev/null | xargs -r rm -f");
    }
    stage("remove", 0.7, tr("Taking it out of Apps…"));
    // Every entry of that package in this box
    for (const QFileInfo &fi : QDir(appsDir()).entryInfoList({"zirah-box-" + k.box + "-*.desktop"}, QDir::Files)) {
        const QHash<QString, QString> e = readEntryFile(fi.filePath());
        if (ids.contains(fi.completeBaseName()) || (!package.isEmpty() && e.value("X-Zirah-Box-Package") == package)) {
            if (e.value("Icon").startsWith(boxData(k) + "/icons/")) QFile::remove(e.value("Icon"));
            setPinned(fi.completeBaseName(), false);
            QFile::remove(fi.filePath());
        }
    }
    rec.insert("apps", rest);
    bool gone = false;
    if (!rest.isEmpty()) {
        refreshSizes(k, rec);
        saveRecord(k, rec);
    } else {
        saveRecord(k, rec);
        removeBoxIfEmpty(k, rec, &gone);
    }
    say({{"done", true}, {"package", package}, {"freed", double(freed)}, {"boxGone", gone}, {"box", k.box}});
    return 0;
}

// ---- an app in a box the person made in Lockers --------------------------------------------
// Its entry is here, the app is in the box, and only the box's own package
// manager knows what it's made of (boxremove.h).
struct OwnApp
{
    QString id, box, app;   // app: its name in the box
    QString why;            // not one of those
};
OwnApp ownApp(const QString &desktopIdIn)
{
    OwnApp a;
    a.id = desktopIdIn.endsWith(QLatin1String(".desktop")) ? desktopIdIn.chopped(8) : desktopIdIn;
    const QHash<QString, QString> kv = a.id.contains(u'/') ? QHash<QString, QString>() : readEntryFile(appsDir() + '/' + a.id + ".desktop");
    a.box = kv.value("X-Zirah-Box");
    a.app = kv.value("X-Zirah-Box-App");
    if (!plainName(a.box) || !plainName(a.app)) a.why = tr("That app isn’t in a box.");
    return a;
}

// An app of the Installer's two boxes that it put in itself: its record knows it
bool installersOwn(const OwnApp &a)
{
    const Kind *k = kindFor(a.box);
    if (!k || k->box != a.box) return false;
    const QHash<QString, QString> kv = readEntryFile(appsDir() + '/' + a.id + ".desktop");
    if (!kv.value("X-Zirah-Box-Package").isEmpty() || kv.value("X-Zirah-Installed") == "appimage") return true;
    const QJsonObject rec = loadRecord(*k);
    for (const auto &v : rec.value("apps").toArray())
        for (const auto &e : v.toObject().value("apps").toArray())
            if (e.toObject().value("id").toString() == a.id) return true;
    return false;
}

BoxAppLook askBox(const OwnApp &a, const QStringList &what)
{
    const Ran r = podman(QStringList{"exec", "--user", "root", a.box, "sh", "-c", uninstallScript(), "uninstall"} + what, 30 * 60 * 1000);
    BoxAppLook l = readLook(QString::fromUtf8(r.out));
    if (l.state == QLatin1String("stuck") && l.why.isEmpty()) l.why = lastWords(r.err, 1);
    return l;
}

int lookAt(const QString &desktopId)
{
    const OwnApp a = ownApp(desktopId);
    if (!a.why.isEmpty()) return fail(a.why);
    QJsonObject o{{"box", a.box}, {"started", false}};
    const BoxState s = inspect(a.box);
    if (!s.exists) {
        o.insert("state", "nobox");
    } else {
        QString why;
        if (!startBox(a.box, &why)) {
            o.insert("state", "down");
            o.insert("why", why);
        } else {
            const QJsonObject l = askBox(a, {"look", a.app}).json();
            for (auto it = l.begin(); it != l.end(); ++it) o.insert(it.key(), it.value());
        }
        o.insert("started", !s.running && inspect(a.box).running);
    }
    say(o);
    return 0;
}

// Out of Applications, search and the dock
void forget(const QString &desktopId)
{
    const QString file = appsDir() + '/' + desktopId + ".desktop";
    const QHash<QString, QString> kv = readEntryFile(file);
    setPinned(desktopId, false);
    QFile::remove(file);
    const QString icon = kv.value("Icon"), box = kv.value("X-Zirah-Box");
    if (!icon.startsWith(QDir::homePath() + "/.local/share/zirah/boxes/" + box + "/icons/") || icon.contains("..")) return;
    for (const QFileInfo &fi : QDir(appsDir()).entryInfoList({"zirah-box-" + box + "-*.desktop"}, QDir::Files))
        if (readEntryFile(fi.filePath()).value("Icon") == icon) return;   // another app of the box has the same
    QFile::remove(icon);
}

// The shell says it in the person's language (uninstall.cpp): code is "down" (the box
// didn't start), "changed" (something else would go than was shown), "busy" (software is
// being installed or taken out in it) or "stuck"
int ownFail(const char *code, const QString &why)
{
    say({{"error", QStringLiteral("nothing was uninstalled (%1) %2").arg(QLatin1String(code), why).trimmed()}, {"code", code}, {"why", why}});
    return 1;
}

int removeOwn(const OwnApp &a, const QString &as, const QString &with)
{
    const BoxState s = inspect(a.box);
    BoxAppLook l;
    if (!s.exists) {
        l.state = QStringLiteral("gone");
    } else {
        stage("remove", 0.1, tr("Uninstalling it in the box…"));
        QString why;
        if (!startBox(a.box, &why)) return ownFail("down", why);
        // Only what the person saw: an app the box's package manager doesn't
        // have, or can't take out, just leaves Applications
        if (as == QLatin1String("hand") || as == QLatin1String("vital")) {
            l.state = as;
        } else if (as == QLatin1String("gone") || as == QLatin1String("nobox")) {
            // The card said there's nothing left to uninstall (the box was away while a
            // copy was put back, say): if it's there after all, nothing is done
            l = askBox(a, {"look", a.app});
            if (l.state != QLatin1String("gone")) return ownFail("changed", {});
        } else {
            l = askBox(a, {"remove", a.app, with});
        }
    }
    if (l.state == QLatin1String("changed") || ((l.state == QLatin1String("hand") || l.state == QLatin1String("vital")) && l.state != as))
        return ownFail("changed", l.why);
    if (l.state == QLatin1String("stuck")) return ownFail("stuck", l.why);
    if (l.state == QLatin1String("busy")) return ownFail("busy", {});
    stage("remove", 0.8, tr("Taking it out of Apps…"));
    forget(a.id);
    const bool uninstalled = l.state == QLatin1String("package");
    if (s.exists && (uninstalled || l.state == QLatin1String("gone"))) {
        // The other apps that went along. A single-file app the Installer
        // keeps in its box has no entry in there
        for (const QFileInfo &fi : QDir(appsDir()).entryInfoList({"zirah-box-" + a.box + "-*.desktop"}, QDir::Files)) {
            const QHash<QString, QString> e = readEntryFile(fi.filePath());
            if (e.value("X-Zirah-Box") != a.box || e.value("X-Zirah-Installed") == "appimage" || l.still.contains(e.value("X-Zirah-Box-App"))) continue;
            forget(fi.completeBaseName());
        }
        // …and its commands, for Zirah Terminal
        run("/usr/libexec/zirah/zirah-box-commands", {"index", a.box}, 60000);
    }
    say({{"done", true}, {"box", a.box}, {"package", l.package}, {"uninstalled", uninstalled}});
    return 0;
}

// A box that was off and started only for the Uninstall card goes off again
int rest(const QString &box)
{
    if (!plainName(box)) return fail(tr("That isn’t a box."));
    const int fd = open(QFile::encodeName(boxLockFile(box)).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) return 0;
    const BoxState s = inspect(box);
    // (no lock: something is opening from it right now)
    if (s.exists && s.running && flock(fd, LOCK_EX | LOCK_NB) == 0) {
        const BoxUse use = boxUse(s.id);
        if (use.running && !use.any()) podman({"stop", "--time", "10", box}, 60000);
    }
    close(fd);
    return 0;
}

// ---- updating ----------------------------------------------------------------------------
int update(const QString &only, bool anyway)
{
    const QString metered = meteredName();
    if (!metered.isEmpty() && !anyway) {
        say({{"done", true}, {"skipped", "metered"}, {"text", tr("%1 is metered, so the boxes update later.").arg(metered)}});
        return 0;
    }
    QJsonArray done;
    for (const Kind *k : {&debian(), &fedora()}) {
        if (!only.isEmpty() && kindFor(only) != k) continue;
        const BoxState s = inspect(*k);
        if (!s.exists) continue;
        stage("update", -1, tr("Updating the %1…").arg(k->title), {{"box", k->box}});
        // A way back to before it (src/diary; nothing when it was left out, or has just been made)
        if (!s.running || !boxUse(s.id).any()) tellDiary({QStringLiteral("way"), QStringLiteral("box:") + k->box, QStringLiteral("update")});
        if (zirah::putBackLeft(QStringLiteral("box_") + k->box)) continue;   // (between two days: not now, and nobody asked)
        if (!startBox(*k)) continue;
        int count = 0;
        Ran r;
        if (k->pm == "apt") {
            // (apt-get update goes on past a repository it can't use, and says so only
            // in its exit code: the rest is updated, and a key left empty is mended here,
            // then that repository's lists are fetched too)
            r = inBox(*k, kNoRecommends + kRepairKeys + "export DEBIAN_FRONTEND=noninteractive; mkdir -p /var/cache/zirah-install; apt-get update -q >/dev/null 2>&1; "
                          "[ -z \"$(zirah_keys)\" ] || apt-get update -q >/dev/null 2>&1; "
                          "apt-get -y -q full-upgrade >/var/cache/zirah-install/up.log 2>&1; r=$?; tail -n 40 /var/cache/zirah-install/up.log; "
                          "apt-get clean; exit $r", 60 * 60 * 1000);
            static const QRegularExpression n("(\\d+) upgraded");
            const auto m = n.match(QString::fromUtf8(r.out));
            if (m.hasMatch()) count = m.captured(1).toInt();
        } else {
            r = inBox(*k, "dnf -y upgrade --refresh >/tmp/zirah-up.log 2>&1; r=$?; tail -n 40 /tmp/zirah-up.log; dnf clean packages >/dev/null 2>&1; exit $r",
                      60 * 60 * 1000);
            static const QRegularExpression n("Upgrading\\s+(\\d+)\\s+package");
            const auto m = n.match(QString::fromUtf8(r.out));
            if (m.hasMatch()) count = m.captured(1).toInt();
        }
        QJsonObject rec = loadRecord(*k);
        // Entries again: an update may rename an app or change its icon
        for (const auto &v : rec.value("apps").toArray()) {
            const QString pkg = v.toObject().value("package").toString();
            if (!pkg.isEmpty()) exportPackage(*k, pkg, false);
        }
        if (count > 0) tellDiary({QStringLiteral("noticed"), QStringLiteral("box:") + k->box});
        refreshSizes(*k, rec);
        rec.insert("lastUpdate", QDateTime::currentDateTime().toString(Qt::ISODate));
        rec.insert("lastCount", count);
        rec.insert("lastOk", r.code == 0);
        saveRecord(*k, rec);
        // It was off before: off again, unless an app was opened from it meanwhile
        if (!s.running && !boxUse(s.id).any()) podman({"stop", "--time", "3", k->box});
        done << QJsonObject{{"box", k->box}, {"count", count}, {"ok", r.code == 0}};
    }
    // The saved copies once-lockers start from, made again now and then
    for (const Kind *k : {&debian(), &fedora()}) {
        QFile f(onceRecord(*k));
        if (!only.isEmpty() || !f.open(QIODevice::ReadOnly)) continue;
        const QDateTime made = QDateTime::fromString(QJsonDocument::fromJson(f.read(4096)).object().value("made").toString(), Qt::ISODate);
        if (made.isValid() && made.daysTo(QDateTime::currentDateTime()) < kOnceDays) continue;
        const int fd = open(QFile::encodeName(onceRecord(*k) + ".lock").constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) == 0) {
            podman({"pull", "--quiet", "--policy", "newer", k->image}, 60 * 60 * 1000);
            makeOnceImage(*k);
        }
        if (fd >= 0) close(fd);
    }
    say({{"done", true}, {"boxes", done}});
    return 0;
}

// ---- listing -------------------------------------------------------------------------------
int list()
{
    if (const QString sample = qEnvironmentVariable("ZIRAH_APPS_BOX_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) std::fputs(f.readAll().constData(), stdout);
        return 0;
    }
    QJsonArray boxes;
    for (const Kind *k : {&debian(), &fedora()}) {
        const BoxState s = inspect(*k);
        const QJsonObject rec = loadRecord(*k);
        if (!s.exists && rec.isEmpty()) continue;
        qint64 total = 0;
        if (s.exists) {
            const Ran c = podman({"container", "inspect", "--size", "--format", "{{.SizeRw}} {{.SizeRootFs}}", k->box}, 60000);
            const QStringList f = QString::fromUtf8(c.out).trimmed().split(' ');
            total = f.value(1).toLongLong();
            if (total <= 0) total = f.value(0).toLongLong();
        }
        QJsonArray apps;
        qint64 appBytes = 0;
        for (const auto &v : rec.value("apps").toArray()) {
            QJsonObject a = v.toObject();
            appBytes += qint64(a.value("bytes").toDouble());
            apps << a;
        }
        // Apps someone exported from this box in Lockers
        for (const QFileInfo &fi : QDir(appsDir()).entryInfoList({"zirah-box-" + k->box + "-*.desktop"}, QDir::Files)) {
            bool known = false;
            for (const auto &a : std::as_const(apps))
                for (const auto &e : a.toObject().value("apps").toArray())
                    if (e.toObject().value("id").toString() == fi.completeBaseName()) known = true;
            if (known) continue;
            const QHash<QString, QString> e = readEntryFile(fi.filePath());
            apps << QJsonObject{{"kind", "lockers"}, {"name", e.value("Name")}, {"icon", e.value("Icon")},
                                {"apps", QJsonArray{QJsonObject{{"id", fi.completeBaseName()}, {"name", e.value("Name")}}}}};
        }
        QJsonArray folders;
        for (const QString &f : visibleFolders()) folders << QFileInfo(f).fileName();
        boxes << QJsonObject{{"system", k->key}, {"name", k->box}, {"title", k->title}, {"os", k->os}, {"letter", k->letter}, {"hue", k->hue},
                             {"exists", s.exists}, {"running", s.running}, {"made", rec.value("made").toString(s.made)},
                             {"bytes", double(total)}, {"baseBytes", double(qMax<qint64>(0, total - appBytes))},
                             {"lastUpdate", rec.value("lastUpdate")}, {"lastCount", rec.value("lastCount")},
                             {"mic", s.exists ? s.uses.contains("mic") : rec.value("mic").toBool(true)},
                             {"home", boxHome(*k)}, {"folders", folders}, {"apps", apps}};
    }
    std::fputs(QJsonDocument(QJsonObject{{"boxes", boxes}}).toJson(QJsonDocument::Compact).constData(), stdout);
    std::fputc('\n', stdout);
    return 0;
}

int sizeOf(const Kind &k)
{
    const BoxState s = inspect(k);
    QJsonObject out{{"system", k.key}, {"title", k.title}, {"os", k.os}, {"here", s.exists}, {"metered", meteredName()}};
    if (s.exists) {
        const QJsonObject rec = loadRecord(k);
        out.insert("apps", rec.value("apps").toArray().size());
        out.insert("made", rec.value("made").toString(s.made));
        say(out);
        return 0;
    }
    if (podman({"image", "exists", k.image}).code == 0) {
        out.insert("size", 0);
        out.insert("fits", true);
        say(out);
        return 0;
    }
    Registry reg;
    QEventLoop loop;
    QVariantMap facts;
    reg.check(k.image, [&](QVariantMap m) { facts = m; loop.quit(); });
    QTimer::singleShot(30000, &loop, &QEventLoop::quit);
    loop.exec();
    out.insert("size", facts.value("size").toDouble());
    out.insert("fits", facts.value("fits", true).toBool());
    if (!facts.value("ok", false).toBool()) out.insert("problem", facts.value("error").toString());
    say(out);
    return 0;
}

// Mic and camera: the box made again from a snapshot of itself
int walls(const Kind &k, bool mic)
{
    QJsonObject rec = loadRecord(k);
    rec.insert("mic", mic);
    const BoxState s = inspect(k);
    if (!s.exists) { saveRecord(k, rec); say({{"done", true}, {"mic", mic}}); return 0; }
    if (s.uses.contains("mic") == mic) { saveRecord(k, rec); say({{"done", true}, {"mic", mic}}); return 0; }
    if (!putBackDone(k.box)) return fail(tr("The %1 didn’t start.").arg(k.title));   // (made again from the older day, today's would be lost)
    stage("walls", 0.1, tr("Stopping the box…"));
    podman({"stop", "--time", "5", k.box});
    stage("walls", 0.3, tr("Keeping what's installed…"));
    const QString snap = "localhost/zirah-apps-box/" + k.box + ":current";
    const QString oldSnap = QString::fromUtf8(podman({"image", "inspect", "--format", "{{.Id}}", snap}).out).trimmed();
    const Ran c = podman({"commit", "--quiet", k.box, snap}, 30 * 60 * 1000);
    if (c.code != 0) { startBox(k); return fail(tr("Couldn’t change the box: %1").arg(lastWords(c.err, 1))); }
    stage("walls", 0.7, tr("Making the box again…"));
    podman({"rm", "--force", k.box});
    const Ran m = podman(createArgs(k, snap, mic));
    if (m.code != 0) return fail(tr("Couldn’t make the box again: %1").arg(lastWords(m.err, 1)));
    if (!oldSnap.isEmpty()) podman({"rmi", oldSnap});
    startBox(k);
    inBox(k, QStringLiteral("mkdir -p /run/user/%1 && chown %1 /run/user/%1 && chmod 0700 /run/user/%1").arg(getuid()));
    if (!s.running) podman({"stop", "--time", "3", k.box});
    saveRecord(k, rec);
    say({{"done", true}, {"mic", mic}});
    return 0;
}

int usage()
{
    std::fputs("usage: zirah-apps-box size SYSTEM | install FILE [--sha256 SUM] [--name NAME] | once-image SYSTEM\n"
               "       zirah-apps-box remove DESKTOP-ID [--as STATE --with NAMES] | look DESKTOP-ID | rest BOX\n"
               "       zirah-apps-box update [SYSTEM] [--anyway] | list | walls SYSTEM --mic on|off\n",
               stderr);
    return 2;
}

int commands(QStringList args)
{
    auto option = [&](const QString &name) {
        const int i = args.indexOf(name);
        if (i < 0 || i + 1 >= args.size()) return QString();
        const QString v = args.at(i + 1);
        args.remove(i, 2);
        return v;
    };
    auto flag = [&](const QString &name) { return args.removeAll(name) > 0; };
    if (args.isEmpty()) return usage();
    const QString cmd = args.takeFirst();
    if (cmd == "list") return list();
    if (cmd == "size" && args.size() == 1 && kindFor(args.first())) return sizeOf(*kindFor(args.first()));
    if (cmd == "update") {
        const bool anyway = flag("--anyway");
        return update(args.value(0), anyway);
    }
    if (cmd == "look" && args.size() == 1) return lookAt(args.first());
    if (cmd == "rest" && args.size() == 1) return rest(args.first());
    if (cmd == "remove") {
        const QString as = option("--as"), with = option("--with");
        if (args.size() != 1) return usage();
        const OwnApp a = ownApp(args.first());
        return a.why.isEmpty() && !installersOwn(a) ? removeOwn(a, as, with) : removeApp(args.first());
    }
    if (cmd == "walls") {
        const QString mic = option("--mic");
        if (args.size() != 1 || !kindFor(args.first()) || (mic != "on" && mic != "off")) return usage();
        return walls(*kindFor(args.first()), mic == "on");
    }
    if (cmd == "once-image" && args.size() == 1 && kindFor(args.first())) return onceImageFor(*kindFor(args.first()));
    if (cmd == "install") {
        const QString sha = option("--sha256");
        const QString name = option("--name");
        if (args.size() != 1) return usage();
        const QString file = QFileInfo(args.first()).absoluteFilePath();
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly)) return fail(tr("The package can’t be read."));
        const QByteArray head = f.read(16);
        f.close();
        const bool deb = head.startsWith("!<arch>\n");
        const bool rpm = head.startsWith("\xed\xab\xee\xdb");
        const bool appimage = head.startsWith("\x7f" "ELF") && head.mid(8, 3) == QByteArray("AI\x02", 3);
        if (!deb && !rpm && !appimage) return fail(tr("That isn’t a software package Zirah can install."));
        const Kind &k = rpm ? fedora() : debian();
        if (!authorized(k.title)) return 1;
        if (appimage) return keepAppImage(file, sha, name);
        return installPackage(k, file, sha);
    }
    return usage();
}

}   // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName("zirah-apps-box");
    const QStringList args = app.arguments().mid(1);
    const int code = commands(args);
    // Which box apps open which kinds of link may have changed: "Apps in your
    // Linux boxes" says so to the browsers (zirah-box-doors, doorsrules.h)
    if (QStringList{"install", "update", "remove"}.contains(args.value(0))) routerChanged();
    return code;
}
