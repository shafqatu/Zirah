#include "vms.h"
#include "lent.h"

#include "passwordwait.h"
#include "qmp.h"
#include "vmconfig.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QNetworkReply>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QThread>
#include <QUrl>

#include <crypt.h>
#include <sys/stat.h>
#include <unistd.h>

namespace lockers
{
namespace
{
// Also /proc and /sys files, which say they're empty (size 0): read to the end, then cut
QString readText(const QString &path, qint64 max = 65536)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll().left(max)).trimmed() : QString();
}
QString unitOf(const QString &name) { return QStringLiteral("zirah-vm@%1.service").arg(name); }
qint64 now() { return QDateTime::currentSecsSinceEpoch(); }
// A shared folder's name inside the VM (virtio-fs tag): the folder's name
QString tagFor(const QString &path, const QJsonArray &taken)
{
    QString base = QFileInfo(path).fileName();
    base.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_-]")), QStringLiteral("_"));
    if (base.isEmpty()) base = QStringLiteral("share");
    base = base.left(24);
    QString tag = base;
    for (int n = 2;; ++n) {
        bool used = false;
        for (const QJsonValue &v : taken) used = used || v.toObject().value(QLatin1String("tag")).toString() == tag;
        if (!used) return tag;
        tag = base + u'-' + QString::number(n);
    }
}
const char *kUpdates = "org.zirah.Updates";
const char *kUpdatesPath = "/org/zirah/Updates";
const char *kUpdatesIface = "org.zirah.Updates1";
}   // namespace

Machines *Machines::instance()
{
    static Machines *m = new Machines(qApp);
    return m;
}

Machines::Machines(QObject *parent) : QObject(parent)
{
    // Pictures without QEMU (ZIRAH_LOCKERS_SAMPLE, as for containers)
    const QString sample = qEnvironmentVariable("ZIRAH_LOCKERS_SAMPLE");
    if (!sample.isEmpty()) {
        loadSample();
        return;
    }
    m_addon = QVariantMap{{"service", true}, {"state", "unknown"}};
    connect(&m_timer, &QTimer::timeout, this, &Machines::tick);
    m_timer.start(1000);
    m_watcher = new QFileSystemWatcher(this);
    m_watcher->addPath(QDir::homePath());
    if (QFileInfo(vm::homeDir()).isDir()) m_watcher->addPath(vm::homeDir());
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (QFileInfo(vm::homeDir()).isDir() && !m_watcher->directories().contains(vm::homeDir())) m_watcher->addPath(vm::homeDir());
        QTimer::singleShot(200, this, &Machines::scan);
    });
    QDBusConnection::systemBus().connect(QString::fromLatin1(kUpdates), QString::fromLatin1(kUpdatesPath), QString::fromLatin1(kUpdatesIface),
                                         QStringLiteral("Changed"), this, SLOT(onUpdatesChanged()));
    scan();
    tick();
    readAddon();
}

void Machines::loadSample()
{
    m_sample = true;
    QFile f(qEnvironmentVariable("ZIRAH_LOCKERS_SAMPLE"));
    QJsonObject o;
    if (f.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(f.readAll()).object();
    const QString base = QFileInfo(f.fileName()).absolutePath();
    for (const QJsonValue &v : o.value(QLatin1String("vms")).toArray()) {
        QVariantMap r = v.toObject().toVariantMap();
        const QString shot = r.value(QStringLiteral("screen")).toString();
        if (!shot.isEmpty() && !shot.startsWith(QLatin1String("file:")) && !shot.startsWith(u'/')) r[QStringLiteral("screen")] = QUrl::fromLocalFile(base + u'/' + shot).toString();
        r[QStringLiteral("archWords")] = vm::archWords(r.value(QStringLiteral("arch")).toString());
        r[QStringLiteral("mem")] = r.value(QStringLiteral("memoryMB")).toDouble() * 1048576.0;
        r[QStringLiteral("state")] = r.value(QStringLiteral("running")).toBool() ? QStringLiteral("running") : QStringLiteral("stopped");
        r[QStringLiteral("snapshotCount")] = r.value(QStringLiteral("snapshots")).toList().size();
        m_list << r;
        m_cfg.insert(r.value(QStringLiteral("name")).toString(), v.toObject());
    }
    for (const QVariant &v : m_list) m_names << v.toMap().value(QStringLiteral("name")).toString();
    m_totals = o.value(QLatin1String("vmTotals")).toObject().toVariantMap();
    m_addon = o.value(QLatin1String("vmAddon")).toObject().toVariantMap();
    if (m_addon.isEmpty()) m_addon = QVariantMap{{"service", true}, {"state", "on"}};
    m_discs = o.value(QLatin1String("discs")).toArray().toVariantList();
}

// ---- What there is ---------------------------------------------------------------

bool Machines::qemu() const
{
    if (m_sample) return m_addon.value(QStringLiteral("state")).toString() == QLatin1String("on");
    return vm::qemuPresent();
}
QString Machines::qemuVersion() const { return m_sample ? QStringLiteral("10.0") : vm::qemuVersion(); }
QString Machines::hostArch() const { return vm::hostArch(); }
QString Machines::hostArchWords() const { return vm::archWords(vm::hostArch()); }
bool Machines::kvm() const { return m_sample ? true : vm::kvmUsable(); }
int Machines::hostCores() const
{
    if (m_sample) return 8;
    return qMax(1, int(sysconf(_SC_NPROCESSORS_ONLN)));
}
double Machines::hostMemory() const
{
    if (m_sample) return 16.0 * 1073741824.0;
    return double(sysconf(_SC_PHYS_PAGES)) * double(sysconf(_SC_PAGESIZE));
}
double Machines::freeDisk() const
{
    if (m_sample) return 212.0 * 1073741824.0;
    return double(QStorageInfo(QDir::homePath()).bytesAvailable());
}

QVariantList Machines::readyMade() const
{
    const bool arm = vm::hostArch() == QLatin1String("aarch64");
    const QString deb = arm ? QStringLiteral("arm64") : QStringLiteral("amd64");
    return {
        QVariantMap{{"key", "debian-13"}, {"name", "Debian"}, {"version", "13"}, {"os", "Debian 13"}, {"hue", "#A80030"}, {"letter", "D"},
                    {"size", (arm ? 324.0 : 328.0) * 1048576.0}, {"note", tr("Ready-made, no installing")},
                    {"url", QStringLiteral("https://cloud.debian.org/images/cloud/trixie/latest/debian-13-genericcloud-%1.qcow2").arg(deb)}},
        QVariantMap{{"key", "ubuntu-26.04"}, {"name", "Ubuntu"}, {"version", "26.04 LTS"}, {"os", "Ubuntu 26.04 LTS"}, {"hue", "#E95420"}, {"letter", "U"},
                    {"size", (arm ? 900.0 : 822.0) * 1048576.0}, {"note", tr("Server, ready-made")},
                    {"url", QStringLiteral("https://cloud-images.ubuntu.com/releases/26.04/release/ubuntu-26.04-server-cloudimg-%1.img").arg(deb)}},
    };
}

void Machines::scan()
{
    if (m_sample) return;
    const QStringList names = vm::names();
    QHash<QString, QJsonObject> cfg;
    for (const QString &n : names) {
        cfg.insert(n, vm::load(n));
        m_cfgTime[n] = QFileInfo(vm::dirOf(n) + QStringLiteral("/vm.json")).lastModified().toMSecsSinceEpoch();
    }
    for (auto it = m_live.begin(); it != m_live.end();) {
        if (!cfg.contains(it.key())) {
            if (it->qmp) it->qmp->deleteLater();
            it = m_live.erase(it);
        } else {
            ++it;
        }
    }
    m_cfg = cfg;
    rebuild();
}

bool Machines::running(const QString &name) const
{
    const auto it = m_live.constFind(name);
    return it != m_live.constEnd() && it->pid > 0;
}

void Machines::tick()
{
    ++m_tick;
    bool changed = false;
    const long hz = sysconf(_SC_CLK_TCK);
    const qint64 ms = QDateTime::currentMSecsSinceEpoch();
    for (auto it = m_cfg.constBegin(); it != m_cfg.constEnd(); ++it) {
        const QString &name = it.key();
        Live &l = m_live[name];
        // Running: the pid zirah-vm wrote is QEMU's (it became QEMU)
        int pid = readText(vm::runDir(name) + QStringLiteral("/pid"), 32).toInt();
        if (pid > 0 && !QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(pid)).contains(QLatin1String("qemu-system-"))) pid = 0;
        if (pid != l.pid) {
            changed = true;
            const bool stoppedNow = l.pid > 0 && pid == 0;
            l.pid = pid;
            l.cpu.clear();
            l.ticks = 0;
            l.paused = false;
            l.usb.clear();
            if (pid > 0) {
                l.started = now();
                m_starting.remove(name);
            } else if (l.qmp) {
                l.qmp->deleteLater();
                l.qmp = nullptr;
            }
            if (stoppedNow) {
                m_cfg[name] = vm::load(name);
                emit usbChanged();
            }
        }
        // Starting: the unit failed before QEMU ran (zirah-vm or QEMU said why)
        if (m_starting.contains(name) && pid == 0) {
            const QJsonObject c = vm::load(name);
            const QString why = c.value(QLatin1String("lastError")).toString();
            if (!why.isEmpty() || now() - m_starting.value(name) > 90) {
                m_starting.remove(name);
                m_cfg[name] = c;
                changed = true;
                emit done(QStringLiteral("start"), false, why.isEmpty() ? tr("%1 didn’t start.").arg(name) : tr("%1 didn’t start: %2").arg(name, why));
            }
        }
        if (pid <= 0) continue;
        if (!l.qmp && !l.connecting && m_ownConnections) connectQmp(name);
        // Processor and memory
        const QStringList st = readText(QStringLiteral("/proc/%1/stat").arg(pid), 4096).section(u')', 1).split(u' ', Qt::SkipEmptyParts);
        if (st.size() > 13) {
            const quint64 ticks = st.at(11).toULongLong() + st.at(12).toULongLong();
            if (l.ticks && ms > l.ticksAt) {
                const int cores = qMax(1, it->value(QLatin1String("cores")).toInt(1));
                const double pct = double(ticks - l.ticks) / double(hz) / (double(ms - l.ticksAt) / 1000.0) / cores * 100.0;
                l.cpu.append(qBound(0.0, pct, 100.0));
                while (l.cpu.size() > 60) l.cpu.removeFirst();
            }
            l.ticks = ticks;
            l.ticksAt = ms;
        }
        static const QRegularExpression rss(QStringLiteral("VmRSS:\\s+(\\d+)"));
        l.rss = rss.match(readText(QStringLiteral("/proc/%1/status").arg(pid))).captured(1).toDouble() * 1024.0;
        changed = true;
        // Its screen, for the card (every 3 seconds while Lockers is seen)
        if (m_watching && !l.paused && m_tick % 3 == 0 && l.qmp && l.qmp->isReady() && !l.shooting) screenshot(name);
    }
    if (m_tick % 10 == 1) {
        for (auto it = m_cfg.constBegin(); it != m_cfg.constEnd(); ++it) m_sizes[it.key()] = folderSize(vm::dirOf(it.key()));
        changed = true;
    }
    // USB devices given to a VM and then unplugged
    if (m_tick % 2 == 1) {
        bool gone = false;
        for (Live &l : m_live)
            for (auto it = l.usb.begin(); it != l.usb.end();) {
                if (QFileInfo::exists(it.key())) { ++it; continue; }
                it = l.usb.erase(it);
                gone = true;
            }
        if (gone) {
            changed = true;
            emit usbChanged();
        }
    }
    // A VM changed by another Lockers process (its window: folders, snapshots)
    if (m_tick % 2 == 0) {
        const QStringList keys = m_cfg.keys();
        for (const QString &name : keys) {
            const qint64 t = QFileInfo(vm::dirOf(name) + QStringLiteral("/vm.json")).lastModified().toMSecsSinceEpoch();
            if (t == m_cfgTime.value(name)) continue;
            m_cfgTime[name] = t;
            const QJsonObject c = vm::load(name);
            if (c.isEmpty()) continue;
            m_cfg[name] = c;
            changed = true;
            emit snapshotsChanged(name);
        }
    }
    if (m_tick % 3 == 0 && m_addon.value(QStringLiteral("state")).toString() == QLatin1String("installing")) readAddon();
    if (changed || !m_starting.isEmpty()) rebuild();
}

