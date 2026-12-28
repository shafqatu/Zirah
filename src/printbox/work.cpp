// The printer box's work (see work.h).
//
// The box is a rootless Podman container of the system account
// zirah-printbox, made from the plain debian:13 image. Its walls on the
// network are the firewall's: every socket of that account (the box's pasta
// above all, which carries everything the box sends) may reach only the
// printers in the table zirah_printbox's sets peers4/peers6, never the
// internet, this computer's own services or anything else. The table is
// written here (wall.nft, with the account's number) and loaded with Zirah's
// own rules every time they load (mkosi.extra/etc/nftables.conf includes it),
// so it can't go missing while the box runs. So the box itself never fetches
// anything: Debian's packages for it are fetched by a throwaway container
// from the same image (printbox-fetch), started from here, whose sockets the
// firewall lets out only while this job runs (the job's own cgroup in the
// set fetch). It shares only the package lists and the downloaded packages
// with the box and reads a copy of the box's dpkg status, so apt there
// downloads exactly what the box needs; the box then installs them with
// apt-get --no-download.
//
// Stages: check, image, box, lists, fetch, install, driver, models, printers,
// device, queue, update, remove. Error codes:
//   notdriver  the file isn't a printer or scanner driver
//   damaged    it couldn't be read
//   kernel     it has a driver for the system's core (no box can take that)
//   chip       it's made for another chip (detail: intel | arm | arm32 | other)
//   space      not enough room on the disk
//   download   Debian's packages couldn't be fetched (detail: apt's words)
//   box        the box couldn't be made or started (detail: Podman's words)
//   driver     the maker's package didn't install in the box (detail: apt's words)
//   printer    the printer couldn't be added (detail)
//   address    a network printer's address isn't on the local network
//   metered    the update waits: this network is metered (detail: its name)
//   nobox      there's no printer box
#include "work.h"
#include "common.h"
#include "debcheck.h"
#include "fits.h"
#include "paths.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QProcess>
#include <QThread>
#include <QUrl>
#include <QUrlQuery>

#include <cstdio>
#include <grp.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace printbox
{
namespace
{
const QString kHomeDir = QString::fromLatin1(kHome);
const QString kLists = kHomeDir + QStringLiteral("/apt/lists");
const QString kArchives = kHomeDir + QStringLiteral("/apt/archives");
const QString kAptState = kHomeDir + QStringLiteral("/apt/state");
const QString kIncoming = kHomeDir + QStringLiteral("/incoming");
const QString kBoxFiles = QStringLiteral("/usr/share/zirah/printbox/box");
const QString kInBoxFiles = QStringLiteral("/usr/local/share/zirah-printbox");
const QString kUdevRules = QStringLiteral("/etc/udev/rules.d/70-zirah-printbox.rules");
const QString kSaneNet = QStringLiteral("/etc/sane.d/net.conf");
// Two lines: SANE's net.conf takes no comment after a host (it read "127.0.0.1  # …" as one
// host name and never asked the door: QEMU 28 Dec 2026)
const QString kSaneNote = QStringLiteral("# the printer box (src/printbox): its scanners, through the scanner door");
const QString kSaneLine = QStringLiteral("127.0.0.1");
// What the box's own CUPS and saned need (Debian 13, no recommends: measured 28 Dec 2026,
// 64.5 MB on arm64 and 67.3 MB on x86-64, 93.1 and 98.7 MB with scanning, with cups-daemon;
// cups adds about 1 MB: cups-core-drivers, cups-ppdc, cups-server-common, libusb)
// (cups, not only cups-daemon: in Debian 13 the backends (socket, lpd, ipp, usb) and
// cups-driverd, which lists the drivers' printers, are in cups; QEMU 28 Dec 2026)
const QStringList kCups{"cups", "cups-filters", "cups-client"};
const QStringList kSane{"sane-utils"};
// Descriptions every box has (CUPS's and cups-filters' own): not a maker's
const QStringList kBaseModels{"drv:///sample.drv/", "drv:///cupsfilters.drv/", "everywhere", "driverless", "raw", "lsb/usr/cupsfilters/",
                              "drv:///cupsfilters.drv", "drv:///sample.drv"};

void say(const QJsonObject &o)
{
    const QByteArray line = QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
    fwrite(line.constData(), 1, size_t(line.size()), stdout);
    fflush(stdout);
}
void stage(const char *key, double progress, QJsonObject extra = {})
{
    extra.insert(QStringLiteral("stage"), QLatin1String(key));
    extra.insert(QStringLiteral("progress"), progress);
    say(extra);
}
int fail(const char *code, const QString &detail = {})
{
    say({{"error", QLatin1String(code)}, {"detail", detail.left(600)}});
    return 1;
}
QString now() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODate); }

QString shellQuote(const QString &s)
{
    QString q = s;
    q.replace(u'\'', QLatin1String("'\\''"));
    return u'\'' + q + u'\'';
}

bool writeWall(const QJsonArray &printers);
bool letFetcherOut(bool on);

Ran systemctl(const QStringList &args, int timeoutMs = 120000) { return run(QStringLiteral("/usr/bin/systemctl"), args, timeoutMs); }

// ---- the box ---------------------------------------------------------------------------------------
bool boxExists()
{
    const Ran r = podman({"container", "inspect", "--format", "{{index .Config.Labels \"org.zirah.printbox\"}}", QString::fromLatin1(kBox)});
    return r.code == 0 && r.out.trimmed() == "1";
}
bool boxRunning()
{
    const Ran r = podman({"container", "inspect", "--format", "{{.State.Running}}", QString::fromLatin1(kBox)});
    return r.code == 0 && r.out.trimmed() == "true";
}
// As the box's root, inside it
Ran inBox(const QString &script, int timeoutMs = 600000, const std::function<void(const QByteArray &)> &onLine = {})
{
    return podman({"exec", "--env", "DEBIAN_FRONTEND=noninteractive", "--env", "LANG=C.UTF-8", QString::fromLatin1(kBox), "/bin/sh", "-c", script},
                  timeoutMs, onLine);
}

// Started only as its unit (so its cgroup is the one the firewall walls in), and
// ready once its first process has set it up
// (the run script writes its first process's start time there: a marker left from an earlier
// start isn't taken for this one's)
const QString kReadyNow = QStringLiteral("test \"$(cat /run/zirah-printbox.ready 2>/dev/null)\" = \"$(cut -d' ' -f22 /proc/1/stat)\"");

bool startBox(QString *why)
{
    if (boxRunning() && inBox(kReadyNow, 20000).code == 0) return true;
    const Ran s = systemctl({"start", "zirah-printbox.service"});
    if (s.code != 0) {
        *why = lastWords(s.err);
        return false;
    }
    for (int i = 0; i < 120; ++i) {
        if (boxRunning() && inBox(kReadyNow, 20000).code == 0) return true;
        QThread::msleep(500);
    }
    *why = QStringLiteral("the box didn't start: ") + lastWords(run(QStringLiteral("/usr/bin/journalctl"), {"-u", "zirah-printbox.service", "-n", "5", "--no-pager", "-o", "cat"}).out, 3);
    return false;
}

bool enoughRoom(qint64 bytes)
{
    struct statvfs st {};
    if (statvfs(kHome, &st) != 0) return true;
    return qint64(st.f_bavail) * qint64(st.f_frsize) > bytes;
}

