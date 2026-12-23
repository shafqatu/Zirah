#include "phones.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>

#ifdef Q_OS_LINUX
#include <linux/netlink.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace wf
{
namespace
{
QString readLine(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.readLine(256)).trimmed();
}

QString runtimeDir()
{
    QString r = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (r.isEmpty()) r = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    return r + QStringLiteral("/zirah-workflows");
}

QString firstOf(const QStringList &programs)
{
    for (const QString &p : programs)
        if (QFileInfo(p).isExecutable()) return p;
    return {};
}
} // namespace

Phones::Phones(QObject *parent) : QObject(parent)
{
#ifdef Q_OS_LINUX
    m_fd = ::socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT);
    if (m_fd >= 0) {
        sockaddr_nl a{};
        a.nl_family = AF_NETLINK;
        a.nl_groups = 1;   // the kernel's own events
        if (::bind(m_fd, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0) {
            ::close(m_fd);
            m_fd = -1;
        } else {
            m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
            connect(m_notifier, &QSocketNotifier::activated, this, &Phones::onEvent);
        }
    }
#endif
}

Phones::~Phones()
{
#ifdef Q_OS_LINUX
    if (m_fd >= 0) ::close(m_fd);
#endif
}

void Phones::onEvent()
{
#ifdef Q_OS_LINUX
    char buf[8192];
    for (;;) {
        const ssize_t n = ::recv(m_fd, buf, sizeof buf - 1, 0);
        if (n <= 0) break;
        buf[n] = 0;
        QHash<QString, QString> env;
        for (const char *p = buf; p < buf + n; p += qstrlen(p) + 1) {
            const QString kv = QString::fromUtf8(p);
            const qsizetype eq = kv.indexOf(u'=');
            if (eq > 0) env.insert(kv.left(eq), kv.mid(eq + 1));
        }
        if (env.value("ACTION") != QLatin1String("add") || env.value("SUBSYSTEM") != QLatin1String("usb") || env.value("DEVTYPE") != QLatin1String("usb_device")) continue;
        const QString sys = QStringLiteral("/sys") + env.value("DEVPATH");
        // Its interfaces come a moment after the device
        QTimer::singleShot(1500, this, [this, sys] {
            Phone p;
            if (phoneAt(sys, &p)) emit plugged(p);
        });
    }
#endif
}

bool Phones::phoneAt(const QString &sys, Phone *p)
{
    const QString vendor = readLine(sys + QStringLiteral("/idVendor")).toLower();
    if (vendor.isEmpty()) return false;
    bool ptp = false, mtp = false;
    for (const QString &i : QDir(sys).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!i.contains(u':')) continue;
        const QString cls = readLine(sys + u'/' + i + QStringLiteral("/bInterfaceClass"));
        if (cls == QLatin1String("06")) ptp = true;
        if (readLine(sys + u'/' + i + QStringLiteral("/interface")).contains(QLatin1String("MTP"), Qt::CaseInsensitive)) mtp = true;
    }
    p->sysPath = sys;
    p->serial = readLine(sys + QStringLiteral("/serial"));
    p->bus = readLine(sys + QStringLiteral("/busnum")).toInt();
    p->dev = readLine(sys + QStringLiteral("/devnum")).toInt();
    p->name = readLine(sys + QStringLiteral("/product"));
    if (vendor == QLatin1String("05ac") && ptp) {
        p->kind = QStringLiteral("iphone");
        if (p->name.isEmpty()) p->name = QStringLiteral("iPhone");
        return true;
    }
    if (mtp || ptp) {
        p->kind = QStringLiteral("android");
        if (p->name.isEmpty()) p->name = readLine(sys + QStringLiteral("/manufacturer"));
        return true;
    }
    return false;
}

QString Phones::mount(const Phone &p, QString *folder, int waitMs)
{
    QString safe = p.serial.isEmpty() ? QStringLiteral("%1-%2").arg(p.bus).arg(p.dev) : p.serial;
    safe.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_-]")), QStringLiteral("_"));
    const QString dir = runtimeDir() + QStringLiteral("/phone-") + safe.left(64);
    QDir().mkpath(dir);
    QFile::setPermissions(runtimeDir(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    unmount(dir);   // a folder left from before
    QStringList program;
    if (p.kind == QLatin1String("iphone")) {
        const QString ifuse = firstOf({QStringLiteral("/usr/bin/ifuse")});
        if (ifuse.isEmpty()) return QCoreApplication::translate("workflows", "Zirah can’t read iPhones yet (ifuse isn’t installed)");
        program = {ifuse, dir};
        if (!p.serial.isEmpty()) program << QStringLiteral("--udid") << p.serial;
    } else {
        const QString jmtpfs = firstOf({QStringLiteral("/usr/bin/jmtpfs")});
        if (jmtpfs.isEmpty()) return QCoreApplication::translate("workflows", "Zirah can’t read Android phones yet (jmtpfs isn’t installed)");
        program = {jmtpfs, QStringLiteral("-device=%1,%2").arg(p.bus).arg(p.dev), dir};
    }
    QElapsedTimer t;
    t.start();
    QString last;
    do {
        QProcess pr;
        pr.setProcessChannelMode(QProcess::MergedChannels);
        pr.start(program.first(), program.mid(1));
        pr.waitForFinished(30000);
        last = QString::fromUtf8(pr.readAll()).trimmed();
        if (pr.exitStatus() == QProcess::NormalExit && pr.exitCode() == 0 && !QDir(dir).isEmpty()) {
            *folder = dir;
            return {};
        }
        QThread::msleep(3000);   // the phone's own question: Trust, or File transfer
    } while (t.elapsed() < waitMs);
    unmount(dir);
    return last.isEmpty() ? QCoreApplication::translate("workflows", "The phone didn’t open") : last.section(u'\n', 0, 0);
}

void Phones::unmount(const QString &folder)
{
    for (const QString &u : {QStringLiteral("/usr/bin/fusermount3"), QStringLiteral("/usr/bin/fusermount")}) {
        if (!QFileInfo(u).isExecutable()) continue;
        QProcess::execute(u, {QStringLiteral("-u"), QStringLiteral("-q"), folder});
    }
}

QStringList Phones::media(const QString &folder)
{
    static const QStringList kinds{"*.jpg", "*.jpeg", "*.heic", "*.heif", "*.png", "*.dng", "*.gif", "*.webp", "*.mov", "*.mp4", "*.m4v", "*.3gp"};
    QStringList out;
    // An iPhone's DCIM is at the top; an Android phone's in each storage ("Internal shared storage/DCIM")
    QStringList roots{folder + QStringLiteral("/DCIM")};
    for (const QString &s : QDir(folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        roots << folder + u'/' + s + QStringLiteral("/DCIM") << folder + u'/' + s + QStringLiteral("/Pictures") << folder + u'/' + s + QStringLiteral("/Movies");
    }
    for (const QString &r : roots) {
        if (!QFileInfo(r).isDir()) continue;
        QDirIterator it(r, kinds, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext() && out.size() < 5000) {
            const QString p = it.next();
            if (!it.fileName().startsWith(u'.') && !p.contains(QLatin1String("/.thumbnails/"))) out.append(p);
        }
    }
    return out;
}
}