qint64 Machines::folderSize(const QString &dir) const
{
    qint64 total = 0;
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        struct stat st {};
        if (::lstat(it.next().toLocal8Bit().constData(), &st) == 0) total += qint64(st.st_blocks) * 512;
    }
    return total;
}

QVariantMap Machines::row(const QString &name, const QJsonObject &cfg) const
{
    const Live l = m_live.value(name);
    const QString dir = vm::dirOf(name);
    QVariantMap r;
    r[QStringLiteral("name")] = name;
    r[QStringLiteral("os")] = cfg.value(QLatin1String("os")).toString(name);
    const QString kind = cfg.value(QLatin1String("kind")).toString(QStringLiteral("other"));
    r[QStringLiteral("kind")] = kind;
    const QString arch = cfg.value(QLatin1String("arch")).toString(vm::hostArch());
    r[QStringLiteral("arch")] = arch;
    r[QStringLiteral("archWords")] = vm::archWords(arch);
    r[QStringLiteral("fits")] = arch == vm::hostArch();
    r[QStringLiteral("cores")] = cfg.value(QLatin1String("cores")).toInt(2);
    r[QStringLiteral("memoryMB")] = cfg.value(QLatin1String("memoryMB")).toInt(2048);
    r[QStringLiteral("mem")] = cfg.value(QLatin1String("memoryMB")).toDouble(2048) * 1048576.0;
    r[QStringLiteral("diskGB")] = cfg.value(QLatin1String("diskGB")).toInt(40);
    r[QStringLiteral("tpm")] = cfg.value(QLatin1String("tpm")).toBool();
    r[QStringLiteral("secureBoot")] = cfg.value(QLatin1String("secureBoot")).toBool();
    r[QStringLiteral("network")] = cfg.value(QLatin1String("network")).toString(QStringLiteral("online"));
    r[QStringLiteral("sound")] = cfg.value(QLatin1String("sound")).toBool(true);
    r[QStringLiteral("clipboard")] = cfg.value(QLatin1String("clipboard")).toBool(true);
    r[QStringLiteral("shares")] = cfg.value(QLatin1String("shares")).toArray().toVariantList();
    const QString disc = cfg.value(QLatin1String("disc")).toString();
    r[QStringLiteral("disc")] = disc;
    r[QStringLiteral("discName")] = disc.isEmpty() ? QString() : QFileInfo(disc).fileName();
    r[QStringLiteral("discThere")] = disc.isEmpty() || QFileInfo::exists(disc);
    r[QStringLiteral("running")] = l.pid > 0;
    r[QStringLiteral("paused")] = l.pid > 0 && l.paused;
    r[QStringLiteral("starting")] = l.pid <= 0 && m_starting.contains(name);
    r[QStringLiteral("state")] = l.pid > 0 ? (l.paused ? QStringLiteral("paused") : QStringLiteral("running"))
                                           : (m_starting.contains(name) ? QStringLiteral("starting") : QStringLiteral("stopped"));
    r[QStringLiteral("cpu")] = l.cpu.isEmpty() ? 0.0 : l.cpu.last().toDouble();
    r[QStringLiteral("cpuHistory")] = l.cpu;
    r[QStringLiteral("memUsed")] = l.rss;
    r[QStringLiteral("diskUsed")] = double(m_sizes.value(name));
    r[QStringLiteral("since")] = l.pid > 0 ? double(now() - l.started) : 0.0;
    r[QStringLiteral("emulated")] = cfg.value(QLatin1String("lastAccel")).toString() == QLatin1String("tcg") || !vm::kvmUsable();
    const QJsonArray snaps = cfg.value(QLatin1String("snapshots")).toArray();
    r[QStringLiteral("snapshotCount")] = snaps.size();
    r[QStringLiteral("lastError")] = cfg.value(QLatin1String("lastError")).toString();
    r[QStringLiteral("created")] = cfg.value(QLatin1String("created")).toDouble();
    r[QStringLiteral("atLogin")] = QFileInfo::exists(QDir::homePath() + QStringLiteral("/.config/systemd/user/default.target.wants/") + unitOf(name));
    r[QStringLiteral("look")] = kind == QLatin1String("windows") ? QStringLiteral("win") : kind == QLatin1String("zirah") ? QStringLiteral("zirah")
                              : kind == QLatin1String("linux") && !cfg.value(QLatin1String("ready")).toString().isEmpty() ? QStringLiteral("console")
                                                                                                                             : QStringLiteral("linux");
    // Its screen: live while it runs, the last one when it's stopped
    const QString live = vm::runDir(name) + QStringLiteral("/screen.png");
    const QString last = dir + QStringLiteral("/screen.png");
    if (l.pid > 0 && l.shot > 0 && QFileInfo::exists(live))
        r[QStringLiteral("screen")] = QUrl::fromLocalFile(live).toString() + QStringLiteral("?n=%1").arg(l.shot);
    else if (QFileInfo::exists(last))
        r[QStringLiteral("screen")] = QUrl::fromLocalFile(last).toString() + QStringLiteral("?t=%1").arg(QFileInfo(last).lastModified().toSecsSinceEpoch());
    else
        r[QStringLiteral("screen")] = QString();
    QVariantList given;
    for (auto it = l.usb.constBegin(); it != l.usb.constEnd(); ++it) given << it.key();
    r[QStringLiteral("usb")] = given;
    return r;
}

