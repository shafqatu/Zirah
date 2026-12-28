#include "backupcore.h"
#include "drivemounts.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QSysInfo>

#include <algorithm>
#include <pwd.h>
#include <unistd.h>

namespace zirah::backup
{
namespace
{
QString tr(const char *text) { return QCoreApplication::translate("Backup", text); }

QString userName()
{
    if (const passwd *pw = ::getpwuid(::getuid())) return QString::fromLocal8Bit(pw->pw_name);
    return qEnvironmentVariable("USER");
}

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

bool writeJson(const QString &path, const QJsonObject &o, QString *why)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    // Written whole and then renamed: the page reads it while backups write it
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (why) *why = f.errorString();
        return false;
    }
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (why) *why = f.errorString();
        return false;
    }
    return true;
}

QStringList toStrings(const QJsonArray &a)
{
    QStringList out;
    for (const QJsonValue &v : a)
        if (v.isString()) out << v.toString();
    return out;
}

// What /dev/disk says about the devices: filesystem UUIDs, and which are on USB
struct DeviceFacts
{
    QHash<QString, QString> uuid;   // real device path → UUID
    QSet<QString> usb;
};

DeviceFacts deviceFacts()
{
    DeviceFacts f;
    const QDir::Filters any = QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot;
    for (const QFileInfo &fi : QDir(QStringLiteral("/dev/disk/by-uuid")).entryInfoList(any)) {
        const QString dev = fi.canonicalFilePath();
        if (!dev.isEmpty()) f.uuid.insert(dev, fi.fileName());
    }
    // by-path names say the bus: "pci-0000:00:14.0-usb-0:2:1.0-scsi-0:0:0:0-part1"
    for (const QFileInfo &fi : QDir(QStringLiteral("/dev/disk/by-path")).entryInfoList(any))
        if (fi.fileName().contains(QLatin1String("-usb-"))) f.usb.insert(fi.canonicalFilePath());
    return f;
}

// "/dev/mapper/luks-…" is a link to "/dev/dm-0", which /dev/disk names
QString realDevice(const QString &device)
{
    if (!device.startsWith(QLatin1String("/dev/"))) return device;   // (a server's "web@host:/srv" is no file)
    const QString real = QFileInfo(device).canonicalFilePath();
    return real.isEmpty() ? device : real;
}

Drive driveFrom(const QStorageInfo &si, const DeviceFacts &facts)
{
    Drive d;
    d.mount = si.rootPath();
    d.device = QString::fromLocal8Bit(si.device());
    const QString dev = realDevice(d.device);
    d.uuid = facts.uuid.value(dev);
    d.usb = facts.usb.contains(dev);
    d.label = si.name().isEmpty() ? QFileInfo(d.mount).fileName() : si.name();
    d.fsType = QString::fromLatin1(si.fileSystemType());
    d.size = si.bytesTotal();
    d.free = si.bytesAvailable();
    d.readOnly = si.isReadOnly();
    return d;
}

// The last line restic wrote, without its "Fatal: " (for failures we don't know)
QString lastLine(const QString &text)
{
    const QStringList lines = text.split(u'\n', Qt::SkipEmptyParts);
    for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
        QString line = it->trimmed();
        if (line.isEmpty() || line.startsWith(u'{')) continue;
        if (line.startsWith(QLatin1String("Fatal: "))) line = line.mid(7);
        if (line.size() > 220) line = line.left(217) + QStringLiteral("…");
        return line;
    }
    return {};
}
}   // namespace

QString configPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/backup.json");
}

QString statusPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/backup-status.json");
}

QString lockPath()
{
    QString dir = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (dir.isEmpty()) dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty()) dir = QDir::tempPath();
    return dir + QStringLiteral("/zirah-backup.lock");
}

QStringList defaultLeaveOut()
{
    // Downloads come again from where they came from; the person can put them back in
    const QString home = QDir::homePath();
    const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (downloads.startsWith(home + u'/')) return {downloads.mid(home.size() + 1)};
    return {QStringLiteral("Downloads")};
}

