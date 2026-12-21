// zirah-box-devices: puts debug probes, JTAG cables, programmers, logic
// analysers and USB serial ports into the person's Linux boxes (Lockers)
// that have the "USB and serial devices" switch on, while they're plugged in,
// also when they're plugged in after the box started; and takes them out
// again when they're unplugged or the switch goes off.
//
// Runs as the person (user unit zirah-box-devices.service, started by its
// path unit while ~/.config/zirah/lockers/box-devices.json exists: Lockers
// writes the boxes with the switch on there). No root: the person can open
// these device files already (70-zirah-devboards.rules gives the person at
// the computer access, while /etc/zirah/devboards exists), and each one is
// put into the box at the same path with nsbind (see nsbind.h). So a box gets
// only devices its person could open, and only these kinds: never keyboards,
// mice, security keys, cameras, drives or anything else.
//
// What it passes:
//   - USB devices udev marked ZIRAH_BOX_DEVICE (/dev/bus/usb/BBB/DDD, for
//     libusb: openocd, Vivado's hw_server, Quartus' jtagd, sigrok, dfu-util…);
//   - USB serial ports (/dev/ttyUSB*, /dev/ttyACM*) with their
//     /dev/serial/by-id links;
//   - the hidraw node of a listed CMSIS-DAP v1 probe, after checking again
//     that udev doesn't call it a security key, keyboard, mouse or keys;
//   - and only devices USB control (USBGuard) allowed: "authorized" is 1.
// A bind whose host file is gone (unplugged) is taken out at once: left in
// place it would open whatever device later gets the same numbers.
//
// `zirah-box-devices --x11 BOX` (zirah-box-x11 runs it) does one more
// thing the same way: it puts Zirah's X server for boxes
// (/usr/libexec/zirah/xwayland-satellite, or for a box whose glibc is 2.34
// to 2.38 its copy built on Rocky Linux 9, xwayland-satellite-el9) into that
// box, read only, for "Apps that need X11".
//
// It follows udev's events (netlink), Podman's (a box that starts), the
// switch file, and looks again every 30 seconds. It tells Lockers what it
// did in $XDG_RUNTIME_DIR/zirah-lockers/box-devices.json. A Xilinx Platform
// Cable that still needs its firmware gets it from inside a box (the box's
// own fxload and Vivado's file, run as the person), never on the host.
#include "nsbind.h"
#include "unixhttp.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QSet>
#include <QSocketNotifier>
#include <QTimer>
#include <QUrl>

#include <cstdio>
#include <cstring>
#include <linux/netlink.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

using namespace lockers;

