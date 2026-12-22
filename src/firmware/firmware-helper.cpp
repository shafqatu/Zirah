// zirah-firmware-helper: firmware updates, as root, through pkexec. Its
// polkit actions (org.zirah.firmware.policy) ask for an administrator's
// password every time; fwupd's own actions ask the same of everyone but root
// (10-zirah-fwupd.rules), so this is the way Control Panel changes firmware.
//
//   zirah-firmware-helper install DEVICE-ID
//       Standard input: the update's cabinet file, as Control Panel
//       downloaded it from the LVFS (this helper never goes online). A part
//       that updates while Zirah runs (a dock, an SSD, a mouse). It must be
//       one of the updates fwupd offers for that part (its checksum is in
//       fwupd's list); fwupd itself checks its signature. Progress on
//       standard output, one JSON object a line:
//         {"status":"writing","percent":62}   {"request":"remove-replug","message":"…"}
//         {"done":"success"}
//   zirah-firmware-helper restart-update DEVICE-ID
//       Standard input: one line (the start-up PIN at Strict, else empty),
//       then the cabinet file. A part that updates at a restart (this
//       computer's own firmware, Secure Boot's block list): fwupd gets it
//       ready (a capsule on the start-up partition, or the list written to
//       the firmware's variables), then, on a disk sealed to the security
//       chip, zirah-disk-helper makes the disk's one-restart pass (the
//       update changes what Secure Boot measures, PCR 7: see disk-helper.cpp),
//       then the computer restarts. If the pass can't be made the restart
//       doesn't happen (exit 5): the update waits for the next restart, and
//       the disk asks for its recovery key once.
//         {"done":"scheduled"} {"pass":"made"|"not-needed"} {"restarting":true}
//   zirah-firmware-helper set-check daily|manual|never
//       Whether Zirah looks for firmware updates once a day (fwupd's list
//       from the LVFS, never on a metered network), only when asked, or
//       never: /etc/zirah/firmware.conf. Welcome asks at the first start.
//   zirah-firmware-helper send-report
//       The person pressed "Send a report to the maker…" after an update
//       that didn't go in: fwupd sends what its history holds about updates
//       not yet reported to the LVFS (reports are off otherwise).
//
// Exit codes: 0 fine, 2 wrong use, 3 refused (the reason on standard error),
// 4 fwupd or a system tool failed, 5 the update waits but the computer
// didn't restart (the reason on standard error).
#include "fwupdbus.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QTimer>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

namespace
{
const char *kDiskHelper = "/usr/libexec/zirah/zirah-disk-helper";
const QString kConfig = QStringLiteral("/etc/zirah/firmware.conf");
// While Zirah restarts for a firmware update, the start-up screen says so
// (/usr/lib/zirah/zirah-firmware-message, at plymouth-reboot)
const QString kRestartMark = QStringLiteral("/run/zirah/firmware-restart");
constexpr qint64 kMaxCab = 256ll << 20;

int refuse(const QString &why, int code = 3)
{
    std::fprintf(stderr, "%s\n", qPrintable(why));
    return code;
}

void say(const QJsonObject &o)
{
    std::fprintf(stdout, "%s\n", QJsonDocument(o).toJson(QJsonDocument::Compact).constData());
    std::fflush(stdout);
}

QString statusWord(uint s)
{
    switch (s) {
    case fwupd::Decompressing: case fwupd::Loading: return QStringLiteral("reading");
    case fwupd::DeviceRestart: return QStringLiteral("restarting-part");
    case fwupd::DeviceWrite: return QStringLiteral("writing");
    case fwupd::DeviceVerify: case fwupd::DeviceRead: return QStringLiteral("checking");
    case fwupd::DeviceErase: return QStringLiteral("erasing");
    case fwupd::Scheduling: return QStringLiteral("scheduling");
    case fwupd::WaitingForUser: return QStringLiteral("waiting-for-you");
    case fwupd::DeviceBusy: return QStringLiteral("busy");
    default: return {};
    }
}
}   // namespace