Config readConfig()
{
    const QJsonObject o = readJson(configPath());
    Config c;
    c.enabled = o.value(QLatin1String("enabled")).toBool(true);
    c.every = o.value(QLatin1String("every")).toInt(60) >= 1440 ? 1440 : 60;
    const QJsonObject w = o.value(QLatin1String("where")).toObject();
    c.kind = w.value(QLatin1String("kind")).toString();
    c.driveUuid = w.value(QLatin1String("uuid")).toString();
    c.driveLabel = w.value(QLatin1String("label")).toString();
    c.driveFolder = w.value(QLatin1String("folder")).toString();
    c.driveSize = w.value(QLatin1String("size")).toInteger();
    c.driveUsb = w.value(QLatin1String("usb")).toBool();
    c.sftp = w.value(QLatin1String("target")).toString();
    c.repoId = o.value(QLatin1String("repo")).toString();
    c.leaveOut = o.contains(QLatin1String("leaveOut")) ? toStrings(o.value(QLatin1String("leaveOut")).toArray()) : defaultLeaveOut();
    const bool placed = (c.kind == QLatin1String("drive") && !c.driveUuid.isEmpty() && !c.driveFolder.isEmpty())
                     || (c.kind == QLatin1String("sftp") && !c.sftp.isEmpty());
    c.ready = o.value(QLatin1String("ready")).toBool() && placed && !c.repoId.isEmpty();
    return c;
}

bool writeConfig(const Config &c, QString *why)
{
    QJsonObject where{{QStringLiteral("kind"), c.kind}};
    if (c.kind == QLatin1String("drive")) {
        where.insert(QStringLiteral("uuid"), c.driveUuid);
        where.insert(QStringLiteral("label"), c.driveLabel);
        where.insert(QStringLiteral("folder"), c.driveFolder);
        where.insert(QStringLiteral("size"), c.driveSize);
        where.insert(QStringLiteral("usb"), c.driveUsb);
    } else if (c.kind == QLatin1String("sftp")) {
        where.insert(QStringLiteral("target"), c.sftp);
    }
    const QJsonObject o{{QStringLiteral("version"), 1},
                        {QStringLiteral("ready"), c.ready},
                        {QStringLiteral("enabled"), c.enabled},
                        {QStringLiteral("every"), c.every},
                        {QStringLiteral("where"), where},
                        {QStringLiteral("repo"), c.repoId},
                        {QStringLiteral("leaveOut"), QJsonArray::fromStringList(c.leaveOut)}};
    return writeJson(configPath(), o, why);
}

QJsonObject readStatus() { return readJson(statusPath()); }

bool writeStatus(const QJsonObject &status) { return writeJson(statusPath(), status, nullptr); }

QList<Drive> removableDrives()
{
    const DeviceFacts facts = deviceFacts();
    QList<Drive> out;
    for (const QStorageInfo &si : zirah::drivesBelow(zirah::driveFolders(userName()))) out << driveFrom(si, facts);
    std::sort(out.begin(), out.end(), [](const Drive &a, const Drive &b) { return a.label.localeAwareCompare(b.label) < 0; });
    return out;
}

Drive driveByUuid(const QString &uuid)
{
    Drive best;
    if (uuid.isEmpty()) return best;
    const DeviceFacts facts = deviceFacts();
    for (const zirah::MountLine &m : zirah::mountLines(zirah::mountTable())) {
        // Only the drive itself is asked: a server that's gone must not hold a backup up
        if (facts.uuid.value(realDevice(m.source)) != uuid) continue;
        const QStorageInfo si(m.point);
        if (!si.isValid() || !si.isReady()) continue;
        const Drive d = driveFrom(si, facts);
        if (d.uuid != uuid) continue;
        // Mounted twice (a bind mount): the shortest path is the drive's own
        if (best.mount.isEmpty() || d.mount.size() < best.mount.size()) best = d;
    }
    return best;
}

QString repository(const Config &c, int *code)
{
    auto fail = [code](int why) {
        if (code) *code = why;
        return QString();
    };
    if (!c.ready) return fail(NotSetUp);
    if (code) *code = Ok;
    if (c.kind == QLatin1String("sftp")) return c.sftp;
    if (c.kind != QLatin1String("drive")) return fail(NotSetUp);
    const Drive d = driveByUuid(c.driveUuid);
    if (d.mount.isEmpty()) return fail(DriveMissing);
    return d.mount + u'/' + c.driveFolder;
}