void Machines::rebuild()
{
    if (m_sample) return;
    QVariantList list;
    int running = 0, coresGiven = 0;
    double memGiven = 0, disk = 0, busiestCpu = -1;
    QString busiest;
    QVariantList memParts;
    QList<double> sum(60, 0.0);
    bool anyCpu = false;
    for (auto it = m_cfg.constBegin(); it != m_cfg.constEnd(); ++it) {
        const QVariantMap r = row(it.key(), it.value());
        list << r;
        disk += r.value(QStringLiteral("diskUsed")).toDouble();
        if (!r.value(QStringLiteral("running")).toBool()) continue;
        ++running;
        const int cores = r.value(QStringLiteral("cores")).toInt();
        coresGiven += cores;
        memGiven += r.value(QStringLiteral("mem")).toDouble();
        memParts << QVariantMap{{"name", it.key()}, {"bytes", r.value(QStringLiteral("mem")).toDouble()}};
        const QVariantList h = r.value(QStringLiteral("cpuHistory")).toList();
        for (int i = 0; i < h.size(); ++i) {
            sum[60 - h.size() + i] += h.at(i).toDouble() * cores / hostCores();
            anyCpu = true;
        }
        if (r.value(QStringLiteral("cpu")).toDouble() * cores > busiestCpu) {
            busiestCpu = r.value(QStringLiteral("cpu")).toDouble() * cores;
            busiest = it.key();
        }
    }
    std::sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        if (x.value(QStringLiteral("running")).toBool() != y.value(QStringLiteral("running")).toBool()) return x.value(QStringLiteral("running")).toBool();
        return x.value(QStringLiteral("name")).toString() < y.value(QStringLiteral("name")).toString();
    });
    m_list = list;
    QVariantList hist;
    if (anyCpu) for (double v : sum) hist << v;
    // What else uses the memory: Zirah and its apps (MemTotal − MemAvailable, less the VMs)
    const QString meminfo = readText(QStringLiteral("/proc/meminfo"));
    static const QRegularExpression avail(QStringLiteral("MemAvailable:\\s+(\\d+)"));
    const double available = avail.match(meminfo).captured(1).toDouble() * 1024.0;
    double vmsUsed = 0;
    for (const Live &l : m_live) vmsUsed += l.pid > 0 ? l.rss : 0;
    const double others = qMax(0.0, hostMemory() - available - vmsUsed);
    m_totals = QVariantMap{{"running", running}, {"stopped", m_cfg.size() - running}, {"count", m_cfg.size()},
                           {"coresGiven", coresGiven}, {"memGiven", memGiven}, {"cpuHistory", hist}, {"busiest", busiest},
                           {"memParts", memParts}, {"memOthers", others}, {"memFree", qMax(0.0, hostMemory() - memGiven - others)},
                           {"diskUsed", disk}};
    ++m_revision;
    QStringList names;
    for (const QVariant &v : m_list) names << v.toMap().value(QStringLiteral("name")).toString();
    if (names != m_names) {
        m_names = names;
        emit namesChanged();
    }
    emit listChanged();
}

QVariantMap Machines::machine(const QString &name) const
{
    for (const QVariant &v : m_list)
        if (v.toMap().value(QStringLiteral("name")).toString() == name) return v.toMap();
    return {};
}

// ---- Talking to a running VM ---------------------------------------------------------

void Machines::connectQmp(const QString &name)
{
    Live &l = m_live[name];
    l.connecting = true;
    auto *q = new Qmp(vm::runDir(name) + QStringLiteral("/qmp-app.sock"), this);
    connect(q, &Qmp::ready, this, [this, name, q] {
        Live &l = m_live[name];
        l.connecting = false;
        l.qmp = q;
        q->call(QStringLiteral("query-status"), {}, [this, name](const QJsonValue &v, const QString &) {
            m_live[name].paused = v.toObject().value(QLatin1String("status")).toString() == QLatin1String("paused");
            rebuild();
        });
        screenshot(name);
    });
    connect(q, &Qmp::failed, this, [this, name, q] {
        q->deleteLater();
        // Tried again at a later tick (QEMU may still be starting)
        QTimer::singleShot(1500, this, [this, name] { m_live[name].connecting = false; });
    });
    connect(q, &Qmp::closed, this, [this, name, q] {
        q->deleteLater();
        Live &l = m_live[name];
        if (l.qmp == q) l.qmp = nullptr;
        l.connecting = false;
        if (l.jobDone) {
            const auto d = l.jobDone;
            l.jobDone = nullptr;
            l.job.clear();
            d(tr("The virtual machine stopped."));
        }
    });
    connect(q, &Qmp::event, this, [this, name](const QString &e, const QJsonObject &d) { onEvent(name, e, d); });
    q->open();
}

void Machines::useConnectionOf(const QString &name, Qmp *q)
{
    Live &l = m_live[name];
    if (l.qmp == q) return;
    l.qmp = q;
    connect(q, &Qmp::event, this, [this, name](const QString &e, const QJsonObject &d) { onEvent(name, e, d); });
    connect(q, &Qmp::closed, this, [this, name, q] {
        Live &l = m_live[name];
        if (l.qmp == q) l.qmp = nullptr;
    });
    q->call(QStringLiteral("query-status"), {}, [this, name](const QJsonValue &v, const QString &) {
        m_live[name].paused = v.toObject().value(QLatin1String("status")).toString() == QLatin1String("paused");
        rebuild();
    });
}

void Machines::onEvent(const QString &name, const QString &event, const QJsonObject &data)
{
    Live &l = m_live[name];
    if (event == QLatin1String("STOP")) {
        l.paused = true;
        rebuild();
    } else if (event == QLatin1String("RESUME")) {
        l.paused = false;
        rebuild();
    } else if (event == QLatin1String("JOB_STATUS_CHANGE")) {
        const QString id = data.value(QLatin1String("id")).toString();
        if (id != l.job || data.value(QLatin1String("status")).toString() != QLatin1String("concluded") || !l.qmp) return;
        l.qmp->call(QStringLiteral("query-jobs"), {}, [this, name, id](const QJsonValue &v, const QString &) {
            QString error;
            for (const QJsonValue &j : v.toArray())
                if (j.toObject().value(QLatin1String("id")).toString() == id) error = j.toObject().value(QLatin1String("error")).toString();
            Live &l = m_live[name];
            if (l.qmp) l.qmp->call(QStringLiteral("job-dismiss"), {{"id", id}});
            const auto d = l.jobDone;
            l.jobDone = nullptr;
            l.job.clear();
            if (d) d(error);
        });
    } else if (event == QLatin1String("DEVICE_DELETED")) {
        const QString dev = data.value(QLatin1String("device")).toString();
        if (dev.startsWith(QLatin1String("share-")) && l.qmp) {
            const QString tag = dev.mid(6);
            l.qmp->call(QStringLiteral("chardev-remove"), {{"id", QStringLiteral("fs-") + tag}});
            systemctl({QStringLiteral("stop"), QStringLiteral("zirah-vmfs-%1-%2.service").arg(name, tag)});
        }
    }
}

void Machines::screenshot(const QString &name, const QString &to)
{
    Live &l = m_live[name];
    if (!l.qmp || !l.qmp->isReady()) return;
    l.shooting = to.isEmpty();
    const QString file = to.isEmpty() ? vm::runDir(name) + QStringLiteral("/screen.png") : to;
    l.qmp->call(QStringLiteral("screendump"), {{"filename", file}, {"format", "png"}}, [this, name, to](const QJsonValue &, const QString &e) {
        Live &l = m_live[name];
        if (to.isEmpty()) {
            l.shooting = false;
            if (e.isEmpty()) ++l.shot;
            rebuild();
        }
    });
}

void Machines::runJob(const QString &name, const QString &command, const QJsonObject &args, std::function<void(const QString &)> done)
{
    Live &l = m_live[name];
    if (!l.qmp || !l.qmp->isReady()) {
        done(tr("Lockers can’t reach %1 right now.").arg(name));
        return;
    }
    if (!l.job.isEmpty()) {
        done(tr("%1 is busy with another snapshot.").arg(name));
        return;
    }
    const QString id = QStringLiteral("fx-%1-%2").arg(command).arg(QDateTime::currentMSecsSinceEpoch());
    l.job = id;
    l.jobDone = done;
    QJsonObject a = args;
    a[QStringLiteral("job-id")] = id;
    l.qmp->call(command, a, [this, name, id](const QJsonValue &, const QString &e) {
        if (e.isEmpty()) return;
        Live &l = m_live[name];
        if (l.job != id) return;
        const auto d = l.jobDone;
        l.jobDone = nullptr;
        l.job.clear();
        if (d) d(e);
    });
}

// ---- Commands ------------------------------------------------------------------------

void Machines::run(const QString &program, const QStringList &args, std::function<void(int, QByteArray, QByteArray)> done)
{
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [p, done](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        if (done) done(st == QProcess::NormalExit ? code : -1, p->readAllStandardOutput(), p->readAllStandardError());
    });
    connect(p, &QProcess::errorOccurred, this, [p, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        if (done) done(-1, {}, p->errorString().toUtf8());
    });
    p->start(program, args);
}

void Machines::systemctl(const QStringList &args, std::function<void(int, QString)> done)
{
    run(QStringLiteral("systemctl"), QStringList{QStringLiteral("--user")} + args, [done](int code, const QByteArray &, const QByteArray &err) {
        if (done) done(code, QString::fromUtf8(err).trimmed());
    });
}

void Machines::start(const QString &name)
{
    if (m_sample || running(name)) return;
    if (!qemu()) {
        emit done(QStringLiteral("start"), false, tr("QEMU isn’t on this computer yet: get the Virtual machines add-on first."));
        return;
    }
    QJsonObject cfg = vm::load(name);
    if (cfg.isEmpty()) return;
    cfg.remove(QStringLiteral("lastError"));
    vm::save(name, cfg);
    m_cfg[name] = cfg;
    m_starting.insert(name, now());
    rebuild();
    systemctl({QStringLiteral("start"), QStringLiteral("--no-block"), unitOf(name)}, [this, name](int code, const QString &err) {
        if (code == 0) return;
        m_starting.remove(name);
        rebuild();
        emit done(QStringLiteral("start"), false, tr("%1 didn’t start: %2").arg(name, err));
    });
}

void Machines::shutDown(const QString &name)
{
    if (m_sample) return;
    Live &l = m_live[name];
    if (!l.qmp || !l.qmp->isReady()) {
        forceStop(name);
        return;
    }
    l.qmp->call(QStringLiteral("system_powerdown"), {}, [this, name](const QJsonValue &, const QString &e) {
        if (!e.isEmpty()) emit done(QStringLiteral("shutDown"), false, e);
        else emit done(QStringLiteral("shutDown"), true, tr("%1 was asked to shut down, as with its power button.").arg(name));
    });
}

