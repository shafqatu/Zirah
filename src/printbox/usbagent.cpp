// zirah-printbox usb-agent: puts the USB printers handed to the printer box
// into it, and takes them out again (zirah-printbox-usb.service, as the box's
// account, while the box runs; the board's pick P5).
//
// Only the printers in the box's record, each by its maker's and model's
// numbers (and its serial number when it has one), and only while USBGuard
// lets the device in (authorized = 1). udev gives the account that device
// file and no other (70-zirah-printbox.rules, zirah-printbox-usb-acl), so the
// box can open nothing else even if this agent were wrong. The device file
// goes into the box at the same path (/dev/bus/usb/BBB/DDD, and the kernel's
// printer file /dev/usb/lpN when there is one) the way Lockers does it for
// Linux boxes (src/lockers/nsbind.h): a bind of the host's file, made from
// Podman's namespaces, with no help from root.
//
// It looks again when udev says a device came or went (its netlink messages),
// and every 30 seconds.
#include "common.h"
#include "paths.h"
#include "../lockers/nsbind.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>

#include <linux/netlink.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace printbox
{
namespace
{
QString readSmall(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(256)).trimmed() : QString();
}

struct Node
{
    QString path;
    dev_t rdev = 0;
};

// The device files of the box's printers plugged in now (and let in by USBGuard)
QList<Node> wantedNodes()
{
    QList<Node> out;
    const QJsonArray printers = loadRecord().value(QStringLiteral("printers")).toArray();
    struct Want
    {
        QString vendor, product, serial;
    };
    QList<Want> wants;
    for (const QJsonValue &v : printers) {
        const QJsonObject usb = v.toObject().value(QStringLiteral("usb")).toObject();
        if (!usb.isEmpty())
            wants << Want{usb.value(QStringLiteral("vendor")).toString().toLower(), usb.value(QStringLiteral("product")).toString().toLower(),
                          usb.value(QStringLiteral("serial")).toString()};
    }
    if (wants.isEmpty()) return out;
    for (const QFileInfo &d : QDir(QStringLiteral("/sys/bus/usb/devices")).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString dir = d.filePath();
        const QString vid = readSmall(dir + QStringLiteral("/idVendor")).toLower();
        if (vid.isEmpty()) continue;
        const QString pid = readSmall(dir + QStringLiteral("/idProduct")).toLower(), serial = readSmall(dir + QStringLiteral("/serial"));
        bool match = false;
        for (const Want &w : std::as_const(wants))
            match = match || (w.vendor == vid && w.product == pid && (w.serial.isEmpty() || w.serial == serial));
        if (!match || readSmall(dir + QStringLiteral("/authorized")) != QLatin1String("1")) continue;
        const int bus = readSmall(dir + QStringLiteral("/busnum")).toInt(), dev = readSmall(dir + QStringLiteral("/devnum")).toInt();
        QStringList paths{QStringLiteral("/dev/bus/usb/%1/%2").arg(bus, 3, 10, QLatin1Char('0')).arg(dev, 3, 10, QLatin1Char('0'))};
        // the kernel's own printer file, when its usblp driver has the printer
        for (const QFileInfo &intf : QDir(dir).entryInfoList({d.fileName() + QStringLiteral(":*")}, QDir::Dirs))
            for (const QString &lp : QDir(intf.filePath() + QStringLiteral("/usbmisc")).entryList({QStringLiteral("lp*")}, QDir::Dirs | QDir::System))
                paths << QStringLiteral("/dev/usb/") + lp;
        for (const QString &p : paths) {
            struct stat st {};
            // only what udev gave the account (its access list): nothing else would open anyway
            if (stat(QFile::encodeName(p).constData(), &st) != 0 || !S_ISCHR(st.st_mode) || access(QFile::encodeName(p).constData(), R_OK | W_OK) != 0)
                continue;
            out << Node{p, st.st_rdev};
        }
    }
    return out;
}

void lookAgain()
{
    const Ran r = podman({"container", "inspect", "--format", "{{.State.Running}} {{.State.Pid}}", QString::fromLatin1(kBox)}, 30000);
    const QStringList f = QString::fromUtf8(r.out).trimmed().split(u' ');
    if (r.code != 0 || f.value(0) != QLatin1String("true")) return;
    const pid_t pid = pid_t(f.value(1).toInt());
    if (pid <= 1) return;
    // The box's conmon (its first process' parent) is in Podman's own namespaces
    pid_t conmon = 0;
    QFile status(QStringLiteral("/proc/%1/status").arg(pid));
    if (status.open(QIODevice::ReadOnly))
        for (const QByteArray &l : status.readAll().split('\n'))
            if (l.startsWith("PPid:")) conmon = pid_t(l.mid(5).trimmed().toInt());
    if (conmon <= 1) return;
    const QList<Node> wanted = wantedNodes();
    bool ok = false;
    const auto mounts = lockers::nsbind::managedMounts(pid, &ok);
    if (!ok) return;
    std::vector<lockers::nsbind::Op> ops;
    QSet<QString> keep;
    for (const auto &m : mounts) {
        const QString path = QString::fromStdString(m.path);
        bool stays = false;
        if (!m.deleted)
            for (const Node &n : wanted)
                if (n.path == path && QStringLiteral("/dev") + QString::fromStdString(m.source) == n.path) stays = true;
        if (stays) keep.insert(path);
        else ops.push_back({lockers::nsbind::Op::Unbind, m.path, {}, 0});
    }
    for (const Node &n : wanted)
        if (!keep.contains(n.path)) ops.push_back({lockers::nsbind::Op::Bind, n.path.toStdString(), {}, n.rdev});
    if (ops.empty()) return;
    std::string err;
    const std::vector<int> res = lockers::nsbind::run(conmon, pid, ops, &err);
    if (!err.empty()) fprintf(stderr, "the printer box: %s\n", err.c_str());
    for (size_t i = 0; i < ops.size(); ++i) {
        const bool bind = ops[i].kind == lockers::nsbind::Op::Bind;
        if (res[i] == 0) fprintf(stderr, "%s %s\n", ops[i].path.c_str(), bind ? "is in the printer box" : "taken out of the printer box");
        else if (err.empty()) fprintf(stderr, "%s: couldn't %s: %s\n", ops[i].path.c_str(), bind ? "put it in" : "take it out", strerror(res[i] > 0 ? res[i] : EIO));
    }
}
}   // namespace

int usbAgent()
{
    // udev's messages (group 2: after its rules ran, so the access list is there)
    const int nl = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT);
    if (nl >= 0) {
        sockaddr_nl a {};
        a.nl_family = AF_NETLINK;
        a.nl_groups = 2;
        if (bind(nl, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0) fprintf(stderr, "no udev messages: %s\n", strerror(errno));
    }
    lookAgain();
    while (true) {
        pollfd p{nl, POLLIN, 0};
        const int n = nl >= 0 ? poll(&p, 1, 30000) : (sleep(30), 0);
        if (n > 0) {
            // a few messages come together: wait for the rest, then read them all
            usleep(400 * 1000);
            char buf[8192];
            while (recv(nl, buf, sizeof buf, 0) > 0) {}
        }
        lookAgain();
    }
}
}