QStringList extraOptions(const Config &c)
{
    // Backups run by themselves: ssh must fail rather than wait for a
    // password or a "trust this host?" that nobody sees
    if (c.kind == QLatin1String("sftp")) return {QStringLiteral("-o"), QStringLiteral("sftp.args=-oBatchMode=yes")};
    return {};
}

QString literalPattern(const QString &path)
{
    QString out;
    out.reserve(path.size() + 8);
    for (const QChar ch : path) {
        if (ch == u'*' || ch == u'?' || ch == u'[' || ch == u']' || ch == u'\\') out += u'\\';
        out += ch;
    }
    return out;
}

QStringList lockerKeptMachines()
{
    // Written by zirah-lockers backup (src/lockers/copy): per locker, its last copy that was kept
    const QJsonObject lockers = readJson(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation)
                                         + QStringLiteral("/zirah/lockers-copies.json"))
                                    .value(QLatin1String("lockers")).toObject();
    const QDateTime weekAgo = QDateTime::currentDateTimeUtc().addDays(-7);
    static const QRegularExpression valid(QStringLiteral("^[a-z0-9][a-z0-9-]{0,62}$"));
    QStringList out;
    for (auto it = lockers.begin(); it != lockers.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        if (o.value(QLatin1String("kind")).toString() != QLatin1String("vm") || !valid.match(it.key()).hasMatch()) continue;
        const QDateTime kept = parseTime(o.value(QLatin1String("lastKept")).toString());
        if (kept.isValid() && kept > weekAgo) out << it.key();
    }
    return out;
}

QStringList leaveOutArgs(const Config &c)
{
    const QString home = QDir::homePath();
    const QString base = literalPattern(home) + u'/';
    // Never worth keeping: apps' caches (made again; folders marked with a
    // CACHEDIR.TAG too, like build folders), the Trash, and other
    // filesystems mounted inside home (a network share, a phone)
    QStringList args{QStringLiteral("--exclude-caches"), QStringLiteral("--one-file-system")};
    static const char *const always[] = {
        ".cache", ".local/share/Trash", ".thumbnails",
        ".var/app/*/cache",                                   // Flatpak apps' caches (a pattern)
        ".npm/_cacache", ".cargo/registry/cache", ".gradle/caches",
        // Cloud drives (src/clouds): the drives themselves are mounts (left out
        // above) and kept folders' local copies are the service's files
        "Clouds", ".local/share/zirah/clouds",
        // Zirah Phone (src/phone): messages kept from linked phones (encrypted;
        // the phone keeps the real copies; the user's answer, "not in Backup")
        ".local/share/zirah/phone/messages",
        // Lockers (src/lockers): Podman's own store can't be put back from a
        // copy of its files (files owned by the box's other user IDs can't be
        // read, nor their owners set again); Lockers' copies keep containers
        // and boxes properly (zirah-lockers backup). A VM's picture of its
        // disk taken for a copy is only there while the copy runs.
        ".local/share/containers", "Virtual machines/*/.copy-fleece.qcow2",
        // Ways back of apps in lockers (src/diary): a week of copies of what's
        // kept here anyway, hard-linked among themselves
        ".local/share/zirah/ways",
        // Zirah Chat (src/chat): a database being written can't be copied file
        // by file; zirah-chatd makes a whole copy every hour beside it
        // (backup-copy/, kept) and puts it back when the live one is missing.
        // The chats' files and keys around it are kept as they are.
        ".local/share/zirah/chat/accounts/*/dc.db", ".local/share/zirah/chat/accounts/*/dc.db-wal",
        ".local/share/zirah/chat/accounts/*/dc.db-shm", ".local/share/zirah/chat/accounts/accounts.lock",
        ".local/share/zirah/chat/outbox",
    };
    for (const char *p : always) args << QStringLiteral("--exclude") << base + QLatin1String(p);
    // Virtual machines that Lockers copied properly this past week: their
    // disks change all the time and a running one's disk copied file by file
    // may not start again, so they're left to Lockers' copies. One that drops
    // out of the job comes back here by itself after a week.
    for (const QString &vm : lockerKeptMachines()) args << QStringLiteral("--exclude") << base + literalPattern(QStringLiteral("Virtual machines/") + vm);
    for (const QString &rel : c.leaveOut) {
        const QString clean = QDir::cleanPath(rel);
        if (clean.isEmpty() || clean == QLatin1String(".") || clean.startsWith(QLatin1String("..")) || QDir::isAbsolutePath(clean)) continue;
        args << QStringLiteral("--exclude") << base + literalPattern(clean);
    }
    return args;
}