// The account's range of user IDs for the box (rootless Podman), far above the people's
// (useradd gives them 100000 and up): once, the first time
void subids()
{
    for (const char *file : {"/etc/subuid", "/etc/subgid"}) {
        QFile f(QString::fromLatin1(file));
        if (f.open(QIODevice::ReadOnly) && f.readAll().contains(QByteArray(kAccount) + ':')) continue;
        qint64 start = 1879048192;   // 0x70000000
        if (f.isOpen()) {
            f.seek(0);
            for (const QByteArray &l : f.readAll().split('\n')) {
                const QList<QByteArray> c = l.split(':');
                if (c.size() < 3) continue;
                const qint64 from = c.at(1).toLongLong(), count = c.at(2).toLongLong();
                if (from + count > start && from < start + 65536) start = from + count;
            }
        }
        const QString range = QStringLiteral("%1-%2").arg(start).arg(start + 65535);
        run(QStringLiteral("/usr/sbin/usermod"), {QString::fromLatin1(file).endsWith(QLatin1String("subuid")) ? "--add-subuids" : "--add-subgids", range,
                                                  QString::fromLatin1(kAccount)}, 30000);
    }
}

// The account's folders, made by root here (its home is made by systemd-sysusers/tmpfiles)
void folders()
{
    subids();
    const Account a = account();
    for (const QString &d : {kHomeDir, kHomeDir + QStringLiteral("/apt"), kLists, kArchives, kAptState, kIncoming}) {
        QDir().mkpath(d);
        if (a.ok && chown(QFile::encodeName(d).constData(), a.uid, a.gid) != 0) { /* reported when used */ }
    }
    QFile::setPermissions(kHomeDir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    walls();
}

// apt's progress (APT::Status-Fd): "dlstatus:N:PERCENT:words", "pmstatus:PKG:PERCENT:words"
std::function<void(const QByteArray &)> aptProgress(const char *key)
{
    return [key](const QByteArray &line) {
        const QList<QByteArray> parts = line.split(':');
        if (parts.size() < 3 || (parts.at(0) != "dlstatus" && parts.at(0) != "pmstatus")) return;
        bool ok = false;
        const double pct = parts.at(2).toDouble(&ok);
        if (ok) stage(key, qBound(0.0, pct / 100.0, 1.0));
    };
}

bool ensureImage()
{
    if (podman({"image", "exists", QString::fromLatin1(kImage)}).code == 0) return true;
    stage("image", -1, {{"total", 49900000.0}});
    // The account is walled off like the fetcher: out only while this job pulls (a stand-in image
    // made inside the test machine hid this; the first real pull was refused)
    if (!letFetcherOut(true)) {
        fail("download", QStringLiteral("the firewall didn't let the download out"));
        return false;
    }
    const Ran r = podman({"pull", "--quiet", QString::fromLatin1(kImage)}, 30 * 60 * 1000);
    letFetcherOut(false);
    if (r.code != 0) {
        fail("download", lastWords(r.err));
        return false;
    }
    stage("image", 1);
    return true;
}

bool makeBox()
{
    stage("box", 0.1);
    const QStringList args{
        "create", "--name", QString::fromLatin1(kBox), "--hostname", QString::fromLatin1(kBox),
        "--label", "org.zirah.printbox=1", "--init",
        // its unit is Type=notify: conmon says when it's up. All of it stays in the unit's own
        // cgroup (its memory limits; the scanner door finds it there), none made under it
        "--sdnotify=conmon", "--cgroups=disabled",
        // its network: through pasta, and the firewall lets that reach only its printers
        "--network", "pasta:--no-map-gw",
        "--security-opt", "no-new-privileges",
        "--volume", QString::fromLatin1(kDoorDir) + QStringLiteral(":/run/zirah-door"),
        "--volume", kLists + QStringLiteral(":/var/lib/apt/lists"),
        "--volume", kArchives + QStringLiteral(":/var/cache/apt/archives"),
        "--volume", kIncoming + QStringLiteral(":/zirah-incoming:ro"),
        "--volume", kBoxFiles + u':' + kInBoxFiles + QStringLiteral(":ro"),
        "--env", "LANG=C.UTF-8",
        QString::fromLatin1(kImage), kInBoxFiles + QStringLiteral("/run")};
    const Ran c = podman(args);
    if (c.code != 0) {
        fail("box", lastWords(c.err));
        return false;
    }
    stage("box", 0.5);
    return true;
}

// The box's dpkg status, for the fetcher to see what the box has
bool copyState()
{
    const QString script = QStringLiteral("set -e; podman exec %1 cat /var/lib/dpkg/status > %2/status.new && mv %2/status.new %2/status;"
                                          " if podman exec %1 test -s /var/lib/dpkg/arch; then podman exec %1 cat /var/lib/dpkg/arch > %2/arch;"
                                          " else rm -f %2/arch; fi")
                               .arg(QString::fromLatin1(kBox), kAptState);
    const Ran r = run(QStringLiteral("/bin/sh"), {"-c", script}, 120000, true);
    if (r.code != 0) fail("box", QStringLiteral("its package list couldn't be read: ") + lastWords(r.err));
    return r.code == 0;
}

// The throwaway fetcher: fresh lists, then apt-get --download-only WHAT (a list of packages or
// files in incoming as /zirah-incoming/NAME, or "dist-upgrade")
bool fetch(const QStringList &what, bool upgrade)
{
    if (!copyState()) return false;
    QString want;
    for (const QString &w : what) want += u' ' + shellQuote(w);
    const QString script = QStringLiteral(
        "set -e\n"
        "cp /zirah-state/status /var/lib/dpkg/status\n"
        "if [ -f /zirah-state/arch ]; then cp /zirah-state/arch /var/lib/dpkg/arch; fi\n"
        "cp %1/apt.conf /etc/apt/apt.conf.d/50zirah-printbox\n"
        "exec 3>&1 1>&2\n"
        // --error-on=any: a list that didn't come is a failure (apt-get update otherwise ends well
        // with nothing fetched, and a box that never reached Debian looked up to date: QEMU 28 Dec 2026)
        "apt-get -q -o APT::Status-Fd=3 --error-on=any update\n"
        "echo 'zirah-stage:fetch' >&3\n"
        "apt-get -q -y -o APT::Status-Fd=3 --download-only %2\n")
                               .arg(kInBoxFiles, upgrade ? QStringLiteral("dist-upgrade") : QStringLiteral("install") + want);
    stage("lists", 0);
    bool fetching = false;
    if (!letFetcherOut(true)) {
        fail("download", QStringLiteral("the firewall didn't let the fetcher out"));
        return false;
    }
    const Ran r = podman({"run", "--rm", "--replace", "--name", "printbox-fetch", "--network", "pasta:--no-map-gw",
                          "--security-opt", "no-new-privileges",
                          "--volume", kLists + QStringLiteral(":/var/lib/apt/lists"),
                          "--volume", kArchives + QStringLiteral(":/var/cache/apt/archives"),
                          "--volume", kAptState + QStringLiteral(":/zirah-state:ro"),
                          "--volume", kIncoming + QStringLiteral(":/zirah-incoming:ro"),
                          "--volume", kBoxFiles + u':' + kInBoxFiles + QStringLiteral(":ro"),
                          QString::fromLatin1(kImage), "/bin/sh", "-c", script},
                         60 * 60 * 1000, [&](const QByteArray &line) {
                             if (line == "zirah-stage:fetch") { fetching = true; stage("fetch", 0); return; }
                             aptProgress(fetching ? "fetch" : "lists")(line);
                         });
    letFetcherOut(false);
    if (r.code != 0) {
        fail("download", lastWords(r.err, 3));
        return false;
    }
    stage("fetch", 1);
    return true;
}

// What the fetcher brought, into the box
// (clean: the downloads go once they're in; not before the last install of a job)
bool installInBox(const QStringList &what, bool upgrade, const char *key, const char *errorCode, bool clean = true)
{
    QString want;
    for (const QString &w : what) want += u' ' + shellQuote(w);
    const QString script = QStringLiteral("exec 3>&1 1>&2; apt-get -q -y -o APT::Status-Fd=3 --no-download %1%2")
                               .arg(upgrade ? QStringLiteral("dist-upgrade") : QStringLiteral("install") + want,
                                    clean ? QStringLiteral(" && apt-get clean") : QString());
    stage(key, 0);
    const Ran r = inBox(script, 60 * 60 * 1000, aptProgress(key));
    if (r.code != 0) {
        fail(errorCode, lastWords(r.err, 3));
        return false;
    }
    stage(key, 1);
    return true;
}

// The box's own CUPS starts again (it reads new drivers' file types and backends when it starts)
void restartBoxCups()
{
    // CUPS stops and its start script starts it again; the script is also woken (USR1), for a box
    // whose CUPS or saned came only now (the first driver, or the first scanner driver)
    inBox(QStringLiteral("[ -s /run/zirah-printbox-cupsd.pid ] && kill \"$(cat /run/zirah-printbox-cupsd.pid)\" 2>/dev/null;"
                         " [ -s /run/zirah-printbox-run.pid ] && kill -USR1 \"$(cat /run/zirah-printbox-run.pid)\" 2>/dev/null;"
                         " for i in $(seq 1 20); do sleep 0.5; [ -S /run/cups/cups.sock ] && lpstat -r >/dev/null 2>&1 && break; done; true"),
          30000);
}

// ---- the box's printer descriptions, as keys --------------------------------------------------------
struct Model
{
    QString name, makeModel, deviceId;
};
QList<Model> boxModels()
{
    QList<Model> out;
    const Ran r = inBox(QStringLiteral("lpinfo -l -m"), 120000);
    Model m;
    for (const QByteArray &raw : r.out.split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        const qsizetype eq = line.indexOf(u'=');
        if (eq < 0) continue;
        const QString k = line.left(eq).trimmed(), v = line.mid(eq + 1).trimmed();
        if (k.startsWith(QLatin1String("Model:")) && k.endsWith(QLatin1String("name"))) {
            if (!m.name.isEmpty()) out << m;
            m = Model{v, {}, {}};
        } else if (k == QLatin1String("make-and-model")) {
            m.makeModel = v;
        } else if (k == QLatin1String("device-id")) {
            m.deviceId = v;
        }
    }
    if (!m.name.isEmpty()) out << m;
    return out;
}

QHash<QString, QString> idFields(const QString &deviceId)
{
    QHash<QString, QString> out;
    for (const QString &part : deviceId.split(u';')) {
        const qsizetype colon = part.indexOf(u':');
        if (colon > 0) out.insert(part.left(colon).trimmed().toUpper(), part.mid(colon + 1).trimmed());
    }
    return out;
}

// The keys a description answers to: its device ID's maker and model, and its name
// without the driver's words ("Canon LBP2900 CAPT" → canon|lbp2900)
QStringList keysOf(const Model &m)
{
    QStringList keys;
    const QHash<QString, QString> f = idFields(m.deviceId);
    keys << keyOf(f.value(QStringLiteral("MFG"), f.value(QStringLiteral("MANUFACTURER"))), f.value(QStringLiteral("MDL"), f.value(QStringLiteral("MODEL"))));
    QString name = m.makeModel.section(u',', 0, 0).trimmed();
    keys << keyOfName(name);
    static const QRegularExpression driverWords(QStringLiteral("\\s+(CAPT|UFR ?II( LT)?|LIPS\\w*|PCL ?\\w*|PS|Postscript|KPDL|BR-Script\\w*|ESC/P\\S*|"
                                                               "GDI|SPL\\w*|PXL|foomatic.*|\\(recommended\\)|series)\\s*$"),
                                                QRegularExpression::CaseInsensitiveOption);
    for (int i = 0; i < 3; ++i) {
        const QString shorter = QString(name).remove(driverWords).trimmed();
        if (shorter == name) break;
        name = shorter;
        keys << keyOfName(name);
    }
    keys.removeAll(QString());
    keys.removeDuplicates();
    return keys;
}

bool baseModel(const QString &name)
{
    for (const QString &b : kBaseModels)
        if (name == b || name.startsWith(b)) return true;
    return false;
}

// Whose package a description is, from the PPDs and driver programs each driver brought
QString ownerOf(const QString &ppdName, const QJsonArray &drivers)
{
    for (const QJsonValue &v : drivers) {
        const QJsonObject d = v.toObject();
        for (const QJsonValue &p : d.value(QStringLiteral("ppds")).toArray()) {
            const QString path = p.toString(), file = path.section(u'/', -1);
            if (path.startsWith(QLatin1String("/usr/lib/cups/driver/")) && ppdName.startsWith(file + u':')) return d.value(QStringLiteral("package")).toString();
            if (file.endsWith(QLatin1String(".drv")) && ppdName.contains(u'/' + file + u'/')) return d.value(QStringLiteral("package")).toString();
            // lsb/usr/X/Y.ppd is /usr/share/ppd/X/Y.ppd; X/Y.ppd is under /usr/share/cups/model or /usr/share/ppd
            QString rel = ppdName;
            if (rel.startsWith(QLatin1String("lsb/usr/"))) rel = rel.mid(8);
            if (path.endsWith(u'/' + rel) || path == u'/' + rel) return d.value(QStringLiteral("package")).toString();
        }
    }
    // (no "the only driver's, then": Debian's own cups brings descriptions too, Braille
    // embossers and the like, which a box with one driver then said were Canon's; QEMU 28 Dec 2026)
    return {};
}

// drivers.tsv, from what the box's CUPS knows now; returns how many printers each driver knows
QHash<QString, int> writeDrivers(const QJsonArray &drivers)
{
    QList<QStringList> rows;
    QHash<QString, int> count;
    for (const Model &m : boxModels()) {
        if (baseModel(m.name)) continue;
        const QString owner = ownerOf(m.name, drivers);
        if (owner.isEmpty()) continue;
        const QStringList keys = keysOf(m);
        if (keys.isEmpty()) continue;
        ++count[owner];
        for (const QString &k : keys) rows << QStringList{k, m.name, owner, m.makeModel};
    }
    std::sort(rows.begin(), rows.end());
    saveDrivers(rows);
    return count;
}

// ---- the doors and walls ----------------------------------------------------------------------------
bool privateAddress(const QHostAddress &a)
{
    if (a.isNull() || a.isLoopback() || a.isMulticast() || a.isBroadcast()) return false;
    return a.isPrivateUse() || a.isLinkLocal() || a.isUniqueLocalUnicast() || a.isSiteLocal();
}

const QString kWall = QStringLiteral("/var/lib/zirah/printbox/wall.nft");

bool nft(const QString &script)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(QStringLiteral("/usr/sbin/nft"), {QStringLiteral("-f"), QStringLiteral("-")});
    if (!p.waitForStarted(5000)) return false;
    p.write(script.toUtf8());
    p.closeWriteChannel();
    if (!p.waitForFinished(20000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        fprintf(stderr, "nft: %s\n", p.readAll().constData());
        return false;
    }
    return true;
}

// The box's walls on the network (see the top of this file): the table, kept in wall.nft for
// every load of Zirah's firewall, and loaded now
bool writeWall(const QJsonArray &printers)
{
    const Account a = account();
    if (!a.ok) return false;
    QStringList four, six;
    for (const QJsonValue &v : printers) {
        const QHostAddress addr(v.toObject().value(QStringLiteral("address")).toString());
        if (!privateAddress(addr)) continue;   // never anything but the local network
        (addr.protocol() == QAbstractSocket::IPv6Protocol ? six : four) << addr.toString();
    }
    four.removeDuplicates();
    six.removeDuplicates();
    const QString uid = QString::number(a.uid);
    auto elements = [](const QStringList &l) { return l.isEmpty() ? QString() : QStringLiteral("\t\telements = { %1 }\n").arg(l.join(QStringLiteral(", "))); };
    const QString table = QStringLiteral(
        "# Zirah's printer box (src/printbox, written by zirah-printbox walls; Zirah's firewall,\n"
        "# /etc/nftables.conf, loads it each time): the box's account, zirah-printbox, may reach\n"
        "# only its printers on the local network, nothing else; its fetcher of Debian's\n"
        "# packages only while a job of the box's service runs (its cgroup in fetch).\n"
        "table inet zirah_printbox {\n"
        "\tset peers4 {\n\t\ttype ipv4_addr\n%2\t}\n"
        "\tset peers6 {\n\t\ttype ipv6_addr\n%3\t}\n"
        "\tset fetch {\n\t\ttype cgroupsv2\n\t}\n"
        "\tchain out {\n"
        "\t\ttype filter hook output priority -150; policy accept;\n"
        "\t\tmeta skuid %1 socket cgroupv2 level 2 @fetch accept\n"
        "\t\tmeta skuid %1 ip daddr @peers4 accept\n"
        "\t\tmeta skuid %1 ip6 daddr @peers6 accept\n"
        "\t\tmeta skuid %1 counter reject\n"
        "\t}\n"
        "}\n").arg(uid, elements(four), elements(six));
    QDir().mkpath(QString::fromLatin1(kState));
    QFile old(kWall);
    const bool same = old.open(QIODevice::ReadOnly) && old.readAll() == table.toUtf8();
    old.close();
    if (!same) {
        // Checked before it goes where the firewall loads it: a bad file would stop the firewall
        const QString draft = kWall + QStringLiteral(".new");
        QFile f(draft);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
        f.write(table.toUtf8());
        f.close();
        const Ran check = run(QStringLiteral("/usr/sbin/nft"), {"-c", "-f", draft}, 20000);
        if (check.code != 0) {
            fprintf(stderr, "wall.nft: %s\n", check.err.constData());
            QFile::remove(draft);
            return false;
        }
        if (::rename(QFile::encodeName(draft).constData(), QFile::encodeName(kWall).constData()) != 0) return false;
    }
    // Now, in one go (the table again, as it is in the file)
    return nft(QStringLiteral("table inet zirah_printbox\ndelete table inet zirah_printbox\ninclude \"%1\"\n").arg(kWall));
}

// While the fetcher runs: this job's own cgroup may go online (its pasta is the account's too)
QString ownCgroup()
{
    QFile f(QStringLiteral("/proc/self/cgroup"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    for (const QByteArray &l : f.readAll().split('\n'))
        if (l.startsWith("0::/")) return QString::fromUtf8(l.mid(4)).trimmed();
    return {};
}
bool letFetcherOut(bool on)
{
    const QString cg = ownCgroup();
    // Only a service of the box's own (zirah-printbox-manage or zirah-printbox-update), never the box
    static const QRegularExpression ours(QStringLiteral("^system\\.slice/zirah-printbox-(manage|update)\\.service$"));
    if (!ours.match(cg).hasMatch()) {
        fprintf(stderr, "the fetcher runs only from the box's service (not from %s)\n", qPrintable(cg));
        return false;
    }
    return nft(QStringLiteral("%1 element inet zirah_printbox fetch { \"%2\" }\n").arg(on ? QStringLiteral("add") : QStringLiteral("delete"), cg));
}

// The USB printers handed to the box: udev gives the account (only) these devices (an ACL entry,
// zirah-printbox-usb-acl), and the box's USB agent puts them into the box
void writeUdevRules(const QJsonArray &printers)
{
    static const QRegularExpression hex4(QStringLiteral("^[0-9a-f]{4}$")), serialRe(QStringLiteral("^[A-Za-z0-9._-]{1,64}$"));
    QStringList lines{
        QStringLiteral("# Zirah's printer box (src/printbox, written by its service): each printer handed to the"),
        QStringLiteral("# box gives the box's account, zirah-printbox, that device and nothing else (an ACL entry),"),
        QStringLiteral("# and the person's session no longer gets it (uaccess): it's the box's printer now."),
        QStringLiteral("ACTION==\"remove\", GOTO=\"zirah_printbox_end\"")};
    int n = 0;
    for (const QJsonValue &v : printers) {
        const QJsonObject usb = v.toObject().value(QStringLiteral("usb")).toObject();
        const QString vid = usb.value(QStringLiteral("vendor")).toString().toLower(), pid = usb.value(QStringLiteral("product")).toString().toLower();
        const QString serial = usb.value(QStringLiteral("serial")).toString();
        if (!hex4.match(vid).hasMatch() || !hex4.match(pid).hasMatch()) continue;
        const QString s = serialRe.match(serial).hasMatch() ? QStringLiteral(", ATTR{serial}==\"%1\"").arg(serial) : QString();
        const QString ss = serialRe.match(serial).hasMatch() ? QStringLiteral(", ATTRS{serial}==\"%1\"").arg(serial) : QString();
        lines << QStringLiteral("SUBSYSTEM==\"usb\", ENV{DEVTYPE}==\"usb_device\", ATTR{idVendor}==\"%1\", ATTR{idProduct}==\"%2\"%3, ENV{ZIRAH_PRINTBOX}=\"1\", "
                                "TAG-=\"uaccess\", RUN+=\"/usr/libexec/zirah/zirah-printbox-usb-acl $devnode\"")
                     .arg(vid, pid, s);
        lines << QStringLiteral("SUBSYSTEM==\"usbmisc\", KERNEL==\"lp[0-9]*\", ATTRS{idVendor}==\"%1\", ATTRS{idProduct}==\"%2\"%3, ENV{ZIRAH_PRINTBOX}=\"1\", "
                                "RUN+=\"/usr/libexec/zirah/zirah-printbox-usb-acl $devnode\"")
                     .arg(vid, pid, ss);
        ++n;
    }
    lines << QStringLiteral("LABEL=\"zirah_printbox_end\"");
    if (n == 0) {
        QFile::remove(kUdevRules);
    } else {
        QSaveFile f(kUdevRules);
        if (f.open(QIODevice::WriteOnly)) {
            f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
            f.write(lines.join(u'\n').toUtf8() + '\n');
            f.commit();
        }
    }
    run(QStringLiteral("/usr/bin/udevadm"), {"control", "--reload"}, 30000);
    // udev only adds the box's entry: a device no longer handed in loses it here (a removed
    // printer's device kept it until it was plugged in again: QEMU 28 Dec 2026)
    const auto listed = [&](const QString &sysDir) {
        const auto read = [&](const char *f) {
            QFile file(sysDir + u'/' + QLatin1String(f));
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.read(256)).trimmed() : QString();
        };
        const QString vid = read("idVendor"), pid = read("idProduct"), serial = read("serial");
        for (const QJsonValue &v : printers) {
            const QJsonObject usb = v.toObject().value(QStringLiteral("usb")).toObject();
            if (usb.value(QStringLiteral("vendor")).toString().compare(vid, Qt::CaseInsensitive) != 0) continue;
            if (usb.value(QStringLiteral("product")).toString().compare(pid, Qt::CaseInsensitive) != 0) continue;
            const QString want = usb.value(QStringLiteral("serial")).toString();
            if (want.isEmpty() || want == serial) return true;
        }
        return false;
    };
    const QString acl = QStringLiteral("/usr/libexec/zirah/zirah-printbox-usb-acl");
    for (const QFileInfo &d : QDir(QStringLiteral("/sys/bus/usb/devices")).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile bus(d.filePath() + QStringLiteral("/busnum")), dev(d.filePath() + QStringLiteral("/devnum"));
        if (!bus.open(QIODevice::ReadOnly) || !dev.open(QIODevice::ReadOnly) || listed(d.filePath())) continue;
        const int b = bus.readAll().trimmed().toInt(), n = dev.readAll().trimmed().toInt();
        if (b > 0 && n > 0) run(acl, {"--remove", QStringLiteral("/dev/bus/usb/%1/%2").arg(b, 3, 10, QChar(u'0')).arg(n, 3, 10, QChar(u'0'))}, 10000);
    }
    for (const QFileInfo &lp : QDir(QStringLiteral("/sys/class/usbmisc")).entryInfoList({QStringLiteral("lp*")}, QDir::Dirs | QDir::System)) {
        // usbmisc/lpN/device is the printer's interface; its parent, the device
        const QString usbDevice = QFileInfo(lp.filePath() + QStringLiteral("/device/..")).canonicalFilePath();
        if (!usbDevice.isEmpty() && !listed(usbDevice)) run(acl, {"--remove", QStringLiteral("/dev/usb/") + lp.fileName()}, 10000);
    }
    run(QStringLiteral("/usr/bin/udevadm"), {"trigger", "--action=change", "--subsystem-match=usb", "--subsystem-match=usbmisc"}, 30000);
}

// Scanners: SANE on this computer asks the scanner door (127.0.0.1) while the box has a scanner driver
void setScanning(bool on)
{
    QFile f(kSaneNet);
    QStringList lines;
    if (f.open(QIODevice::ReadOnly)) {
        for (const QString &l : QString::fromUtf8(f.readAll()).split(u'\n')) lines << l;
        f.close();
    }
    while (!lines.isEmpty() && lines.last().isEmpty()) lines.removeLast();
    // ours: the 127.0.0.1 right under our note (a person's own 127.0.0.1 line stays theirs)
    const int note = lines.indexOf(kSaneNote);
    const bool has = note >= 0 && note + 1 < lines.size() && lines.at(note + 1).trimmed() == kSaneLine;
    if (on != has) {
        if (on) {
            if (note >= 0) lines.removeAt(note);
            lines << kSaneNote << kSaneLine;
        } else {
            lines.remove(note, 2);
        }
        QSaveFile out(kSaneNet);
        if (out.open(QIODevice::WriteOnly)) {
            out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
            out.write(lines.join(u'\n').toUtf8() + '\n');
            out.commit();
        }
    }
    systemctl({on ? "enable" : "disable", "--now", "zirah-printbox-scan.socket"});
}

void sizeOf(QJsonObject &rec)
{
    const Ran r = run(QStringLiteral("/usr/bin/du"), {"-sb", "--one-file-system", kHomeDir}, 120000);
    const qint64 b = r.out.split('\t').value(0).toLongLong();
    if (b > 0) rec.insert(QStringLiteral("sizeBytes"), double(b));
}

// ---- adding a printer ---------------------------------------------------------------------------------
struct UsbId
{
    QString vendor, product, serial;
};
// The USB printer a usb:// address names, among those plugged in (by maker, model and serial)
UsbId usbFor(const QString &uri)
{
    const QUrl u(uri);
    const QString serial = QUrlQuery(u.query()).queryItemValue(QStringLiteral("serial"));
    const QString mfg = u.host(), mdl = QUrl::fromPercentEncoding(u.path().mid(1).toUtf8());
    for (const QFileInfo &d : QDir(QStringLiteral("/sys/bus/usb/devices")).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        auto read = [&](const char *f) {
            QFile file(d.filePath() + u'/' + QLatin1String(f));
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.read(256)).trimmed() : QString();
        };
        const QString vid = read("idVendor");
        if (vid.isEmpty()) continue;
        const QString product = read("product"), maker = read("manufacturer"), sn = read("serial");
        if (!serial.isEmpty() && sn != serial) continue;
        if (serial.isEmpty()) {
            // no serial: maker and model as the usb backend writes them
            const QString k1 = keyOf(mfg, mdl), k2 = keyOf(maker, product);
            if (k1.isEmpty() || k1 != k2) continue;
        }
        return UsbId{vid, read("idProduct"), sn};
    }
    return {};
}

QString hostQueueExists(const QString &name)
{
    const Ran r = run(QStringLiteral("/usr/bin/lpstat"), {"-v", name}, 30000);
    return r.code == 0 ? QString::fromUtf8(r.out) : QString();
}

// The box's CUPS's own address for a USB printer handed in: the maker's backend's when it
// has one for that printer, else CUPS's usb backend's
QString boxUsbUri(const QString &hostUri, const QJsonArray &drivers)
{
    const Ran r = inBox(QStringLiteral("lpinfo -l -v"), 120000);
    QString best, plain;
    QString uri, id;
    const QUrl want(hostUri);
    const QString serial = QUrlQuery(want.query()).queryItemValue(QStringLiteral("serial"));
    QStringList makerSchemes;
    for (const QJsonValue &d : drivers)
        for (const QJsonValue &b : d.toObject().value(QStringLiteral("backends")).toArray()) makerSchemes << b.toString().section(u'/', -1);
    auto consider = [&] {
        if (uri.isEmpty()) return;
        const QString scheme = uri.section(u':', 0, 0);
        const bool same = uri == hostUri || (!serial.isEmpty() && (uri.contains(serial) || id.contains(serial)));
        if (same && makerSchemes.contains(scheme) && best.isEmpty()) best = uri;
        if (same && scheme == QLatin1String("usb") && plain.isEmpty()) plain = uri;
    };
    for (const QByteArray &raw : r.out.split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.startsWith(QLatin1String("Device: uri ="))) {
            consider();
            uri = line.mid(13).trimmed();
            id.clear();
        } else if (line.startsWith(QLatin1String("device-id ="))) {
            id = line.mid(11).trimmed();
        }
    }
    consider();
    return !best.isEmpty() ? best : !plain.isEmpty() ? plain : hostUri;
}
}   // namespace