void Machines::forceStop(const QString &name)
{
    if (m_sample) return;
    m_starting.remove(name);
    systemctl({QStringLiteral("stop"), unitOf(name)}, [this, name](int code, const QString &err) {
        if (code != 0) emit done(QStringLiteral("stop"), false, err);
        tick();
    });
}

void Machines::pause(const QString &name)
{
    Live &l = m_live[name];
    if (l.qmp && l.qmp->isReady()) l.qmp->call(QStringLiteral("stop"));
}

void Machines::resume(const QString &name)
{
    Live &l = m_live[name];
    if (l.qmp && l.qmp->isReady()) l.qmp->call(QStringLiteral("cont"));
}

void Machines::remove(const QString &name)
{
    if (m_sample || !vm::validName(name)) return;
    auto gone = [this, name] {
        systemctl({QStringLiteral("disable"), unitOf(name)});
        const bool ok = QDir(vm::dirOf(name)).removeRecursively();
        scan();
        emit done(QStringLiteral("remove"), ok, ok ? tr("%1 and its disk are gone.").arg(name) : tr("%1 couldn’t be removed completely.").arg(name));
    };
    if (!running(name)) {
        gone();
        return;
    }
    systemctl({QStringLiteral("stop"), unitOf(name)}, [gone](int, const QString &) { gone(); });
}

void Machines::openWindow(const QString &name)
{
    if (m_sample) return;
    QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--vm"), name});
}

void Machines::openFolder(const QString &name) const
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(vm::dirOf(name)));
}

void Machines::setResources(const QString &name, int cores, int memoryMB)
{
    QJsonObject cfg = vm::load(name);
    if (cfg.isEmpty()) return;
    cfg[QStringLiteral("cores")] = qBound(1, cores, hostCores());
    cfg[QStringLiteral("memoryMB")] = qBound(256, memoryMB, int(hostMemory() / 1048576.0));
    vm::save(name, cfg);
    m_cfg[name] = cfg;
    rebuild();
}

void Machines::setAtLogin(const QString &name, bool on)
{
    systemctl({on ? QStringLiteral("enable") : QStringLiteral("disable"), unitOf(name)}, [this](int, const QString &) { rebuild(); });
}

void Machines::setNetwork(const QString &name, const QString &network)
{
    QJsonObject cfg = vm::load(name);
    if (cfg.isEmpty()) return;
    cfg[QStringLiteral("network")] = network == QLatin1String("none") ? QStringLiteral("none") : QStringLiteral("online");
    vm::save(name, cfg);
    m_cfg[name] = cfg;
    rebuild();
}

void Machines::setDisc(const QString &name, const QString &path)
{
    QJsonObject cfg = vm::load(name);
    if (cfg.isEmpty()) return;
    cfg[QStringLiteral("disc")] = path;
    vm::save(name, cfg);
    m_cfg[name] = cfg;
    // Taken out at once while it runs; a new one goes in at the next start
    Live &l = m_live[name];
    if (path.isEmpty() && l.qmp && l.qmp->isReady())
        l.qmp->call(QStringLiteral("eject"), {{"id", "cd0"}, {"force", true}});
    rebuild();
}

// ---- Snapshots -----------------------------------------------------------------------

QVariantList Machines::snapshots(const QString &name) const
{
    QVariantList out;
    const QJsonObject cfg = m_cfg.value(name);
    for (const QJsonValue &v : cfg.value(QLatin1String("snapshots")).toArray()) {
        QVariantMap s = v.toObject().toVariantMap();
        const QString png = vm::dirOf(name) + QStringLiteral("/snapshots/") + s.value(QStringLiteral("tag")).toString() + QStringLiteral(".png");
        s[QStringLiteral("screen")] = QFileInfo::exists(png) ? QUrl::fromLocalFile(png).toString() : (m_sample ? s.value(QStringLiteral("screen")).toString() : QString());
        out << s;
    }
    return out;
}

void Machines::takeSnapshot(const QString &name, const QString &labelIn)
{
    if (m_sample) return;
    QJsonObject cfg = vm::load(name);
    if (cfg.isEmpty()) return;
    const QString tag = QStringLiteral("fx-") + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString label = labelIn.trimmed().isEmpty() ? tr("Snapshot, %1").arg(QLocale().toString(QDateTime::currentDateTime(), QStringLiteral("d MMM, HH:mm"))) : labelIn.trimmed();
    const QString dir = vm::dirOf(name);
    QDir().mkpath(dir + QStringLiteral("/snapshots"));
    auto record = [this, name, tag, label](bool memory, const QString &error) {
        if (!error.isEmpty()) {
            emit done(QStringLiteral("snapshot"), false, tr("The snapshot wasn’t taken: %1").arg(error));
            return;
        }
        QJsonObject c = vm::load(name);
        QJsonArray list = c.value(QLatin1String("snapshots")).toArray();
        list.append(QJsonObject{{"tag", tag}, {"label", label}, {"when", double(now())}, {"memory", memory}});
        c[QStringLiteral("snapshots")] = list;
        vm::save(name, c);
        m_cfg[name] = c;
        rebuild();
        emit snapshotsChanged(name);
        emit done(QStringLiteral("snapshot"), true, tr("Snapshot “%1” taken.").arg(label));
    };
    if (running(name)) {
        // Its screen as it is now, then the whole machine: disk, firmware
        // settings, memory and (in the memory) its security chip's state
        screenshot(name, dir + QStringLiteral("/snapshots/") + tag + QStringLiteral(".png"));
        runJob(name, QStringLiteral("snapshot-save"), {{"tag", tag}, {"vmstate", "disk"}, {"devices", QJsonArray{"disk", "fw-vars"}}},
               [this, name, tag, record](const QString &e) {
                   if (e.isEmpty()) {
                       record(true, QString());
                       return;
                   }
                   // Some devices can't have their state saved (QEMU's clipboard
                   // agent, shared folders): then its disk and firmware settings
                   // only, as they are this moment; going back restarts it
                   qInfo("lockers: snapshot of %s without its memory: %s", qPrintable(name), qPrintable(e));
                   Live &l = m_live[name];
                   if (!l.qmp) {
                       record(false, e);
                       return;
                   }
                   l.qmp->call(QStringLiteral("blockdev-snapshot-internal-sync"), {{"device", "disk"}, {"name", tag}}, [this, name, tag, record](const QJsonValue &, const QString &e2) {
                       Live &l = m_live[name];
                       if (!e2.isEmpty() || !l.qmp) {
                           record(false, e2);
                           return;
                       }
                       l.qmp->call(QStringLiteral("blockdev-snapshot-internal-sync"), {{"device", "fw-vars"}, {"name", tag}},
                                   [this, name, tag, record](const QJsonValue &, const QString &e3) {
                                       // and its security chip's state, as it is now
                                       const QString d = vm::dirOf(name);
                                       if (!e3.isEmpty() || !QFileInfo(d + QStringLiteral("/tpm")).isDir()) {
                                           record(false, e3);
                                           return;
                                       }
                                       run(QStringLiteral("cp"), {QStringLiteral("-a"), d + QStringLiteral("/tpm"), d + QStringLiteral("/snapshots/") + tag + QStringLiteral("-tpm")},
                                           [record](int, const QByteArray &, const QByteArray &) { record(false, QString()); });
                                   });
                   });
               });
        return;
    }
    // Stopped: the disk and firmware settings (qemu-img), the chip's state copied
    run(vm::qemuImg(), {QStringLiteral("snapshot"), QStringLiteral("-c"), tag, dir + QStringLiteral("/disk.qcow2")}, [=, this](int code, const QByteArray &, const QByteArray &err) {
        if (code != 0) { record(false, QString::fromUtf8(err).trimmed()); return; }
        run(vm::qemuImg(), {QStringLiteral("snapshot"), QStringLiteral("-c"), tag, dir + QStringLiteral("/vars.qcow2")}, [=, this](int code2, const QByteArray &, const QByteArray &err2) {
            if (code2 != 0) { record(false, QString::fromUtf8(err2).trimmed()); return; }
            if (QFileInfo(dir + QStringLiteral("/screen.png")).isFile()) QFile::copy(dir + QStringLiteral("/screen.png"), dir + QStringLiteral("/snapshots/") + tag + QStringLiteral(".png"));
            if (QFileInfo(dir + QStringLiteral("/tpm")).isDir()) {
                run(QStringLiteral("cp"), {QStringLiteral("-a"), dir + QStringLiteral("/tpm"), dir + QStringLiteral("/snapshots/") + tag + QStringLiteral("-tpm")},
                    [record](int c3, const QByteArray &, const QByteArray &e3) { record(false, c3 == 0 ? QString() : QString::fromUtf8(e3).trimmed()); });
                return;
            }
            record(false, QString());
        });
    });
}