QList<QByteArray> foreignVariables()
{
    return {"RESTIC_PASSWORD", "RESTIC_PASSWORD_FILE", "RESTIC_PASSWORD_COMMAND", "RESTIC_REPOSITORY",
            "RESTIC_REPOSITORY_FILE", "RESTIC_KEY_HINT", "RESTIC_CACHE_DIR", "RESTIC_COMPRESSION"};
}

QProcessEnvironment resticEnvironment(const QString &repository, const QByteArray &password)
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const QByteArray &k : foreignVariables()) env.remove(QString::fromLatin1(k));
    env.insert(QStringLiteral("RESTIC_REPOSITORY"), repository);
    env.insert(QStringLiteral("RESTIC_PASSWORD"), QString::fromUtf8(password));
    // Progress once a second (with --json restic would report 60 times a second)
    env.insert(QStringLiteral("RESTIC_PROGRESS_FPS"), QStringLiteral("1"));
    env.insert(QStringLiteral("SSH_ASKPASS_REQUIRE"), QStringLiteral("never"));
    return env;
}

Problem explain(int exitCode, const QString &errorText, const Config &c)
{
    const QString e = errorText.toLower();
    const QString label = c.driveLabel.isEmpty() ? tr("the backup drive") : QStringLiteral("“%1”").arg(c.driveLabel);
    const QString host = serverName(c.sftp);
    switch (exitCode) {
    case DriveMissing:
        return {QStringLiteral("drive-missing"), tr("The drive %1 isn’t plugged in.").arg(label)};
    case NotSetUp:
        return {QStringLiteral("not-set-up"), tr("Backups aren’t set up yet.")};
    case NoPassword:
        return {QStringLiteral("password-missing"),
                tr("The backup password isn’t in your keyring, so Zirah can’t open the backup. Type it in again to go on.")};
    case NoRestic:
        return {QStringLiteral("no-restic"), tr("restic, which makes the backups, isn’t installed.")};
    case Busy:
        return {QStringLiteral("busy"), tr("A backup is running already.")};
    case 130:
        return {QStringLiteral("stopped"), tr("It was stopped before it finished.")};
    default:
        break;
    }
    if (exitCode == 12 || e.contains(QLatin1String("wrong password")) || e.contains(QLatin1String("no key found")))
        return {QStringLiteral("password"), tr("The backup password doesn’t open this backup.")};
    if (exitCode == 11 || e.contains(QLatin1String("repository is already locked")) || e.contains(QLatin1String("unable to create lock")))
        return {QStringLiteral("locked"),
                tr("The backup is locked: something else is using it, or a backup stopped half-way and left its lock behind. "
                   "If nothing else is using it, unlock it.")};
    if (e.contains(QLatin1String("config file already exists")))
        return {QStringLiteral("exists"), tr("There’s a backup there already: use it, with its password.")};
    if (e.contains(QLatin1String("no space left on device")))
        return {QStringLiteral("full"), c.kind == QLatin1String("sftp") ? tr("There’s no room left on %1.").arg(host) : tr("The drive is full.")};
    if (e.contains(QLatin1String("read-only file system")))
        return {QStringLiteral("read-only"), tr("The drive can only be read, not written to.")};
    if (e.contains(QLatin1String("input/output error")))
        return {QStringLiteral("drive-error"), tr("The drive had a read or write error. It may be failing, or it was unplugged.")};
    if (e.contains(QLatin1String("host key verification failed")))
        return {QStringLiteral("ssh-host-key"),
                tr("This computer doesn’t know %1 yet. Connect to it once in the Terminal (ssh %1) to check and accept its key.").arg(host)};
    if (e.contains(QLatin1String("permission denied (")) || e.contains(QLatin1String("too many authentication failures")))
        return {QStringLiteral("ssh-login"),
                tr("%1 didn’t let Zirah log in. Backups need an SSH key that works without typing a password.").arg(host)};
    if (e.contains(QLatin1String("could not resolve hostname")) || e.contains(QLatin1String("name or service not known")))
        return {QStringLiteral("unreachable"), tr("Couldn’t find %1 on the network.").arg(host)};
    if (e.contains(QLatin1String("connection refused")) || e.contains(QLatin1String("timed out")) || e.contains(QLatin1String("no route to host"))
        || e.contains(QLatin1String("network is unreachable")) || e.contains(QLatin1String("connection closed"))
        || e.contains(QLatin1String("unable to start the sftp session")))
        return {QStringLiteral("unreachable"), tr("Couldn’t reach %1. Is it on, and on this network?").arg(host)};
    if (exitCode == 10 || e.contains(QLatin1String("is there a repository at the following location"))
        || e.contains(QLatin1String("repository does not exist")))
        return {QStringLiteral("missing"), c.kind == QLatin1String("sftp")
                    ? tr("There’s no backup in that folder on %1.").arg(host)
                    : tr("The backup isn’t on the drive any more. Was the drive wiped, or its “%1” folder moved?").arg(QLatin1String(kDriveFolder))};
    const QString line = lastLine(errorText);
    if (line.isEmpty()) return {QStringLiteral("other"), tr("restic stopped with an error (%1).").arg(exitCode)};
    return {QStringLiteral("other"), tr("restic stopped: %1").arg(line)};
}