// ---- jobs -----------------------------------------------------------------------------------------------
int walls()
{
    const Account a = account();
    // The queue door's folder: the box's, its group lp (Zirah's CUPS runs backends as lp)
    QDir().mkpath(QString::fromLatin1(kDoorDir));
    const group *lp = getgrnam("lp");
    if (a.ok && chown(kDoorDir, a.uid, lp ? lp->gr_gid : a.gid) == 0) chmod(kDoorDir, 0750);
    // The account's runtime folder (runtimeDir(): no session ever makes it)
    const QByteArray rt = runtimeDir().toUtf8();
    QDir().mkpath(QString::fromUtf8(rt));
    if (a.ok && chown(rt.constData(), a.uid, a.gid) == 0) chmod(rt.constData(), 0700);
    // Its walls on the network: without them the box doesn't start
    return writeWall(loadRecord().value(QStringLiteral("printers")).toArray()) ? 0 : 1;
}

// systemd may stop the box behind Podman's back: its memory limit, a stop that took too long, a
// start that failed during a reload of systemd (QEMU 28 Dec 2026). Podman then still had it as
// running, couldn't join it, and every start failed ("invalid internal status") until the
// computer restarted. With nothing of the account running, its records are put as a restart
// leaves them. Not while anything of it runs (a job's fetcher, Podman's own process)
int tidy()
{
    const Account a = account();
    if (!a.ok || !QFileInfo::exists(runtimeDir() + QStringLiteral("/libpod"))) return 0;
    const QStringList pids = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &pid : pids) {
        bool number = false;
        pid.toInt(&number);
        struct stat st;
        if (number && ::stat(QFile::encodeName(QStringLiteral("/proc/") + pid).constData(), &st) == 0 && st.st_uid == a.uid) return 0;
    }
    const Ran r = podman({"system", "migrate"}, 60000);
    if (r.code != 0) fprintf(stderr, "podman system migrate: %s\n", lastWords(r.err).toUtf8().constData());
    return 0;
}