void Machines::restoreStopped(const QString &name, const QString &tag)
{
    const QString dir = vm::dirOf(name);
    run(vm::qemuImg(), {QStringLiteral("snapshot"), QStringLiteral("-a"), tag, dir + QStringLiteral("/disk.qcow2")}, [=, this](int code, const QByteArray &, const QByteArray &err) {
        if (code != 0) {
            emit done(QStringLiteral("goBack"), false, tr("%1 couldn’t go back: %2").arg(name, QString::fromUtf8(err).trimmed()));
            return;
        }
        run(vm::qemuImg(), {QStringLiteral("snapshot"), QStringLiteral("-a"), tag, dir + QStringLiteral("/vars.qcow2")}, [=, this](int, const QByteArray &, const QByteArray &) {
            const QString chip = dir + QStringLiteral("/snapshots/") + tag + QStringLiteral("-tpm");
            if (QFileInfo(chip).isDir()) {
                QDir(dir + QStringLiteral("/tpm")).removeRecursively();
                run(QStringLiteral("cp"), {QStringLiteral("-a"), chip, dir + QStringLiteral("/tpm")}, [](int, const QByteArray &, const QByteArray &) {});
            }
            emit done(QStringLiteral("goBack"), true, tr("%1 is back as it was. Start it to carry on from there.").arg(name));
        });
    });
}

void Machines::goBack(const QString &name, const QString &tag)
{
    if (m_sample) return;
    QJsonObject cfg = vm::load(name);
    QJsonObject snap;
    for (const QJsonValue &v : cfg.value(QLatin1String("snapshots")).toArray())
        if (v.toObject().value(QLatin1String("tag")).toString() == tag) snap = v.toObject();
    if (snap.isEmpty()) return;
    const bool memory = snap.value(QLatin1String("memory")).toBool();
    const QString label = snap.value(QLatin1String("label")).toString();
    if (memory && running(name)) {
        Live &l = m_live[name];
        if (!l.qmp || !l.qmp->isReady()) {
            emit done(QStringLiteral("goBack"), false, tr("Lockers can’t reach %1 right now.").arg(name));
            return;
        }
        l.qmp->call(QStringLiteral("stop"));
        runJob(name, QStringLiteral("snapshot-load"), {{"tag", tag}, {"vmstate", "disk"}, {"devices", QJsonArray{"disk", "fw-vars"}}}, [this, name, label](const QString &e) {
            Live &l = m_live[name];
            if (l.qmp) l.qmp->call(QStringLiteral("cont"));
            emit done(QStringLiteral("goBack"), e.isEmpty(), e.isEmpty() ? tr("%1 is back at “%2”.").arg(name, label) : tr("%1 couldn’t go back: %2").arg(name, e));
        });
        return;
    }
    if (memory) {
        // Starts from the snapshot (QEMU's -loadvm), once
        cfg[QStringLiteral("loadOnStart")] = tag;
        vm::save(name, cfg);
        m_cfg[name] = cfg;
        start(name);
        emit done(QStringLiteral("goBack"), true, tr("%1 starts again at “%2”.").arg(name, label));
        return;
    }
    if (!running(name)) {
        restoreStopped(name, tag);
        return;
    }
    // Taken while it was stopped: it stops first
    systemctl({QStringLiteral("stop"), unitOf(name)}, [this, name, tag](int, const QString &) {
        QTimer::singleShot(500, this, [this, name, tag] {
            tick();
            restoreStopped(name, tag);
        });
    });
}

void Machines::deleteSnapshot(const QString &name, const QString &tag)
{
    if (m_sample) return;
    const QString dir = vm::dirOf(name);
    auto forget = [this, name, tag, dir](const QString &e) {
        if (!e.isEmpty()) {
            emit done(QStringLiteral("deleteSnapshot"), false, tr("The snapshot wasn’t deleted: %1").arg(e));
            return;
        }
        QFile::remove(dir + QStringLiteral("/snapshots/") + tag + QStringLiteral(".png"));
        QDir(dir + QStringLiteral("/snapshots/") + tag + QStringLiteral("-tpm")).removeRecursively();
        QJsonObject c = vm::load(name);
        QJsonArray keep;
        for (const QJsonValue &v : c.value(QLatin1String("snapshots")).toArray())
            if (v.toObject().value(QLatin1String("tag")).toString() != tag) keep.append(v);
        c[QStringLiteral("snapshots")] = keep;
        vm::save(name, c);
        m_cfg[name] = c;
        rebuild();
        emit snapshotsChanged(name);
        emit done(QStringLiteral("deleteSnapshot"), true, QString());
    };
    if (running(name)) {
        runJob(name, QStringLiteral("snapshot-delete"), {{"tag", tag}, {"devices", QJsonArray{"disk", "fw-vars"}}}, forget);
        return;
    }
    run(vm::qemuImg(), {QStringLiteral("snapshot"), QStringLiteral("-d"), tag, dir + QStringLiteral("/disk.qcow2")}, [=, this](int code, const QByteArray &, const QByteArray &err) {
        run(vm::qemuImg(), {QStringLiteral("snapshot"), QStringLiteral("-d"), tag, dir + QStringLiteral("/vars.qcow2")},
            [forget, code, err](int, const QByteArray &, const QByteArray &) { forget(code == 0 ? QString() : QString::fromUtf8(err).trimmed()); });
    });
}

// ---- Shared folders ------------------------------------------------------------------