namespace
{
const QString kApi = QStringLiteral("/v5.0.0/libpod");
const QString kFlag = QStringLiteral("/etc/zirah/devboards");

QString runtimeDir()
{
    QString r = qEnvironmentVariable("XDG_RUNTIME_DIR");
    return r.isEmpty() ? QStringLiteral("/run/user/") + QString::number(getuid()) : r;
}
QString configFile() { return QDir::homePath() + QStringLiteral("/.config/zirah/lockers/box-devices.json"); }
QString stateFile() { return runtimeDir() + QStringLiteral("/zirah-lockers/box-devices.json"); }

QByteArray readSmall(const QString &path)
{
    QFile f(path);
    // sysfs and /run/udev files: read whole (QFile::atEnd lies on sysfs)
    return f.open(QIODevice::ReadOnly) ? f.read(65536).trimmed() : QByteArray();
}

struct Udev
{
    QHash<QString, QString> env;   // E: properties
    QStringList links;             // S: links under /dev
};
Udev udevData(const QString &devNumbers)
{
    Udev u;
    QFile f(QStringLiteral("/run/udev/data/c") + devNumbers);
    if (!f.open(QIODevice::ReadOnly)) return u;
    for (const QByteArray &l : f.read(65536).split('\n')) {
        if (l.startsWith("E:")) {
            const int eq = l.indexOf('=');
            if (eq > 2) u.env.insert(QString::fromUtf8(l.mid(2, eq - 2)), QString::fromUtf8(l.mid(eq + 1)));
        } else if (l.startsWith("S:")) {
            u.links << QString::fromUtf8(l.mid(2));
        }
    }
    return u;
}
Udev udevOf(const QString &sysDir)
{
    const QString numbers = QString::fromLatin1(readSmall(sysDir + QStringLiteral("/dev")));
    return numbers.isEmpty() ? Udev{} : udevData(numbers);
}
QString devName(const QString &sysDir)
{
    for (const QByteArray &l : readSmall(sysDir + QStringLiteral("/uevent")).split('\n'))
        if (l.startsWith("DEVNAME=")) return QString::fromUtf8(l.mid(8));
    return {};
}
// The USB device a tty or hidraw sits on: up from its sysfs folder to the one with busnum
QString usbDeviceOf(const QString &sysDir)
{
    QString d = QFileInfo(sysDir + QStringLiteral("/device")).canonicalFilePath();
    for (int i = 0; i < 8 && d.startsWith(QLatin1String("/sys/devices/")); ++i) {
        if (QFile::exists(d + QStringLiteral("/busnum")) && QFile::exists(d + QStringLiteral("/idVendor"))) return d;
        d = QFileInfo(d).path();
    }
    return {};
}

struct Node
{
    QString path;
    dev_t rdev = 0;
};
struct Device
{
    QString sys;                  // its sysfs folder (/sys/devices/…/1-2)
    QString name, maker, kind, vidpid;
    bool authorized = false;
    QList<Node> nodes;
    QList<QPair<QString, QString>> links;   // /dev/serial/by-id/… → ../../ttyUSB0
    QString note;                 // why something of it isn't passed
};

bool nodeOf(const QString &path, Node *n)
{
    struct stat st {};
    if (lstat(path.toLocal8Bit().constData(), &st) != 0 || !S_ISCHR(st.st_mode)) return false;
    n->path = path;
    n->rdev = st.st_rdev;
    return true;
}
}   // namespace