int workInstall(const QString &file, const QString &shownName)
{
    stage("check", 0);
    folders();
    // The maker's file, kept in the box's own folder (the box reads it from there), and read
    // there as the box's account, never as root
    QCryptographicHash hash(QCryptographicHash::Sha256);
    {
        QFile in(file);
        if (!in.open(QIODevice::ReadOnly) || !hash.addData(&in)) return fail("damaged", QStringLiteral("it couldn't be read"));
    }
    const QString sha = QString::fromLatin1(hash.result().toHex().left(32));
    const QString kept = kIncoming + u'/' + sha + QStringLiteral(".deb");
    if (file != kept) {
        QFile::remove(kept);
        if (!QFile::copy(file, kept)) return fail("space", QStringLiteral("the driver couldn't be kept for the box"));
    }
    const Account a = account();
    if (!a.ok || chown(QFile::encodeName(kept).constData(), a.uid, a.gid) != 0) {
        QFile::remove(kept);
        return fail("box", QStringLiteral("the box's account is missing"));
    }
    QFile::setPermissions(kept, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    auto drop = [&](const char *code, const QString &detail = {}) {
        // (a driver already in the box keeps its file)
        bool inUse = false;
        for (const QJsonValue &v : loadRecord().value(QStringLiteral("drivers")).toArray())
            inUse = inUse || v.toObject().value(QStringLiteral("file")).toString() == sha + QStringLiteral(".deb");
        if (!inUse) QFile::remove(kept);
        return fail(code, detail);
    };
    const DebFacts d = readDeb(kept, asAccount);
    if (!d.ok) return drop("damaged", d.error);
    if (!d.printer() && !d.scanner()) return drop("notdriver");
    if (!d.kernel.isEmpty()) return drop("kernel", d.kernel.first());
    const QString host = hostChip();
    const QString block = chipBlock(d.arch, d.elf, host);
    if (!block.isEmpty()) return drop("chip", block);
    const bool bits32 = needs32bit(d.arch, d.elf, host);
    QJsonObject rec = loadRecord();
    const bool scanning = rec.value(QStringLiteral("scanning")).toBool() || d.scanner();
    stage("check", 1, {{"package", d.package}, {"version", d.version}, {"maker", makerOf(d)}});

    const bool made = boxExists();
    const qint64 room = (made ? 300LL : 900LL) * 1024 * 1024;
    if (!enoughRoom(room)) return drop("space", QString::number(room));

    // The box, the first time
    if (!rec.contains(QStringLiteral("made"))) rec.insert(QStringLiteral("making"), now());
    saveRecord(rec);   // (its unit starts only once there is a record)
    if (!made) {
        if (!ensureImage()) return 1;
        if (!makeBox()) return 1;
    }
    QString why;
    stage("box", 0.6);
    if (!startBox(&why)) return fail("box", why);
    if (bits32 && inBox(QStringLiteral("dpkg --print-foreign-architectures | grep -qx i386 || dpkg --add-architecture i386"), 60000).code != 0)
        return fail("box", QStringLiteral("its 32-bit part couldn't be added"));
    stage("box", 1);

    // Its printing service (and saned for scanners), and what the maker's package needs, in one go
    QStringList want = kCups;
    if (scanning) want += kSane;
    want << QStringLiteral("/zirah-incoming/") + sha + QStringLiteral(".deb");
    if (!fetch(want, false)) return 1;
    QStringList base = kCups;
    if (scanning) base += kSane;
    if (!installInBox(base, false, "install", "box", false)) return 1;
    // The maker's package (its services stay off in the box: our start script starts them).
    // Not --no-download here: apt 3.0 then refuses any local .deb ("Internal Error, Pathname to
    // install is not absolute", QEMU 28 Dec 2026). What it needs came with the fetcher above; for
    // anything else it would go online, and the box's walls (no names, only its printers'
    // addresses) refuse that, so the step fails instead
    stage("driver", 0);
    const Ran inst = inBox(QStringLiteral("exec 3>&1 1>&2; apt-get -q -y -o APT::Status-Fd=3 install %1 && apt-get clean")
                               .arg(shellQuote(QStringLiteral("/zirah-incoming/") + sha + QStringLiteral(".deb"))),
                           30 * 60 * 1000, aptProgress("driver"));
    if (inst.code != 0) return fail("driver", lastWords(inst.err, 3));
    // Services it brings, started by the box's first process from now on
    if (!d.services.isEmpty()) {
        QStringList services;
        for (const QString &s : d.services)
            if (QRegularExpression(QStringLiteral("^[A-Za-z0-9._-]+$")).match(s).hasMatch()) services << s;
        inBox(QStringLiteral("mkdir -p /var/lib/zirah-printbox && touch /var/lib/zirah-printbox/services && for s in %1; do"
                             " grep -qx \"$s\" /var/lib/zirah-printbox/services || echo \"$s\" >> /var/lib/zirah-printbox/services;"
                             " /etc/init.d/\"$s\" start >/dev/null 2>&1 || true; done")
                  .arg(services.join(u' ')),
              120000);
    }
    stage("driver", 1);
    restartBoxCups();

    // What it knows
    stage("models", 0);
    QJsonArray drivers = rec.value(QStringLiteral("drivers")).toArray();
    for (qsizetype i = drivers.size() - 1; i >= 0; --i)
        if (drivers.at(i).toObject().value(QStringLiteral("package")).toString() == d.package) {
            // a newer (or older) copy of the same driver: its file goes
            const QString old = drivers.takeAt(i).toObject().value(QStringLiteral("file")).toString();
            if (!old.isEmpty() && old != sha + QStringLiteral(".deb")) QFile::remove(kIncoming + u'/' + old);
        }
    QJsonObject dj{{"package", d.package}, {"version", d.version}, {"arch", d.arch}, {"maker", makerOf(d)}, {"name", shownName.left(200)},
                   {"summary", d.summary.left(200)}, {"file", sha + QStringLiteral(".deb")}, {"printer", d.printer()}, {"scanner", d.scanner()},
                   {"ppds", QJsonArray::fromStringList(d.ppds.mid(0, 4000))}, {"backends", QJsonArray::fromStringList(d.backends)},
                   {"services", QJsonArray::fromStringList(d.services)}, {"added", now()}, {"bits32", bits32}};
    drivers.append(dj);
    const QHash<QString, int> counts = writeDrivers(drivers);
    for (qsizetype i = 0; i < drivers.size(); ++i) {
        QJsonObject o = drivers.at(i).toObject();
        o.insert(QStringLiteral("models"), counts.value(o.value(QStringLiteral("package")).toString()));
        drivers.replace(i, o);
    }
    rec.insert(QStringLiteral("drivers"), drivers);
    rec.remove(QStringLiteral("making"));
    if (!rec.contains(QStringLiteral("made"))) rec.insert(QStringLiteral("made"), now());
    rec.insert(QStringLiteral("updated"), now());
    rec.insert(QStringLiteral("checked"), now());
    rec.insert(QStringLiteral("scanning"), scanning);
    rec.insert(QStringLiteral("i386"), rec.value(QStringLiteral("i386")).toBool() || bits32);
    rec.insert(QStringLiteral("os"), QStringLiteral("Debian 13"));
    sizeOf(rec);
    saveRecord(rec);
    stage("models", 1, {{"models", counts.value(d.package)}});
    if (d.scanner()) setScanning(true);
    systemctl({"enable", "zirah-printbox.service", "zirah-printbox-update.timer"});
    // the timer now too, not only from the next start of the computer (QEMU 28 Dec 2026)
    systemctl({"start", "zirah-printbox-update.timer"});

    // USB printers plugged in now that only this driver knows: added at once
    stage("printers", 0);
    QJsonArray added;
    const Ran usb = run(QStringLiteral("/usr/lib/cups/backend/usb"), {}, 60000);
    QSet<QString> known;
    for (const QJsonValue &p : rec.value(QStringLiteral("printers")).toArray()) known << p.toObject().value(QStringLiteral("hostUri")).toString();
    QHash<QString, QString> byKey;   // key → ppd
    {
        QFile f(QString::fromLatin1(kDrivers));
        if (f.open(QIODevice::ReadOnly))
            for (const QByteArray &l : f.readAll().split('\n')) {
                const QList<QByteArray> c = l.split('\t');
                if (c.size() >= 3 && QString::fromUtf8(c.at(2)) == d.package && !byKey.contains(QString::fromUtf8(c.at(0))))
                    byKey.insert(QString::fromUtf8(c.at(0)), QString::fromUtf8(c.at(1)));
            }
    }
    static const QRegularExpression usbLine(QStringLiteral("^direct (usb://\\S+) \"([^\"]*)\" \"([^\"]*)\" \"([^\"]*)\""));
    for (const QByteArray &raw : usb.out.split('\n')) {
        const QRegularExpressionMatch m = usbLine.match(QString::fromUtf8(raw));
        if (!m.hasMatch() || known.contains(m.captured(1))) continue;
        const QHash<QString, QString> f = idFields(m.captured(4));
        const QStringList keys{keyOf(f.value(QStringLiteral("MFG"), f.value(QStringLiteral("MANUFACTURER"))), f.value(QStringLiteral("MDL"), f.value(QStringLiteral("MODEL")))),
                               keyOfName(m.captured(2))};
        QString ppd;
        for (const QString &k : keys)
            if (!k.isEmpty() && byKey.contains(k)) { ppd = byKey.value(k); break; }
        if (ppd.isEmpty()) continue;
        const QString title = m.captured(2).isEmpty() ? m.captured(3) : m.captured(2);
        if (workAdd(m.captured(1), QString(), ppd, title, QString()) == 0) added.append(title);
    }
    stage("printers", 1);
    say({{"done", true}, {"package", d.package}, {"maker", makerOf(d)}, {"models", counts.value(d.package)}, {"added", added}, {"made", !made},
         {"scanner", d.scanner()}});
    return 0;
}

int workAdd(const QString &uri, const QString &addressIn, const QString &ppd, const QString &titleIn, const QString &location)
{
    QJsonObject rec = loadRecord();
    if (!rec.contains(QStringLiteral("made")) || !boxExists()) return fail("nobox");
    stage("device", 0);
    const QUrl u(uri);
    const QString scheme = u.scheme();
    static const QStringList network{"socket", "lpd", "ipp", "ipps", "http", "https", "dnssd"};
    if (scheme != QLatin1String("usb") && !network.contains(scheme)) return fail("printer", QStringLiteral("not a printer's address: ") + scheme);
    if (ppd.isEmpty() || ppd.contains(u'\n') || ppd.startsWith(u'-')) return fail("printer", QStringLiteral("no driver"));
    const QString title = titleIn.trimmed().isEmpty() ? QStringLiteral("Printer") : titleIn.trimmed().left(127);
    QJsonObject printer{{"title", title}, {"hostUri", uri}, {"ppd", ppd}, {"location", location.left(127)}, {"added", now()}};
    QString boxUri = uri;
    QString why;
    if (scheme == QLatin1String("usb")) {
        const UsbId id = usbFor(uri);
        if (id.vendor.isEmpty()) return fail("printer", QStringLiteral("it isn't plugged in"));
        printer.insert(QStringLiteral("usb"), QJsonObject{{"vendor", id.vendor}, {"product", id.product}, {"serial", id.serial}});
    } else {
        // The box has no names: the printer's own address on the local network, and only that
        QHostAddress a(addressIn);
        if (a.isNull()) a = QHostAddress(u.host());
        if (!privateAddress(a)) return fail("address", addressIn.isEmpty() ? u.host() : addressIn);
        QUrl b(uri);
        if (scheme == QLatin1String("dnssd")) {
            // CUPS's dnssd backend needs Avahi; the box has none: the printer's own way, by address
            const int port = u.port();
            b = QUrl(port == 9100 || port <= 0 ? QStringLiteral("socket://x:9100") : QStringLiteral("ipp://x:%1/ipp/print").arg(port));
        }
        b.setHost(a.toString());
        boxUri = b.toString();
        printer.insert(QStringLiteral("address"), a.toString());
    }
    QJsonArray printers = rec.value(QStringLiteral("printers")).toArray();
    // A queue name free in both CUPS
    QString queue = queueName(title);
    for (int n = 2; !hostQueueExists(queue).isEmpty() && n < 50; ++n) queue = queueName(title) + u'_' + QString::number(n);
    printer.insert(QStringLiteral("queue"), queue);
    printers.append(printer);
    rec.insert(QStringLiteral("printers"), printers);
    saveRecord(rec);
    // Its walls: the device (USB) or the printer's address (network), then the box's start
    // (its walls are filled before it starts)
    if (printer.contains(QStringLiteral("usb"))) writeUdevRules(printers);
    else writeWall(printers);
    if (!startBox(&why)) return fail("box", why);
    stage("device", 1);
    stage("queue", 0);
    if (printer.contains(QStringLiteral("usb"))) {
        // The USB agent hands the device in within a few seconds
        for (int i = 0; i < 40; ++i) {
            if (inBox(QStringLiteral("ls /dev/bus/usb/*/* >/dev/null 2>&1"), 10000).code == 0) break;
            QThread::msleep(500);
        }
        boxUri = boxUsbUri(uri, rec.value(QStringLiteral("drivers")).toArray());
    }
    printer.insert(QStringLiteral("boxUri"), boxUri);
    const Ran box = inBox(QStringLiteral("lpadmin -p %1 -v %2 -m %3 -E -o printer-is-shared=false -o printer-error-policy=retry-job")
                              .arg(shellQuote(queue), shellQuote(boxUri), shellQuote(ppd)),
                          120000);
    // (CUPS 2.4 says drivers are deprecated, and adds the printer)
    if (box.code != 0) {
        printers.removeLast();
        rec.insert(QStringLiteral("printers"), printers);
        saveRecord(rec);
        return fail("printer", lastWords(box.err));
    }
    stage("queue", 0.5);
    // Zirah's own queue for it: to the box's, through the queue door, as to any driverless printer
    const QString door = QString::fromLatin1(kQueueUriPrefix) + queue;
    QStringList common{"-p", queue, "-E", "-v", door, "-D", title, "-o", "printer-is-shared=false"};
    if (!location.isEmpty()) common << "-L" << location;
    Ran host = run(QStringLiteral("/usr/sbin/lpadmin"), common + QStringList{"-m", "everywhere"}, 120000);
    if (host.code != 0) host = run(QStringLiteral("/usr/sbin/lpadmin"), common + QStringList{"-m", QStringLiteral("driverless:") + door}, 120000);
    if (host.code != 0) {
        inBox(QStringLiteral("lpadmin -x %1").arg(shellQuote(queue)), 60000);
        printers.removeLast();
        rec.insert(QStringLiteral("printers"), printers);
        saveRecord(rec);
        return fail("printer", lastWords(host.err));
    }
    printers.replace(printers.size() - 1, printer);
    rec.insert(QStringLiteral("printers"), printers);
    saveRecord(rec);
    systemctl({"enable", "zirah-printbox.service", "zirah-printbox-update.timer"});
    systemctl({"start", "zirah-printbox-update.timer"});
    stage("queue", 1);
    say({{"done", true}, {"queue", queue}, {"title", title}});
    return 0;
}

int workRemovePrinter(const QString &queue)
{
    QJsonObject rec = loadRecord();
    QJsonArray printers = rec.value(QStringLiteral("printers")).toArray();
    bool found = false;
    for (qsizetype i = printers.size() - 1; i >= 0; --i)
        if (printers.at(i).toObject().value(QStringLiteral("queue")).toString() == queue) {
            printers.removeAt(i);
            found = true;
        }
    if (!found) return fail("printer", QStringLiteral("not a printer of the box"));
    stage("remove", 0);
    run(QStringLiteral("/usr/sbin/lpadmin"), {"-x", queue}, 60000);
    if (boxRunning()) inBox(QStringLiteral("lpadmin -x %1").arg(shellQuote(queue)), 60000);
    rec.insert(QStringLiteral("printers"), printers);
    saveRecord(rec);
    writeUdevRules(printers);
    writeWall(printers);
    stage("remove", 1);
    say({{"done", true}, {"queue", queue}});
    return 0;
}

int workRemoveDriver(const QString &package)
{
    QJsonObject rec = loadRecord();
    QJsonArray drivers = rec.value(QStringLiteral("drivers")).toArray();
    QJsonObject gone;
    for (qsizetype i = drivers.size() - 1; i >= 0; --i)
        if (drivers.at(i).toObject().value(QStringLiteral("package")).toString() == package) gone = drivers.takeAt(i).toObject();
    if (gone.isEmpty()) return fail("driver", QStringLiteral("not in the box"));
    if (drivers.isEmpty()) return workRemoveBox();
    stage("remove", 0);
    QString why;
    if (!startBox(&why)) return fail("box", why);
    // Its printers go with it
    QSet<QString> ppdsOfIt;
    {
        QFile f(QString::fromLatin1(kDrivers));
        if (f.open(QIODevice::ReadOnly))
            for (const QByteArray &l : f.readAll().split('\n')) {
                const QList<QByteArray> c = l.split('\t');
                if (c.size() >= 3 && QString::fromUtf8(c.at(2)) == package) ppdsOfIt << QString::fromUtf8(c.at(1));
            }
    }
    for (const QJsonValue &p : rec.value(QStringLiteral("printers")).toArray()) {
        const QJsonObject o = p.toObject();
        if (ppdsOfIt.contains(o.value(QStringLiteral("ppd")).toString())) workRemovePrinter(o.value(QStringLiteral("queue")).toString());
    }
    rec = loadRecord();
    inBox(QStringLiteral("apt-get -q -y purge %1 && apt-get -q -y autoremove --purge").arg(shellQuote(package)), 30 * 60 * 1000);
    QFile::remove(kIncoming + u'/' + gone.value(QStringLiteral("file")).toString());
    rec.insert(QStringLiteral("drivers"), drivers);
    const QHash<QString, int> counts = writeDrivers(drivers);
    bool scanner = false;
    for (const QJsonValue &v : drivers) scanner = scanner || v.toObject().value(QStringLiteral("scanner")).toBool();
    if (!scanner) setScanning(false);
    sizeOf(rec);
    saveRecord(rec);
    restartBoxCups();
    stage("remove", 1);
    say({{"done", true}, {"package", package}});
    return 0;
}

int workRemoveBox()
{
    stage("remove", 0);
    const QJsonObject rec = loadRecord();
    for (const QJsonValue &p : rec.value(QStringLiteral("printers")).toArray())
        run(QStringLiteral("/usr/sbin/lpadmin"), {"-x", p.toObject().value(QStringLiteral("queue")).toString()}, 60000);
    setScanning(false);
    systemctl({"disable", "--now", "zirah-printbox.service", "zirah-printbox-usb.service", "zirah-printbox-update.timer", "zirah-printbox-scan.socket"});
    stage("remove", 0.3);
    podman({"rm", "--force", "--ignore", QString::fromLatin1(kBox)}, 300000);
    podman({"rm", "--force", "--ignore", "printbox-fetch"}, 300000);
    // Everything Podman kept for the box (its images too)
    podman({"system", "reset", "--force"}, 600000);
    stage("remove", 0.7);
    for (const QString &d : {kIncoming, kLists, kArchives, kAptState}) QDir(d).removeRecursively();
    writeUdevRules({});
    writeWall({});
    QFile::remove(QString::fromLatin1(kRecord));
    QFile::remove(QString::fromLatin1(kDrivers));
    stage("remove", 1);
    say({{"done", true}});
    return 0;
}

int workUpdate(bool anyway)
{
    QJsonObject rec = loadRecord();
    if (!rec.contains(QStringLiteral("made")) || !boxExists()) {
        say({{"done", true}, {"nobox", true}});
        return 0;
    }
    if (!anyway) {
        QFile f(QStringLiteral("/run/zirah-net/network.json"));
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(f.read(64 * 1024)).object();
            if (o.value(QStringLiteral("metered")).toBool(false) && o.value(QStringLiteral("waits")).toObject().value(QStringLiteral("downloads")).toBool(true))
                return fail("metered", o.value(QStringLiteral("name")).toString());
        }
    }
    QString why;
    if (!startBox(&why)) return fail("box", why);
    stage("update", 0);
    if (!fetch({}, true)) return 1;
    // Did anything come?
    const bool any = !QDir(kArchives).entryList({QStringLiteral("*.deb")}, QDir::Files).isEmpty();
    if (any) {
        if (!installInBox({}, true, "install", "box")) return 1;
        // Its services start again with what's new, once nothing is printing
        const Ran jobs = inBox(QStringLiteral("lpstat -o 2>/dev/null | head -n 1"), 30000);
        if (jobs.out.trimmed().isEmpty()) systemctl({"restart", "zirah-printbox.service"});
        else restartBoxCups();
        rec.insert(QStringLiteral("updated"), now());
    }
    rec.insert(QStringLiteral("checked"), now());
    sizeOf(rec);
    saveRecord(rec);
    stage("update", 1);
    say({{"done", true}, {"updated", any}});
    return 0;
}

int workLook(const QString &file)
{
    const DebFacts d = readDeb(file);
    const QString host = hostChip();
    QJsonObject o{{"ok", d.ok}, {"error", d.error}, {"package", d.package}, {"version", d.version}, {"arch", d.arch}, {"maker", makerOf(d)},
                  {"printer", d.printer()}, {"scanner", d.scanner()}, {"kernel", !d.kernel.isEmpty()}, {"elf", QJsonArray::fromStringList(d.elf)},
                  {"block", chipBlock(d.arch, d.elf, host)}, {"bits32", needs32bit(d.arch, d.elf, host)},
                  {"ppds", d.ppds.size()}, {"filters", QJsonArray::fromStringList(d.filters)}, {"backends", QJsonArray::fromStringList(d.backends)},
                  {"sane", QJsonArray::fromStringList(d.sane)}, {"services", QJsonArray::fromStringList(d.services)}};
    say(o);
    return d.ok ? 0 : 1;
}
}