QStringList Machines::homeFolders() const
{
    QStringList out;
    for (const QString &d : QDir::home().entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
        if (d != QLatin1String("Virtual machines") && d != QLatin1String("Linux files")) out << d;
    return out;
}
QString Machines::homePath() const { return QDir::homePath(); }

void Machines::addShare(const QString &name, const QString &pathIn, bool readOnly)
{
    if (m_sample) return;
    const QString path = QFileInfo(pathIn).absoluteFilePath();
    QJsonObject cfg = vm::load(name);
    if (cfg.isEmpty() || !QFileInfo(path).isDir()) return;
    QJsonArray shares = cfg.value(QLatin1String("shares")).toArray();
    for (const QJsonValue &v : shares)
        if (v.toObject().value(QLatin1String("path")).toString() == path) return;
    // Never the whole home folder, nor the VMs' own folder
    if (path == QDir::homePath() || path == QStringLiteral("/") || path.startsWith(vm::homeDir())) {
        emit done(QStringLiteral("share"), false, tr("Share a folder inside your home, not the whole home folder."));
        return;
    }
    const QString tag = tagFor(path, shares);
    shares.append(QJsonObject{{"path", path}, {"tag", tag}, {"readOnly", readOnly}});
    cfg[QStringLiteral("shares")] = shares;
    vm::save(name, cfg);
    m_cfg[name] = cfg;
    rebuild();
    const QString inside = cfg.value(QLatin1String("kind")).toString() == QLatin1String("windows")
                               ? tr("In Windows it needs the drivers disc.") : tr("Inside: mount -t virtiofs %1 /mnt/%1").arg(tag);
    if (!running(name)) {
        emit done(QStringLiteral("share"), true, tr("%1 is shared with %2 from its next start. %3").arg(QFileInfo(path).fileName(), name, inside));
        return;
    }
    // While it runs: its own virtiofsd, tied to the VM's unit, then plugged in
    const QString rt = vm::runDir(name), sock = rt + QStringLiteral("/fs-%1.sock").arg(tag);
    QStringList args{QStringLiteral("--user"), QStringLiteral("--collect"), QStringLiteral("--quiet"),
                     QStringLiteral("--unit=zirah-vmfs-%1-%2").arg(name, tag),
                     QStringLiteral("--property=BindsTo=%1").arg(unitOf(name)), QStringLiteral("--property=After=%1").arg(unitOf(name)),
                     QStringLiteral("/usr/libexec/virtiofsd"), QStringLiteral("--socket-path=") + sock, QStringLiteral("--shared-dir=") + path,
                     QStringLiteral("--sandbox=namespace"), QStringLiteral("--cache=auto"), QStringLiteral("--log-level=warn")};
    if (readOnly) args << QStringLiteral("--readonly");
    run(QStringLiteral("systemd-run"), args, [this, name, tag, sock, path, inside](int code, const QByteArray &, const QByteArray &err) {
        if (code != 0) {
            emit done(QStringLiteral("share"), false, tr("It comes in at the next start (%1).").arg(QString::fromUtf8(err).trimmed()));
            return;
        }
        auto *wait = new QTimer(this);
        auto tries = std::make_shared<int>(0);
        connect(wait, &QTimer::timeout, this, [this, wait, tries, name, tag, sock, path, inside] {
            if (!QFileInfo::exists(sock) && ++*tries < 50) return;
            wait->deleteLater();
            Live &l = m_live[name];
            if (!l.qmp || !l.qmp->isReady() || !QFileInfo::exists(sock)) {
                emit done(QStringLiteral("share"), true, tr("%1 comes in at the next start.").arg(QFileInfo(path).fileName()));
                return;
            }
            // Its socket, then the device in the first free slot (hp1..hp4)
            const QJsonObject addr{{"type", "unix"}, {"data", QJsonObject{{"path", sock}}}};
            const QJsonObject backend{{"type", "socket"}, {"data", QJsonObject{{"addr", addr}, {"server", false}}}};
            l.qmp->call(QStringLiteral("chardev-add"), QJsonObject{{"id", QStringLiteral("fs-") + tag}, {"backend", backend}},
                        [this, name, tag, path, inside](const QJsonValue &, const QString &e) {
                            if (!e.isEmpty()) {
                                emit done(QStringLiteral("share"), true, tr("%1 comes in at the next start.").arg(QFileInfo(path).fileName()));
                                return;
                            }
                            tryPlug(name, tag, path, inside, 1);
                        });
        });
        wait->start(100);
    });
}

void Machines::tryPlug(const QString &name, const QString &tag, const QString &path, const QString &inside, int slot)
{
    Live &l = m_live[name];
    if (!l.qmp || slot > 4) {
        emit done(QStringLiteral("share"), true, tr("%1 comes in at the next start.").arg(QFileInfo(path).fileName()));
        return;
    }
    l.qmp->call(QStringLiteral("device_add"),
                {{"driver", "vhost-user-fs-pci"}, {"id", QStringLiteral("share-") + tag}, {"chardev", QStringLiteral("fs-") + tag}, {"tag", tag},
                 {"bus", QStringLiteral("hp%1").arg(slot)}},
                [this, name, tag, path, inside, slot](const QJsonValue &, const QString &e) {
                    if (!e.isEmpty()) {
                        tryPlug(name, tag, path, inside, slot + 1);   // that slot is taken
                        return;
                    }
                    emit done(QStringLiteral("share"), true, tr("%1 is shared with %2. %3").arg(QFileInfo(path).fileName(), name, inside));
                });
}

void Machines::removeShare(const QString &name, const QString &tag)
{
    if (m_sample) return;
    QJsonObject cfg = vm::load(name);
    QJsonArray keep;
    for (const QJsonValue &v : cfg.value(QLatin1String("shares")).toArray())
        if (v.toObject().value(QLatin1String("tag")).toString() != tag) keep.append(v);
    cfg[QStringLiteral("shares")] = keep;
    vm::save(name, cfg);
    m_cfg[name] = cfg;
    rebuild();
    Live &l = m_live[name];
    if (l.qmp && l.qmp->isReady()) l.qmp->call(QStringLiteral("device_del"), {{"id", QStringLiteral("share-") + tag}});
}

// ---- USB devices ---------------------------------------------------------------------

QVariantList Machines::usbDevices() const
{
    QVariantList out;
    // Mounted drives, to say "in use by Files"
    const QString mounts = readText(QStringLiteral("/proc/mounts"), 1 << 20);
    for (const QFileInfo &fi : QDir(QStringLiteral("/sys/bus/usb/devices")).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString d = fi.filePath(), n = fi.fileName();
        if (n.contains(u':') || n.startsWith(QLatin1String("usb"))) continue;
        const QString cls = readText(d + QStringLiteral("/bDeviceClass"));
        if (cls == QLatin1String("09")) continue;   // hubs
        const int bus = readText(d + QStringLiteral("/busnum")).toInt(), dev = readText(d + QStringLiteral("/devnum")).toInt();
        if (!bus || !dev) continue;
        QString product = readText(d + QStringLiteral("/product")), maker = readText(d + QStringLiteral("/manufacturer"));
        QString kind = QStringLiteral("other");
        bool storage = false;
        for (const QFileInfo &itf : QDir(d).entryInfoList({n + QStringLiteral(":*")}, QDir::Dirs | QDir::System)) {
            const QString ic = readText(itf.filePath() + QStringLiteral("/bInterfaceClass"));
            const QString ip = readText(itf.filePath() + QStringLiteral("/bInterfaceProtocol"));
            if (ic == QLatin1String("08")) storage = true;
            if (ic == QLatin1String("03") && ip == QLatin1String("01")) kind = QStringLiteral("keyboard");
            else if (ic == QLatin1String("03") && ip == QLatin1String("02") && kind != QLatin1String("keyboard")) kind = QStringLiteral("mouse");
        }
        if (storage) kind = QStringLiteral("storage");
        const QString low = (product + u' ' + maker).toLower();
        if (low.contains(QLatin1String("security key")) || low.contains(QLatin1String("fido")) || low.contains(QLatin1String("yubikey")) || low.contains(QLatin1String("u2f")))
            kind = QStringLiteral("key");
        bool busy = false;
        if (storage) {
            QDirIterator it(d, {QStringLiteral("sd*")}, QDir::Dirs | QDir::System, QDirIterator::Subdirectories);
            while (it.hasNext() && !busy) {
                const QString blk = QFileInfo(it.next()).fileName();
                if (blk.startsWith(QLatin1String("sd")) && mounts.contains(QStringLiteral("/dev/") + blk)) busy = true;
            }
        }
        const QString path = QStringLiteral("/dev/bus/usb/%1/%2").arg(bus, 3, 10, QLatin1Char('0')).arg(dev, 3, 10, QLatin1Char('0'));
        QString givenTo;
        for (auto it = m_live.constBegin(); it != m_live.constEnd(); ++it)
            if (it->usb.contains(path)) givenTo = it.key();
        if (product.isEmpty()) product = kind == QLatin1String("storage") ? tr("USB drive") : kind == QLatin1String("keyboard") ? tr("Keyboard") : tr("USB device");
        out << QVariantMap{{"path", path}, {"name", product}, {"maker", maker}, {"kind", kind}, {"busy", busy}, {"givenTo", givenTo},
                           {"id", readText(d + QStringLiteral("/idVendor")) + u':' + readText(d + QStringLiteral("/idProduct"))}};
    }
    return out;
}

void Machines::giveUsb(const QString &name, const QString &path)
{
    if (m_sample) return;
    static const QRegularExpression re(QStringLiteral("^/dev/bus/usb/[0-9]{3}/[0-9]{3}$"));
    Live &l = m_live[name];
    if (!re.match(path).hasMatch() || !l.qmp || !l.qmp->isReady()) return;
    // The device is opened by Lockers' small system helper (the person at this
    // computer, on the shell's card: vmusb.cpp), and handed to QEMU
    // The person says Give on the shell's card (a minute), and types their
    // password for a keyboard, mouse or security key: up to five minutes
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.VmUsb"), QStringLiteral("/org/zirah/VmUsb"), QStringLiteral("org.zirah.VmUsb1"), QStringLiteral("OpenFor"));
    m.setArguments({path, name});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 5 * 60 * 1000), this);
    emit done(QStringLiteral("usb-ask"), true, tr("Answer Zirah’s question to give it."));
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, name, path] {
        w->deleteLater();
        QDBusPendingReply<QDBusUnixFileDescriptor> r = *w;
        if (r.isError()) {
            emit done(QStringLiteral("usb"), false, tr("The device wasn’t given: %1").arg(r.error().message()));
            return;
        }
        const int fd = r.value().fileDescriptor();
        Live &l = m_live[name];
        if (!l.qmp) return;
        l.qmp->call(QStringLiteral("add-fd"), {{"opaque", QStringLiteral("usb ") + path}}, [this, name, path](const QJsonValue &v, const QString &e) {
            Live &l = m_live[name];
            if (!e.isEmpty() || !l.qmp) {
                emit done(QStringLiteral("usb"), false, tr("The device wasn’t given: %1").arg(e));
                return;
            }
            const int set = v.toObject().value(QLatin1String("fdset-id")).toInt();
            const QString id = QStringLiteral("usb") + QString(path).remove(QStringLiteral("/dev/bus/usb/")).replace(u'/', u'-');
            l.qmp->call(QStringLiteral("device_add"), {{"driver", "usb-host"}, {"id", id}, {"bus", "xhci.0"}, {"hostdevice", QStringLiteral("/dev/fdset/%1").arg(set)}},
                        [this, name, path, set](const QJsonValue &, const QString &e2) {
                            Live &l = m_live[name];
                            if (!e2.isEmpty()) {
                                if (l.qmp) l.qmp->call(QStringLiteral("remove-fd"), {{"fdset-id", set}});
                                emit done(QStringLiteral("usb"), false, tr("The device wasn’t given: %1").arg(e2));
                                return;
                            }
                            l.usb.insert(path, set);
                            emit usbChanged();
                            rebuild();
                            emit done(QStringLiteral("usb"), true, tr("Given to %1. It comes back when %1 lets go or stops.").arg(name));
                        });
        }, fd);
    });
}

void Machines::takeUsb(const QString &name, const QString &path)
{
    Live &l = m_live[name];
    if (!l.qmp || !l.usb.contains(path)) return;
    const int set = l.usb.take(path);
    const QString id = QStringLiteral("usb") + QString(path).remove(QStringLiteral("/dev/bus/usb/")).replace(u'/', u'-');
    l.qmp->call(QStringLiteral("device_del"), {{"id", id}}, [this, name, set](const QJsonValue &, const QString &) {
        QTimer::singleShot(1500, this, [this, name, set] {
            Live &l = m_live[name];
            if (l.qmp) l.qmp->call(QStringLiteral("remove-fd"), {{"fdset-id", set}});
        });
        emit usbChanged();
        rebuild();
    });
}

// ---- The add-on (QEMU) ---------------------------------------------------------------

void Machines::onUpdatesChanged() { readAddon(); }

void Machines::readAddon()
{
    if (m_sample) return;
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kUpdates), QString::fromLatin1(kUpdatesPath), QString::fromLatin1(kUpdatesIface), QStringLiteral("Addons"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        const bool had = qemu();
        QVariantMap a;
        if (r.isError()) {
            // No add-ons here (a development image: zirah-updated runs only on sealed Zirah)
            a = QVariantMap{{"service", false}, {"state", qemu() ? "on" : "none"}};
        } else {
            a = QVariantMap{{"service", true}, {"state", "none"}};
            for (const QJsonValue &v : QJsonDocument::fromJson(r.value().toUtf8()).array()) {
                const QJsonObject o = v.toObject();
                if (o.value(QLatin1String("name")).toString() != QLatin1String("vm")) continue;
                a = o.toVariantMap();
                a[QStringLiteral("service")] = true;
            }
            a[QStringLiteral("known")] = true;
        }
        a[QStringLiteral("asking")] = m_asking;
        if (qemu() && a.value(QStringLiteral("state")).toString() != QLatin1String("removing")) a[QStringLiteral("state")] = QStringLiteral("on");
        m_addon = a;
        emit addonChanged();
        if (!had && qemu()) emit done(QStringLiteral("addon"), true, tr("QEMU is here. Virtual machines are ready."));
    });
}