class Agent : public QObject
{
    Q_OBJECT
  public:
    Agent()
    {
        m_debounce.setSingleShot(true);
        m_debounce.setInterval(250);
        connect(&m_debounce, &QTimer::timeout, this, &Agent::sync);
        m_every.setInterval(30000);
        connect(&m_every, &QTimer::timeout, this, &Agent::sync);
        m_every.start();
        // The switch file (and its folder, since editors replace files)
        QDir().mkpath(QFileInfo(configFile()).path());
        m_watch.addPath(QFileInfo(configFile()).path());
        if (QFile::exists(configFile())) m_watch.addPath(configFile());
        m_watch.addPath(QStringLiteral("/etc/zirah"));
        auto changed = [this] {
            if (QFile::exists(configFile()) && !m_watch.files().contains(configFile())) m_watch.addPath(configFile());
            later();
        };
        connect(&m_watch, &QFileSystemWatcher::fileChanged, this, changed);
        connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, changed);
        openUevents();
        followPodman();
        sync();
    }

  private:
    void later() { m_debounce.start(); }

    // ---- udev's events (after its rules ran: the person's access is set by then)
    void openUevents()
    {
        const int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT);
        if (fd < 0) return;
        sockaddr_nl a {};
        a.nl_family = AF_NETLINK;
        a.nl_groups = 2;   // udev's own group: events after its rules
        if (bind(fd, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0) { close(fd); return; }
        auto *n = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(n, &QSocketNotifier::activated, this, [this, fd] {
            char buf[8192];
            ssize_t len;
            while ((len = recv(fd, buf, sizeof buf, 0)) > 0) {
                const QByteArray msg(buf, int(len));
                // Only the kinds this passes (a cheap look: properties are NUL-separated)
                if (msg.contains(QByteArrayLiteral("SUBSYSTEM=usb\0")) || msg.contains(QByteArrayLiteral("SUBSYSTEM=tty\0"))
                    || msg.contains(QByteArrayLiteral("SUBSYSTEM=hidraw\0")))
                    later();
            }
        });
    }

    // ---- Podman's events: a box that starts gets its devices
    void followPodman()
    {
        auto *h = new UnixHttp(runtimeDir() + QStringLiteral("/podman/podman.sock"), this);
        connect(h, &UnixHttp::line, this, [this](const QByteArray &line) {
            const QJsonObject e = QJsonDocument::fromJson(line).object();
            const QString status = e.value(QLatin1String("Status")).toString(e.value(QLatin1String("status")).toString());
            if (e.value(QLatin1String("Type")).toString() == QLatin1String("container")
                && (status == QLatin1String("start") || status == QLatin1String("restart") || status == QLatin1String("init")))
                later();
        });
        auto again = [this] { QTimer::singleShot(5000, this, &Agent::followPodman); };
        connect(h, &UnixHttp::finished, this, again);
        connect(h, &UnixHttp::failed, this, again);
        const QString filters = QString::fromUtf8(QUrl::toPercentEncoding(QStringLiteral("{\"type\":[\"container\"]}")));
        h->get(kApi + QStringLiteral("/events?stream=true&filters=") + filters);
    }

    // ---- what is plugged in
    QList<Device> scan()
    {
        QHash<QString, Device> bySys;
        auto deviceAt = [&bySys](const QString &usbDir) -> Device & {
            Device &d = bySys[usbDir];
            if (d.sys.isEmpty()) {
                d.sys = usbDir;
                d.vidpid = QString::fromLatin1(readSmall(usbDir + QStringLiteral("/idVendor")) + ':' + readSmall(usbDir + QStringLiteral("/idProduct")));
                d.authorized = readSmall(usbDir + QStringLiteral("/authorized")) == "1";
                const Udev u = udevOf(usbDir);
                d.name = QString::fromUtf8(readSmall(usbDir + QStringLiteral("/product")));
                if (d.name.isEmpty()) d.name = u.env.value(QStringLiteral("ID_MODEL_FROM_DATABASE"));
                d.maker = QString::fromUtf8(readSmall(usbDir + QStringLiteral("/manufacturer")));
                if (d.maker.isEmpty()) d.maker = u.env.value(QStringLiteral("ID_VENDOR_FROM_DATABASE"));
            }
            return d;
        };
        // USB devices udev marked (only real USB devices: their names have no ':')
        for (const QFileInfo &fi : QDir(QStringLiteral("/sys/bus/usb/devices")).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (fi.fileName().contains(u':')) continue;
            const QString dir = fi.canonicalFilePath();
            const Udev u = udevOf(dir);
            const QString kind = u.env.value(QStringLiteral("ZIRAH_BOX_DEVICE"));
            if (kind.isEmpty()) continue;
            Device &d = deviceAt(dir);
            d.kind = kind;
            Node n;
            const QString name = devName(dir);
            if (d.authorized && !name.isEmpty() && !name.contains(QLatin1String("..")) && nodeOf(QStringLiteral("/dev/") + name, &n)) d.nodes << n;
        }
        // Serial ports
        for (const QFileInfo &fi : QDir(QStringLiteral("/sys/class/tty")).entryInfoList({QStringLiteral("ttyUSB*"), QStringLiteral("ttyACM*")}, QDir::AllEntries | QDir::System)) {
            const QString dir = fi.absoluteFilePath();
            const Udev u = udevOf(dir);
            if (u.env.value(QStringLiteral("ZIRAH_BOX_DEVICE")) != QLatin1String("serial")) continue;
            const QString usb = usbDeviceOf(dir);
            if (usb.isEmpty()) continue;
            Device &d = deviceAt(usb);
            if (d.kind.isEmpty()) d.kind = QStringLiteral("serial");
            Node n;
            if (!d.authorized || !nodeOf(QStringLiteral("/dev/") + fi.fileName(), &n)) continue;
            d.nodes << n;
            for (const QString &l : u.links)
                if (l.startsWith(QLatin1String("serial/by-id/")) && !l.contains(QLatin1String("..")) && !l.mid(13).contains(u'/'))
                    d.links << qMakePair(QStringLiteral("/dev/") + l, QStringLiteral("../../") + fi.fileName());
        }
        // CMSIS-DAP v1 probes' hidraw nodes, checked again here
        for (const QFileInfo &fi : QDir(QStringLiteral("/sys/class/hidraw")).entryInfoList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot)) {
            const QString dir = fi.absoluteFilePath();
            const Udev u = udevOf(dir);
            if (u.env.value(QStringLiteral("ZIRAH_BOX_DEVICE")) != QLatin1String("probe-hid")) continue;
            const QString usb = usbDeviceOf(dir);
            if (usb.isEmpty()) continue;
            Device &d = deviceAt(usb);
            if (d.kind.isEmpty()) d.kind = QStringLiteral("probe");
            QString why = refusedHid(dir, u);
            if (!why.isEmpty()) { d.note = why; continue; }
            Node n;
            if (d.authorized && nodeOf(QStringLiteral("/dev/") + fi.fileName(), &n)) d.nodes << n;
        }
        QList<Device> out = bySys.values();
        std::sort(out.begin(), out.end(), [](const Device &a, const Device &b) { return a.sys < b.sys; });
        return out;
    }

    // A hidraw node never goes into a box if udev calls it a security key,
    // keyboard, mouse or keys, or if its HID device is also any input device
    // at all (keyboard, mouse, tablet, touchscreen, game controller…): a
    // CMSIS-DAP probe's HID part is the vendor's own and makes no input device
    static QString refusedHid(const QString &hidrawDir, const Udev &own)
    {
        static const QStringList never{QStringLiteral("ID_SECURITY_TOKEN"), QStringLiteral("ID_FIDO_TOKEN"), QStringLiteral("ID_INPUT"),
                                       QStringLiteral("ID_INPUT_KEYBOARD"), QStringLiteral("ID_INPUT_MOUSE"), QStringLiteral("ID_INPUT_KEY")};
        auto bad = [](const QHash<QString, QString> &env) {
            for (const QString &k : never)
                if (env.value(k) == QLatin1String("1")) return true;
            return false;
        };
        if (bad(own.env)) return QStringLiteral("Its HID part is a security key or input device, so it stays out");
        const QString hid = QFileInfo(hidrawDir + QStringLiteral("/device")).canonicalFilePath();
        if (hid.isEmpty()) return QStringLiteral("Its HID part can't be checked, so it stays out");
        if (!QDir(hid + QStringLiteral("/input")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty())
            return QStringLiteral("Its HID part types, points or plays, so it stays out");
        return {};
    }

    // ---- the boxes, and what each should have
    void sync()
    {
        if (m_syncing) { m_again = true; return; }
        m_syncing = true;
        auto *h = new UnixHttp(runtimeDir() + QStringLiteral("/podman/podman.sock"), this);
        connect(h, &UnixHttp::finished, this, [this](int status, const QByteArray &body) {
            apply(status == 200 ? QJsonDocument::fromJson(body).array() : QJsonArray(), status == 200);
        });
        connect(h, &UnixHttp::failed, this, [this](const QString &) { apply({}, false); });
        h->get(kApi + QStringLiteral("/containers/json?all=true"));
    }

    void apply(const QJsonArray &containers, bool podmanOk)
    {
        const QJsonObject cfg = QJsonDocument::fromJson(readSmall(configFile())).object();
        QSet<QString> on;
        for (const QJsonValue &v : cfg.value(QLatin1String("boxes")).toArray()) on.insert(v.toString());
        const bool configGone = !QFile::exists(configFile());
        const bool flag = QFile::exists(kFlag);
        const QList<Device> devices = scan();
        // What goes into a box with the switch on
        QList<Node> wanted;
        QList<QPair<QString, QString>> wantedLinks;
        if (flag)
            for (const Device &d : devices) {
                wanted << d.nodes;
                wantedLinks << d.links;
            }
        QJsonObject boxesOut;
        QHash<QString, QStringList> passedTo;   // node → boxes
        int leftMounted = 0;
        for (const QJsonValue &cv : containers) {
            const QJsonObject c = cv.toObject();
            const QJsonObject labels = c.value(QLatin1String("Labels")).toObject();
            if (labels.value(QLatin1String("org.zirah.box")).toString() != QLatin1String("1")) continue;
            const QString name = c.value(QLatin1String("Names")).toArray().first().toString();
            const bool running = c.value(QLatin1String("State")).toString() == QLatin1String("running");
            const pid_t pid = pid_t(c.value(QLatin1String("Pid")).toInteger());
            QJsonObject bo{{"switch", on.contains(name)}, {"running", running}};
            if (!running || pid <= 1) { boxesOut.insert(name, bo); continue; }
            // The box's conmon (its first process' parent) is in Podman's own namespaces
            pid_t conmon = 0;
            for (const QByteArray &l : readSmall(QStringLiteral("/proc/%1/status").arg(pid)).split('\n'))
                if (l.startsWith("PPid:")) conmon = pid_t(l.mid(5).trimmed().toInt());
            bool ok = false;
            const auto mounts = nsbind::managedMounts(pid, &ok);
            const bool want = on.contains(name);
            std::vector<nsbind::Op> ops;
            QSet<QString> keep;
            for (const auto &m : mounts) {
                const QString path = QString::fromStdString(m.path);
                bool stays = false;
                if (want && !m.deleted)
                    for (const Node &n : std::as_const(wanted))
                        // the same host file (its path in devtmpfs) at the same place
                        if (n.path == path && QStringLiteral("/dev") + QString::fromStdString(m.source) == n.path) stays = true;
                if (stays) keep.insert(path);
                else ops.push_back({nsbind::Op::Unbind, m.path, {}, 0});
            }
            QStringList passed(keep.begin(), keep.end());
            // The by-id links in the box now (readlink through /proc/PID/root, which is the box's /)
            QHash<QString, QString> linksNow;
            const QString byId = QStringLiteral("/proc/%1/root/dev/serial/by-id").arg(pid);
            for (const QString &n : QDir(byId).entryList(QDir::System | QDir::Files | QDir::NoDotAndDotDot)) {
                char t[256];
                const ssize_t len = readlink((byId + u'/' + n).toLocal8Bit().constData(), t, sizeof t - 1);
                if (len > 0) linksNow.insert(QStringLiteral("/dev/serial/by-id/") + n, QString::fromLocal8Bit(t, int(len)));
            }
            QStringList newLinks;
            if (want) {
                for (const Node &n : std::as_const(wanted)) {
                    if (keep.contains(n.path)) continue;
                    ops.push_back({nsbind::Op::Bind, n.path.toStdString(), {}, n.rdev});
                }
                for (const auto &l : std::as_const(wantedLinks)) {
                    newLinks << l.first;
                    if (linksNow.value(l.first) != l.second) ops.push_back({nsbind::Op::Link, l.first.toStdString(), l.second.toStdString(), 0});
                }
            }
            // Links of devices that went away (or of a box whose switch went off)
            for (auto it = linksNow.cbegin(); it != linksNow.cend(); ++it)
                if (!newLinks.contains(it.key())) ops.push_back({nsbind::Op::Unlink, it.key().toStdString(), {}, 0});
            if (!ops.empty() && conmon > 1) {
                std::string err;
                const std::vector<int> r = nsbind::run(conmon, pid, ops, &err);
                if (!err.empty()) {
                    bo.insert("error", QString::fromStdString(err));
                    qWarning("%s: %s", qPrintable(name), err.c_str());
                }
                for (size_t i = 0; i < ops.size(); ++i) {
                    const QString p = QString::fromStdString(ops[i].path);
                    if (ops[i].kind == nsbind::Op::Bind) {
                        if (r[i] == 0) {
                            passed << p;
                            qInfo("%s: %s is in the box", qPrintable(name), qPrintable(p));
                        } else if (err.empty()) {
                            qWarning("%s: couldn't put %s in it: %s", qPrintable(name), qPrintable(p), strerror(r[i] > 0 ? r[i] : EIO));
                        }
                    } else if (ops[i].kind == nsbind::Op::Unbind) {
                        if (r[i] == 0) qInfo("%s: %s taken out", qPrintable(name), qPrintable(p));
                        else ++leftMounted;
                    }
                }
            } else if (!ok) {
                bo.insert("error", QStringLiteral("can't see inside it"));
            }
            for (const QString &p : std::as_const(passed)) passedTo[p] << name;
            bo.insert("passed", QJsonArray::fromStringList(passed));
            boxesOut.insert(name, bo);
            if (want) firmware(name, devices);
        }
        // What Lockers shows: each known device, where it went
        QJsonArray devs;
        for (const Device &d : devices) {
            QStringList nodes, boxes;
            for (const Node &n : d.nodes) {
                nodes << n.path;
                for (const QString &b : passedTo.value(n.path))
                    if (!boxes.contains(b)) boxes << b;
            }
            devs.append(QJsonObject{{"id", QFileInfo(d.sys).fileName()}, {"name", d.name}, {"maker", d.maker}, {"kind", d.kind}, {"usbId", d.vidpid},
                                    {"allowed", d.authorized}, {"nodes", QJsonArray::fromStringList(nodes)}, {"boxes", QJsonArray::fromStringList(boxes)},
                                    {"note", d.note.isEmpty() ? m_firmwareNote.value(d.sys) : d.note}});
        }
        const QJsonObject state{{"flag", flag}, {"podman", podmanOk}, {"updated", QDateTime::currentMSecsSinceEpoch()}, {"devices", devs}, {"boxes", boxesOut}};
        QDir().mkpath(QFileInfo(stateFile()).path());
        QSaveFile f(stateFile());
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(state).toJson(QJsonDocument::Compact));
            f.commit();
        }
        m_syncing = false;
        // No box has the switch any more and nothing is left in one: done
        if (configGone && podmanOk && leftMounted == 0) {
            qInfo("No box has the switch on: stopping");
            QFile::remove(stateFile());
            QCoreApplication::quit();
            return;
        }
        if (m_again) { m_again = false; later(); }
    }

    // A Xilinx Platform Cable without its firmware: loaded from inside a box
    // that has fxload and Vivado's file for it, as the person
    void firmware(const QString &box, const QList<Device> &devices)
    {
        static const QHash<QString, QString> hex{{QStringLiteral("03fd:0007"), QStringLiteral("xusbdfwu.hex")},
                                                 {QStringLiteral("03fd:0009"), QStringLiteral("xusb_xup.hex")},
                                                 {QStringLiteral("03fd:000d"), QStringLiteral("xusb_emb.hex")},
                                                 {QStringLiteral("03fd:000f"), QStringLiteral("xusb_xlp.hex")},
                                                 {QStringLiteral("03fd:0013"), QStringLiteral("xusb_xp2.hex")},
                                                 {QStringLiteral("03fd:0015"), QStringLiteral("xusb_xse.hex")}};
        for (const Device &d : devices) {
            const QString file = hex.value(d.vidpid);
            if (file.isEmpty() || d.nodes.isEmpty() || m_firmwareTried.contains(d.sys + box)) continue;
            m_firmwareTried.insert(d.sys + box);
            const QString node = d.nodes.first().path;
            const QString script = QStringLiteral(
                "command -v fxload >/dev/null 2>&1 || exit 3\n"
                "f=$(find /opt/Xilinx /tools/Xilinx \"$HOME\" -maxdepth 9 -name %1 -path '*cable_drivers*' 2>/dev/null | head -n 1)\n"
                "[ -n \"$f\" ] || exit 4\n"
                "exec fxload -t fx2 -I \"$f\" -D %2\n").arg(file, node);
            auto *p = new QProcess(this);
            const QString sys = d.sys;
            connect(p, &QProcess::finished, this, [this, p, sys, box](int code, QProcess::ExitStatus) {
                p->deleteLater();
                m_firmwareNote.insert(sys, code == 0 ? QStringLiteral("Firmware loaded from %1").arg(box)
                                         : code == 3 ? QStringLiteral("Needs its firmware: install fxload in %1").arg(box)
                                         : code == 4 ? QStringLiteral("Needs its firmware: install Vivado's cable drivers in %1").arg(box)
                                                     : QStringLiteral("Its firmware didn't load in %1").arg(box));
                later();
            });
            p->start(QStringLiteral("podman"), {QStringLiteral("exec"), QStringLiteral("--user"), QString::number(getuid()), box, QStringLiteral("sh"), QStringLiteral("-c"), script});
        }
    }

    QTimer m_debounce, m_every;
    QFileSystemWatcher m_watch;
    bool m_syncing = false, m_again = false;
    QSet<QString> m_firmwareTried;
    QHash<QString, QString> m_firmwareNote;   // sysfs folder → what happened
};