QString hostFolderName()
{
    QString host = QSysInfo::machineHostName();
    if (host.isEmpty()) host = QStringLiteral("computer");
    QString name = userName() + u'@' + host;
    name.replace(u'/', u'-');
    return name;
}

QString serverName(const QString &target)
{
    QString s = target;
    if (s.startsWith(QLatin1String("sftp://"))) s = s.mid(7);
    else if (s.startsWith(QLatin1String("sftp:"))) s = s.mid(5);
    const qsizetype at = s.indexOf(u'@');
    if (at >= 0) s = s.mid(at + 1);
    static const QRegularExpression end(QStringLiteral("[:/]"));
    const qsizetype stop = s.indexOf(end);
    return stop > 0 ? s.left(stop) : s;
}

QString resticProgram() { return QStandardPaths::findExecutable(QStringLiteral("restic")); }

QDateTime parseTime(const QString &text)
{
    if (text.isEmpty()) return {};
    static const QRegularExpression fraction(QStringLiteral("(\\.\\d{3})\\d+"));
    QString t = text;
    t.replace(fraction, QStringLiteral("\\1"));
    QDateTime d = QDateTime::fromString(t, Qt::ISODateWithMs);
    if (!d.isValid()) d = QDateTime::fromString(t, Qt::ISODate);
    return d;
}

QString isoTime(const QDateTime &t) { return t.isValid() ? t.toUTC().toString(Qt::ISODate) : QString(); }

namespace
{
// The timer looks every 15 minutes; one a few minutes early keeps them on the hour
constexpr qint64 kSlack = 5 * 60;
constexpr qint64 kQuarter = 15 * 60;
}

bool isDue(const QDateTime &lastSuccess, int every, const QDateTime &now)
{
    return !lastSuccess.isValid() || lastSuccess.secsTo(now) >= qint64(every) * 60 - kSlack;
}

QDateTime nextRun(const QDateTime &lastSuccess, int every)
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    QDateTime due = lastSuccess.isValid() ? lastSuccess.addSecs(qint64(every) * 60 - kSlack) : now;
    if (due < now) due = now;
    // The timer's next look at :00, :15, :30 or :45
    const qint64 secs = due.toSecsSinceEpoch();
    return QDateTime::fromSecsSinceEpoch((secs + kQuarter - 1) / kQuarter * kQuarter).toUTC();
}

void wipe(QByteArray &secret)
{
    if (!secret.isEmpty()) {
        volatile char *p = secret.data();
        for (qsizetype i = 0; i < secret.size(); ++i) p[i] = 0;
    }
    secret.clear();
}
}