void Machines::refreshAddon() { readAddon(); }

void Machines::getQemu()
{
    if (m_sample || m_asking) return;
    m_asking = true;
    m_addon[QStringLiteral("asking")] = true;
    m_addon.remove(QStringLiteral("error"));
    emit addonChanged();
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kUpdates), QString::fromLatin1(kUpdatesPath), QString::fromLatin1(kUpdatesIface), QStringLiteral("InstallAddon"));
    m.setArguments({QStringLiteral("vm")});
    // An administrator's password first (polkit, through the shell's agent);
    // the service gives up on a slow password before we do (passwordwait.h)
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        m_asking = false;
        QDBusPendingReply<> r = *w;
        if (r.isError()) {
            m_addon[QStringLiteral("asking")] = false;
            const QString e = r.error().name() == QLatin1String("org.freedesktop.DBus.Error.AccessDenied") || r.error().message().contains(QLatin1String("uthoriz"))
                                  ? tr("Getting QEMU needs an administrator’s password.") : r.error().message();
            m_addon[QStringLiteral("error")] = e;
            emit addonChanged();
            emit done(QStringLiteral("addon"), false, e);
            return;
        }
        readAddon();
    });
}

// ---- Making a VM ---------------------------------------------------------------------

QVariantMap Machines::probe(const QString &path) const
{
    if (m_sample) {
        for (const QVariant &d : m_discs)
            if (d.toMap().value(QStringLiteral("path")).toString() == path) return d.toMap();
        return {};
    }
    QVariantMap m = vm::probeDisc(path).toVariantMap();
    m[QStringLiteral("archWords")] = vm::archWords(m.value(QStringLiteral("arch")).toString());
    return m;
}

QString Machines::suggestName(const QString &os, const QString &kind) const
{
    QString base = kind == QLatin1String("windows") ? QStringLiteral("win11") : kind == QLatin1String("zirah") ? QStringLiteral("zirah-try") : QString();
    if (base.isEmpty()) {
        base = os.section(u' ', 0, 0).toLower();
        base.remove(QRegularExpression(QStringLiteral("[^a-z0-9-]")));
        if (base.isEmpty()) base = QStringLiteral("vm");
        if (os.toLower().contains(QLatin1String("desktop"))) base += QStringLiteral("-desk");
    }
    QString name = base;
    for (int n = 2; m_cfg.contains(name) || QFileInfo::exists(vm::dirOf(name)); ++n) name = base + u'-' + QString::number(n);
    return name;
}

QString Machines::problemWith(const QVariantMap &spec) const
{
    const QString name = spec.value(QStringLiteral("name")).toString().trimmed();
    const QString source = spec.value(QStringLiteral("source")).toString();
    if (name.isEmpty()) return tr("Give it a name.");
    if (!vm::validName(name)) return tr("Names use small letters, digits and dashes (like win11 or ubuntu-desk).");
    if (m_cfg.contains(name) || (!m_sample && QFileInfo::exists(vm::dirOf(name)))) return tr("There’s a virtual machine called %1 already.").arg(name);
    if (source == QLatin1String("disc") || source == QLatin1String("windows")) {
        const QString disc = spec.value(QStringLiteral("disc")).toString();
        if (disc.isEmpty()) return source == QLatin1String("windows") ? tr("Choose the Windows 11 disc image you downloaded.") : tr("Choose a disc image.");
        if (!m_sample && !QFileInfo(disc).isFile()) return tr("That disc image isn’t there.");
    }
    if (source == QLatin1String("zirah") && spec.value(QStringLiteral("image")).toString().isEmpty()) return tr("Choose a Zirah image.");
    if (source == QLatin1String("ready") && spec.value(QStringLiteral("password")).toString().size() < 6) return tr("Choose a password for your account inside (6 characters or more).");
    const QString arch = spec.value(QStringLiteral("arch")).toString();
    if (!arch.isEmpty() && arch != vm::hostArch())
        return tr("It’s made for %1 chips. Virtual machines for other chips come later, as a second add-on.").arg(vm::archWords(arch));
    if (spec.value(QStringLiteral("memoryMB")).toDouble() * 1048576.0 > hostMemory() - 1.5 * 1073741824.0) return tr("Leave at least 1.5 GB of memory for Zirah.");
    const double disk = spec.value(QStringLiteral("diskGB")).toDouble() * 1073741824.0;
    if (disk < 4.0 * 1073741824.0) return tr("Give it at least 4 GB of disk.");
    return {};
}

void Machines::setMaking(const QString &name, const QString &step, const QString &text, double progress, const QString &error)
{
    m_making = QVariantMap{{"name", name}, {"step", step}, {"text", text}, {"progress", progress}, {"error", error}};
    emit makingChanged();
}

void Machines::dismissMaking()
{
    m_making.clear();
    emit makingChanged();
}

void Machines::create(const QVariantMap &specIn)
{
    if (m_sample) return;
    QVariantMap spec = specIn;
    const QString name = spec.value(QStringLiteral("name")).toString().trimmed();
    if (lockers::noInstalls()) { setMaking(name, QStringLiteral("failed"), QString(), -1, lockers::noInstallsText()); return; }   // (src/lend)
    if (const QString p = problemWith(spec); !p.isEmpty()) {
        setMaking(name, QStringLiteral("failed"), QString(), -1, p);
        return;
    }
    if (!qemu()) {
        setMaking(name, QStringLiteral("failed"), QString(), -1, tr("QEMU isn’t on this computer yet."));
        return;
    }
    const QString source = spec.value(QStringLiteral("source")).toString();
    const QString kind = source == QLatin1String("windows") ? QStringLiteral("windows") : spec.value(QStringLiteral("kind"), QStringLiteral("linux")).toString();
    const bool windows = kind == QLatin1String("windows");
    const QString arch = vm::hostArch();
    const auto fw = vm::firmware(arch, windows);
    if (!fw) {
        setMaking(name, QStringLiteral("failed"), QString(), -1, tr("The UEFI firmware isn’t on this computer (it comes with the add-on)."));
        return;
    }
    const QString dir = vm::dirOf(name);
    if (!QDir().mkpath(dir)) {
        setMaking(name, QStringLiteral("failed"), QString(), -1, tr("Its folder couldn’t be made."));
        return;
    }
    ::chmod(vm::homeDir().toLocal8Bit().constData(), 0700);
    ::chmod(dir.toLocal8Bit().constData(), 0700);
    spec[QStringLiteral("kind")] = kind;
    spec[QStringLiteral("arch")] = arch;
    setMaking(name, QStringLiteral("firmware"), tr("Setting up its firmware…"), -1);
    // Its firmware settings: the template, as qcow2 (so snapshots take them too)
    run(vm::qemuImg(), {QStringLiteral("convert"), QStringLiteral("-f"), fw->varsFormat, QStringLiteral("-O"), QStringLiteral("qcow2"), fw->vars, dir + QStringLiteral("/vars.qcow2")},
        [this, spec, name](int code, const QByteArray &, const QByteArray &err) {
            if (code != 0) {
                setMaking(name, QStringLiteral("failed"), QString(), -1, QString::fromUtf8(err).trimmed());
                QDir(vm::dirOf(name)).removeRecursively();
                return;
            }
            makeDisk(spec, name);
        });
}