// --x11 BOX: Zirah's X server program into the running box, read only (once per start)
static int bindX11(const QString &box)
{
    if (!QFileInfo(QString::fromLatin1(nsbind::kX11Program)).isFile()) {
        fprintf(stderr, "This copy of Zirah has no X server for boxes (%s)\n", nsbind::kX11Program);
        return 3;
    }
    QProcess p;
    p.start(QStringLiteral("podman"), {QStringLiteral("inspect"), QStringLiteral("--format"),
                                       QStringLiteral("{{.State.Pid}} {{index .Config.Labels \"org.zirah.box\"}}"), box});
    if (!p.waitForFinished(20000) || p.exitCode() != 0) { fprintf(stderr, "No box called %s\n", qPrintable(box)); return 2; }
    const QStringList f = QString::fromUtf8(p.readAllStandardOutput()).trimmed().split(u' ');
    const pid_t pid = pid_t(f.value(0).toInt());
    if (f.value(1) != QLatin1String("1") || pid <= 1) { fprintf(stderr, "%s isn't a running Linux box\n", qPrintable(box)); return 2; }
    // Which one its Linux can run: the Debian 13 build needs glibc 2.39, the
    // Rocky Linux 9 build 2.34 (what the box says only picks one of Zirah's
    // two programs, both read only)
    const char *program = nsbind::kX11Program;
    {
        QProcess g;
        g.start(QStringLiteral("podman"), {QStringLiteral("exec"), box, QStringLiteral("getconf"), QStringLiteral("GNU_LIBC_VERSION")});
        const QString v = g.waitForFinished(20000) && g.exitCode() == 0
                              ? QString::fromUtf8(g.readAllStandardOutput()).trimmed().section(u' ', 1, 1) : QString();
        const int major = v.section(u'.', 0, 0).toInt(), minor = v.section(u'.', 1, 1).toInt();
        const bool el9 = QFileInfo(QString::fromLatin1(nsbind::kX11ProgramEl9)).isFile();
        if (major < 2 || (major == 2 && minor < 39)) {
            if (!el9 || major != 2 || minor < 34) {
                fprintf(stderr, "The Linux in %s is too old for Zirah's X server (glibc %s; %s or newer is needed)\n",
                        qPrintable(box), v.isEmpty() ? "none" : qPrintable(v), el9 ? "2.34" : "2.39");
                return 4;
            }
            program = nsbind::kX11ProgramEl9;
        }
    }
    // There already (since this start)?
    for (const QByteArray &l : readSmall(QStringLiteral("/proc/%1/mountinfo").arg(pid)).split('\n'))
        if (l.split(' ').value(4) == nsbind::kX11InBox) return 0;
    pid_t conmon = 0;
    for (const QByteArray &l : readSmall(QStringLiteral("/proc/%1/status").arg(pid)).split('\n'))
        if (l.startsWith("PPid:")) conmon = pid_t(l.mid(5).trimmed().toInt());
    std::string err;
    const auto r = nsbind::run(conmon, pid, {{nsbind::Op::BindFile, nsbind::kX11InBox, program, 0}}, &err);
    if (!err.empty() || r.empty() || r[0] != 0) {
        fprintf(stderr, "Couldn't put the X server in %s: %s\n", qPrintable(box), err.empty() ? strerror(r.empty() || r[0] < 0 ? EIO : r[0]) : err.c_str());
        return 1;
    }
    return 0;
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-box-devices"));
    if (app.arguments().value(1) == QLatin1String("--x11")) return bindX11(app.arguments().value(2));
    Agent agent;
    return app.exec();
}

#include "boxdevices.moc"