// fwupd's progress while it writes (its Status and Percentage properties) and
// what it asks the person to do (DeviceRequest), passed on as lines
class Progress : public QObject
{
    Q_OBJECT
public slots:
    void changed(const QString &iface, const QVariantMap &props, const QStringList &)
    {
        if (iface != fwupd::kInterface) return;
        if (props.contains(QStringLiteral("Status"))) m_status = props.value(QStringLiteral("Status")).toUInt();
        if (props.contains(QStringLiteral("Percentage"))) m_percent = int(props.value(QStringLiteral("Percentage")).toUInt());
        const QString word = statusWord(m_status);
        if (word.isEmpty()) return;
        say({{QStringLiteral("status"), word}, {QStringLiteral("percent"), m_percent}});
    }
    void request(const QVariantMap &r)
    {
        say({{QStringLiteral("request"), r.value(QStringLiteral("AppstreamId")).toString()},
             {QStringLiteral("message"), r.value(QStringLiteral("UpdateMessage")).toString()}});
    }

private:
    uint m_status = 0;
    int m_percent = 0;
};

namespace
{
QByteArray readAll(int fd, qint64 limit, bool *tooBig)
{
    QByteArray data;
    char buf[65536];
    ssize_t n;
    while ((n = read(fd, buf, sizeof buf)) > 0) {
        data.append(buf, n);
        if (data.size() > limit) { *tooBig = true; return {}; }
    }
    return data;
}

// The cabinet file in memory, sealed so nobody changes it after it was checked
int sealedCopy(const QByteArray &cab)
{
    const int fd = memfd_create("firmware.cab", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return -1;
    qint64 done = 0;
    while (done < cab.size()) {
        const ssize_t w = write(fd, cab.constData() + done, size_t(cab.size() - done));
        if (w <= 0) { close(fd); return -1; }
        done += w;
    }
    if (fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL) != 0 || lseek(fd, 0, SEEK_SET) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

QVariantMap deviceById(const QString &id, QString *error)
{
    for (const QVariantMap &d : fwupd::callList(QStringLiteral("GetDevices"), {}, error))
        if (d.value(QStringLiteral("DeviceId")).toString() == id) return d;
    return {};
}

// What the person wants installed must be an update fwupd offers for that
// part: its checksum in the release list (from the LVFS's signed metadata)
QVariantMap offeredRelease(const QString &id, const QByteArray &cab, QString *why)
{
    const QString sha256 = QString::fromLatin1(QCryptographicHash::hash(cab, QCryptographicHash::Sha256).toHex());
    const QString sha1 = QString::fromLatin1(QCryptographicHash::hash(cab, QCryptographicHash::Sha1).toHex());
    QString error;
    const QList<QVariantMap> releases = fwupd::callList(QStringLiteral("GetUpgrades"), {id}, &error);
    for (const QVariantMap &r : releases) {
        const QStringList sums = fwupd::checksums(r);
        if (sums.contains(sha256) || sums.contains(sha1)) return r;
    }
    *why = releases.isEmpty() && !error.isEmpty()
               ? QStringLiteral("fwupd offers no update for this part now: %1").arg(error)
               : QStringLiteral("This file isn’t one of the updates fwupd offers for this part, so it wasn’t installed.");
    return {};
}

// fwupd's Install, with its progress passed on; "" when it went in (or is
// ready for the restart), else fwupd's words
QString install(const QString &id, int fd)
{
    Progress progress;
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(fwupd::kService, fwupd::kPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"),
                &progress, SLOT(changed(QString, QVariantMap, QStringList)));
    bus.connect(fwupd::kService, fwupd::kPath, fwupd::kInterface, QStringLiteral("DeviceRequest"), &progress, SLOT(request(QVariantMap)));
    QDBusMessage m = QDBusMessage::createMethodCall(fwupd::kService, fwupd::kPath, fwupd::kInterface, QStringLiteral("Install"));
    const QVariantMap options{{QStringLiteral("reason"), QStringLiteral("user-action")},
                              {QStringLiteral("filename"), QStringLiteral("firmware.cab")}};
    m.setArguments({id, QVariant::fromValue(QDBusUnixFileDescriptor(fd)), options});
    // Some parts take many minutes (a dock's several chips one after another)
    QDBusPendingCallWatcher watcher(bus.asyncCall(m, 60 * 60 * 1000));
    QEventLoop loop;
    QObject::connect(&watcher, &QDBusPendingCallWatcher::finished, &loop, &QEventLoop::quit);
    loop.exec();
    const QDBusMessage r = watcher.reply();
    if (r.type() == QDBusMessage::ReplyMessage) return {};
    return r.errorMessage().isEmpty() ? QStringLiteral("fwupd didn’t answer.") : r.errorMessage();
}

int runDiskHelper(const QStringList &args, const QByteArray &input, QString *out)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    QProcessEnvironment env;
    env.insert(QStringLiteral("PATH"), QStringLiteral("/usr/sbin:/usr/bin:/sbin:/bin"));
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    p.setProcessEnvironment(env);
    p.start(QString::fromLatin1(kDiskHelper), args);
    if (!p.waitForStarted(10000)) return 127;
    p.write(input);
    p.closeWriteChannel();
    p.waitForFinished(5 * 60 * 1000);
    if (out) *out = QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError()).trimmed();
    return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : 4;
}

int installCommand(const QString &id, bool atRestart)
{
    QByteArray pin;
    if (atRestart) {
        // The first line: the start-up PIN (Strict), or nothing
        char c;
        while (read(STDIN_FILENO, &c, 1) == 1 && c != '\n') {
            if (pin.size() > 64) return refuse(QStringLiteral("The PIN is 6 to 32 digits."), 2);
            pin.append(c);
        }
    }
    bool tooBig = false;
    QByteArray cab = readAll(STDIN_FILENO, kMaxCab, &tooBig);
    if (tooBig) return refuse(QStringLiteral("The update is bigger than any firmware file should be, so it wasn’t installed."));
    if (cab.size() < 64) return refuse(QStringLiteral("No update file came."), 2);

    QString error;
    const QVariantMap device = deviceById(id, &error);
    if (device.isEmpty()) return refuse(error.isEmpty() ? QStringLiteral("That part isn’t there any more.") : QStringLiteral("fwupd didn’t answer: %1").arg(error), 4);
    const quint64 f = fwupd::flags(device);
    if (!(f & fwupd::Updatable)) return refuse(QStringLiteral("fwupd can’t update this part now."));
    const bool needsRestart = f & (fwupd::NeedsReboot | fwupd::NeedsShutdown);
    if (atRestart && !needsRestart) return refuse(QStringLiteral("This part updates while Zirah runs; no restart is needed."), 2);
    if (!atRestart && needsRestart) return refuse(QStringLiteral("This part updates at a restart."), 2);
    QString why;
    const QVariantMap release = offeredRelease(id, cab, &why);
    if (release.isEmpty()) return refuse(why);

    const int fd = sealedCopy(cab);
    cab.fill('\0');
    cab.clear();
    if (fd < 0) return refuse(QStringLiteral("The update couldn’t be kept in memory: %1").arg(QString::fromLocal8Bit(std::strerror(errno))), 4);
    say({{QStringLiteral("status"), QStringLiteral("starting")}, {QStringLiteral("percent"), 0},
         {QStringLiteral("version"), release.value(QStringLiteral("Version")).toString()}});
    error = install(id, fd);
    close(fd);
    if (!error.isEmpty()) {
        pin.fill('\0');
        return refuse(QStringLiteral("The update didn’t go in: %1").arg(error), 4);
    }
    if (!atRestart) {
        say({{QStringLiteral("done"), QStringLiteral("success")}});
        return 0;
    }
    say({{QStringLiteral("done"), QStringLiteral("scheduled")}});

    // The disk's one-restart pass, on a disk sealed to the security chip, for what changes what
    // Secure Boot measures (PCR 7): this computer's own firmware and Secure Boot's lists
    const QString plugin = device.value(QStringLiteral("Plugin")).toString();
    const bool measured = (f & fwupd::AffectsFde) || plugin.startsWith(QLatin1String("uefi"));
    QString words;
    const int rc = measured ? runDiskHelper({QStringLiteral("firmware-pass")}, pin + '\n', &words) : 0;
    pin.fill('\0');
    if (rc == 0) {
        say({{QStringLiteral("pass"), !measured || words.startsWith(QLatin1String("not needed")) ? QStringLiteral("not-needed") : QStringLiteral("made")}});
    } else {
        const QString last = words.section(QLatin1Char('\n'), -1);
        return refuse(QStringLiteral("The update waits for the next restart, but the disk couldn’t be readied for it, so it will ask for its recovery key once. %1").arg(last), 5);
    }

    // Zirah's restart screen: "Getting the firmware update ready"
    QDir().mkpath(QStringLiteral("/run/zirah"));
    QSaveFile mark(kRestartMark);
    if (mark.open(QIODevice::WriteOnly)) {
        mark.write(QJsonDocument(QJsonObject{{QStringLiteral("device"), device.value(QStringLiteral("Name")).toString()},
                                             {QStringLiteral("version"), release.value(QStringLiteral("Version")).toString()}})
                       .toJson(QJsonDocument::Compact));
        mark.commit();
    }
    say({{QStringLiteral("restarting"), true}});
    QProcess reboot;
    reboot.start(QStringLiteral("/usr/bin/systemctl"), {QStringLiteral("reboot"), QStringLiteral("--no-wall")});
    reboot.waitForFinished(60000);
    if (reboot.exitStatus() != QProcess::NormalExit || reboot.exitCode() != 0) {
        // No restart: the pass goes at once, not at some later start
        runDiskHelper({QStringLiteral("firmware-pass-end")}, {}, nullptr);
        QFile::remove(kRestartMark);
        return refuse(QStringLiteral("The computer didn’t restart: %1 The update waits for the next restart.")
                          .arg(QString::fromUtf8(reboot.readAllStandardError()).trimmed()), 5);
    }
    return 0;
}

int setCheck(const QString &how)
{
    if (how != QLatin1String("daily") && how != QLatin1String("manual") && how != QLatin1String("never"))
        return refuse(QStringLiteral("usage: zirah-firmware-helper set-check daily|manual|never"), 2);
    QDir().mkpath(QStringLiteral("/etc/zirah"));
    QSaveFile f(kConfig);
    if (!f.open(QIODevice::WriteOnly)) return refuse(QStringLiteral("The setting couldn’t be saved."), 4);
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    f.write("# Firmware updates (Control Panel › Updates & Recovery, Welcome): whether Zirah\n"
            "# looks at fwupd's list from the LVFS once a day (daily), only when asked\n"
            "# (manual), or never. Nothing about this computer is sent either way.\n");
    f.write("Check=" + how.toLatin1() + '\n');
    if (!f.commit()) return refuse(QStringLiteral("The setting couldn’t be saved."), 4);
    std::printf("%s\n", qPrintable(how));
    return 0;
}

int sendReport()
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(QStringLiteral("/usr/bin/fwupdmgr"), {QStringLiteral("report-history"), QStringLiteral("--assume-yes"), QStringLiteral("--no-unreported-check")});
    if (!p.waitForStarted(10000)) return refuse(QStringLiteral("fwupdmgr isn’t installed."), 4);
    p.waitForFinished(120000);
    const QString out = QString::fromUtf8(p.readAll()).trimmed();
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0)
        return refuse(QStringLiteral("The report wasn’t sent: %1").arg(out.section(QLatin1Char('\n'), -1)), 4);
    std::printf("sent\n");
    return 0;
}
}   // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (geteuid() != 0) return refuse(QStringLiteral("This helper runs only as root."), 2);
    const QStringList a = app.arguments().mid(1);
    if (a.size() == 2 && a[0] == QLatin1String("install")) return installCommand(a[1], false);
    if (a.size() == 2 && a[0] == QLatin1String("restart-update")) return installCommand(a[1], true);
    if (a.size() == 2 && a[0] == QLatin1String("set-check")) return setCheck(a[1]);
    if (a.size() == 1 && a[0] == QLatin1String("send-report")) return sendReport();
    return refuse(QStringLiteral("usage: zirah-firmware-helper install DEVICE-ID | restart-update DEVICE-ID | set-check daily|manual|never | send-report"), 2);
}

#include "firmware-helper.moc"