void Machines::makeDisk(const QVariantMap &spec, const QString &name)
{
    const QString dir = vm::dirOf(name), source = spec.value(QStringLiteral("source")).toString();
    const QString disk = dir + QStringLiteral("/disk.qcow2");
    const QString size = QString::number(spec.value(QStringLiteral("diskGB")).toInt()) + u'G';
    auto failed = [this, name](const QString &why) {
        setMaking(name, QStringLiteral("failed"), QString(), -1, why);
        QDir(vm::dirOf(name)).removeRecursively();
    };
    // A copy of an image (Zirah's, or a downloaded ready-made one), made
    // into a growing disk, then made as big as asked
    auto convert = [this, name, disk, size, spec, failed](const QString &from, const QString &fmt, bool removeAfter) {
        setMaking(name, QStringLiteral("convert"), tr("Making its disk…"), 0);
        auto *p = new QProcess(this);
        QStringList args{QStringLiteral("convert"), QStringLiteral("-p"), QStringLiteral("-O"), QStringLiteral("qcow2")};
        if (!fmt.isEmpty()) args << QStringLiteral("-f") << fmt;
        args << from << disk;
        connect(p, &QProcess::readyReadStandardOutput, this, [this, p, name] {
            static const QRegularExpression re(QStringLiteral("\\(([0-9.]+)/100%\\)"));
            const QString out = QString::fromUtf8(p->readAllStandardOutput());
            QRegularExpressionMatchIterator it = re.globalMatch(out);
            double last = -1;
            while (it.hasNext()) last = it.next().captured(1).toDouble();
            if (last >= 0) setMaking(name, QStringLiteral("convert"), tr("Making its disk…"), last / 100.0);
        });
        connect(p, &QProcess::finished, this, [=, this](int code, QProcess::ExitStatus) {
            p->deleteLater();
            if (removeAfter) QFile::remove(from);
            if (code != 0) {
                failed(QString::fromUtf8(p->readAllStandardError()).trimmed());
                return;
            }
            // Only ever grown
            run(vm::qemuImg(), {QStringLiteral("info"), QStringLiteral("--output=json"), disk}, [=, this](int, const QByteArray &out, const QByteArray &) {
                const double have = QJsonDocument::fromJson(out).object().value(QLatin1String("virtual-size")).toDouble();
                if (have >= spec.value(QStringLiteral("diskGB")).toDouble() * 1073741824.0) {
                    finishMaking(spec, name);
                    return;
                }
                run(vm::qemuImg(), {QStringLiteral("resize"), disk, size}, [=, this](int, const QByteArray &, const QByteArray &) { finishMaking(spec, name); });
            });
        });
        p->start(vm::qemuImg(), args);
    };

    if (source == QLatin1String("zirah")) {
        convert(spec.value(QStringLiteral("image")).toString(), QString(), false);
        return;
    }
    if (source == QLatin1String("ready")) {
        QVariantMap img;
        for (const QVariant &v : readyMade())
            if (v.toMap().value(QStringLiteral("key")).toString() == spec.value(QStringLiteral("ready")).toString()) img = v.toMap();
        if (img.isEmpty()) { failed(tr("Lockers doesn’t know that system.")); return; }
        // Its first start: your account inside (cloud-init's NoCloud seed)
        QDir().mkpath(vm::dirOf(name) + QStringLiteral("/seed"));
        QFile meta(vm::dirOf(name) + QStringLiteral("/seed/meta-data"));
        if (meta.open(QIODevice::WriteOnly)) meta.write(QStringLiteral("instance-id: %1\nlocal-hostname: %1\n").arg(name).toUtf8());
        const QString user = spec.value(QStringLiteral("user")).toString().isEmpty() ? qEnvironmentVariable("USER", QStringLiteral("alex")) : spec.value(QStringLiteral("user")).toString();
        // The password, hashed (SHA-512 crypt), never kept as typed
        QByteArray salt = "$6$";
        static const char *chars = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789./";
        for (int i = 0; i < 16; ++i) salt += chars[QRandomGenerator::system()->bounded(64)];
        crypt_data cd{};
        const char *hash = crypt_r(spec.value(QStringLiteral("password")).toString().toUtf8().constData(), salt.constData(), &cd);
        QFile ud(vm::dirOf(name) + QStringLiteral("/seed/user-data"));
        if (!hash || !ud.open(QIODevice::WriteOnly)) { failed(tr("Its first-start settings couldn’t be written.")); return; }
        ud.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        ud.write(QStringLiteral("#cloud-config\nhostname: %1\nusers:\n  - name: %2\n    groups: [sudo, adm]\n    shell: /bin/bash\n"
                                "    sudo: \"ALL=(ALL) ALL\"\n    lock_passwd: false\n    passwd: \"%3\"\nssh_pwauth: false\n")
                     .arg(name, user, QString::fromLatin1(hash)).toUtf8());
        ud.close();
        const QString part = vm::dirOf(name) + QStringLiteral("/download.part");
        setMaking(name, QStringLiteral("download"), tr("Downloading %1…").arg(img.value(QStringLiteral("os")).toString()), 0);
        download(img.value(QStringLiteral("url")).toString(), part, [convert, part, failed](const QString &e) {
            if (!e.isEmpty()) { failed(e); return; }
            convert(part, QStringLiteral("qcow2"), true);
        });
        return;
    }
    // From a disc: an empty disk that grows as it fills
    setMaking(name, QStringLiteral("disk"), tr("Making its disk…"), -1);
    run(vm::qemuImg(), {QStringLiteral("create"), QStringLiteral("-q"), QStringLiteral("-f"), QStringLiteral("qcow2"), disk, size},
        [this, spec, name, failed](int code, const QByteArray &, const QByteArray &err) {
            if (code != 0) { failed(QString::fromUtf8(err).trimmed()); return; }
            finishMaking(spec, name);
        });
}

void Machines::download(const QString &url, const QString &to, std::function<void(const QString &)> done)
{
    auto *file = new QFile(to, this);
    if (!file->open(QIODevice::WriteOnly)) {
        delete file;
        done(tr("The download couldn’t be saved."));
        return;
    }
    QNetworkRequest req{QUrl(url)};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *r = m_net.get(req);
    m_download = r;
    const QString name = m_making.value(QStringLiteral("name")).toString(), text = m_making.value(QStringLiteral("text")).toString();
    connect(r, &QNetworkReply::readyRead, this, [r, file] { file->write(r->readAll()); });
    connect(r, &QNetworkReply::downloadProgress, this, [this, name, text](qint64 got, qint64 total) {
        setMaking(name, QStringLiteral("download"), text, total > 0 ? double(got) / double(total) : -1);
    });
    connect(r, &QNetworkReply::finished, this, [r, file, done] {
        file->write(r->readAll());
        file->close();
        file->deleteLater();
        r->deleteLater();
        if (r->error() != QNetworkReply::NoError) {
            QFile::remove(file->fileName());
            done(r->error() == QNetworkReply::OperationCanceledError ? QObject::tr("The download was stopped.") : r->errorString());
            return;
        }
        done(QString());
    });
}

void Machines::finishMaking(const QVariantMap &spec, const QString &name)
{
    const QString source = spec.value(QStringLiteral("source")).toString(), kind = spec.value(QStringLiteral("kind")).toString();
    const bool windows = kind == QLatin1String("windows");
    QJsonObject cfg{{"name", name},
                    {"os", spec.value(QStringLiteral("os")).toString()},
                    {"kind", kind},
                    {"arch", spec.value(QStringLiteral("arch")).toString()},
                    {"source", source},
                    {"cores", spec.value(QStringLiteral("cores")).toInt()},
                    {"memoryMB", spec.value(QStringLiteral("memoryMB")).toInt()},
                    {"diskGB", spec.value(QStringLiteral("diskGB")).toInt()},
                    {"secureBoot", windows},
                    {"tpm", windows},
                    {"network", spec.value(QStringLiteral("network")).toString() == QLatin1String("none") ? "none" : "online"},
                    {"disc", source == QLatin1String("disc") || windows ? spec.value(QStringLiteral("disc")).toString() : QString()},
                    {"shares", QJsonArray()},
                    {"sound", true},
                    // Windows has no clipboard agent until the drivers disc
                    // (and QEMU's agent keeps a snapshot from saving memory)
                    {"clipboard", !windows},
                    {"created", double(now())},
                    {"snapshots", QJsonArray()}};
    if (source == QLatin1String("ready")) cfg[QStringLiteral("ready")] = spec.value(QStringLiteral("ready")).toString();
    if (windows) {
        QDir().mkpath(vm::dirOf(name) + QStringLiteral("/tpm"));
        ::chmod((vm::dirOf(name) + QStringLiteral("/tpm")).toLocal8Bit().constData(), 0700);
    }
    vm::save(name, cfg);
    setMaking(name, QStringLiteral("done"), tr("%1 is ready.").arg(name), 1);
    scan();
    emit made(name);
    if (spec.value(QStringLiteral("startNow")).toBool()) {
        start(name);
        QTimer::singleShot(1500, this, [this, name] { openWindow(name); });
    }
    QTimer::singleShot(4000, this, &Machines::dismissMaking);
}

// ---- Disc images ---------------------------------------------------------------------

void Machines::refreshDiscs()
{
    if (m_sample) return;
    QVariantList out;
    QSet<QString> seen;
    const QStringList folders{QDir::homePath() + QStringLiteral("/Downloads"), vm::homeDir() + QStringLiteral("/Disc images"),
                              QDir::homePath() + QStringLiteral("/Documents"), QDir::homePath()};
    for (const QString &f : folders) {
        for (const QFileInfo &fi : QDir(f).entryInfoList({QStringLiteral("*.iso"), QStringLiteral("*.ISO"), QStringLiteral("*zirah*.raw"), QStringLiteral("*zirah*.img")},
                                                       QDir::Files, QDir::Time)) {
            if (seen.contains(fi.absoluteFilePath())) continue;
            seen.insert(fi.absoluteFilePath());
            QVariantMap d = probe(fi.absoluteFilePath());
            QStringList usedBy;
            for (auto it = m_cfg.constBegin(); it != m_cfg.constEnd(); ++it)
                if (it->value(QLatin1String("disc")).toString() == fi.absoluteFilePath()) usedBy << it.key();
            d[QStringLiteral("usedBy")] = usedBy;
            out << d;
        }
    }
    m_discs = out;
    emit discsChanged();
}

// ---- Words ---------------------------------------------------------------------------

QString Machines::niceSize(double bytes) const
{
    if (bytes >= 1073741824.0) return QLocale().toString(bytes / 1073741824.0, 'f', bytes >= 10 * 1073741824.0 ? 0 : 1) + QStringLiteral(" GB");
    if (bytes >= 1048576.0) return QLocale().toString(bytes / 1048576.0, 'f', 0) + QStringLiteral(" MB");
    return QLocale().toString(qMax(0.0, bytes / 1024.0), 'f', 0) + QStringLiteral(" KB");
}

QString Machines::since(double secs) const
{
    if (secs < 90) return tr("a minute");
    if (secs < 3600) return tr("%1 minutes").arg(int(secs / 60));
    if (secs < 5400) return tr("an hour");
    if (secs < 86400) return tr("%1 hours").arg(int(secs / 3600));
    if (secs < 172800) return tr("a day");
    return tr("%1 days").arg(int(secs / 86400));
}

void Machines::setWatching(bool on)
{
    if (m_watching == on) return;
    m_watching = on;
    emit watchingChanged();
}
}   // namespace lockers
