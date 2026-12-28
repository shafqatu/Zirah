#include "system.h"
#include <algorithm>
#include <vector>
#include <sys/sysmacros.h>
#include <QDBusVariant>

#include "../../capture/trust.hpp"
#include "plan.h"

#include <QCryptographicHash>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QRegularExpression>

#include <crypt.h>
#include <fcntl.h>
#include <grp.h>
#include <mutex>
#include <pwd.h>
#include <sched.h>
#include <signal.h>
#include <sys/mount.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace lend
{
namespace
{
const QString kLogin = QStringLiteral("org.freedesktop.login1");
const QString kLoginPath = QStringLiteral("/org/freedesktop/login1");
const QString kLoginManager = QStringLiteral("org.freedesktop.login1.Manager");
const QString kPartsHelper = QStringLiteral("/usr/libexec/zirah/zirah-parts-helper");

QDBusMessage loginCall(const QString &method, const QVariantList &args = {})
{
    QDBusMessage m = QDBusMessage::createMethodCall(kLogin, kLoginPath, kLoginManager, method);
    m.setArguments(args);
    return QDBusConnection::systemBus().call(m, QDBus::Block, 15000);
}
bool ok(const QDBusMessage &r) { return r.type() == QDBusMessage::ReplyMessage; }

std::mutex g_pw;   // getpwent and friends share one buffer
}

// ---- Programs ----

Ran run(const QStringList &argv, const QByteArray &input, int timeoutMs)
{
    Ran r;
    if (argv.isEmpty()) return r;
    QProcess p;
    // A plain environment: nothing of the caller's reaches root's programs
    QProcessEnvironment env;
    env.insert(QStringLiteral("PATH"), QStringLiteral("/usr/sbin:/usr/bin:/sbin:/bin"));
    env.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    p.setProcessEnvironment(env);
    p.start(argv.first(), argv.mid(1));
    if (!p.waitForStarted(10000)) return r;
    if (!input.isEmpty()) p.write(input);
    p.closeWriteChannel();
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(3000);
        r.err = "timed out";
        return r;
    }
    r.out = p.readAllStandardOutput();
    r.err = p.readAllStandardError();
    r.code = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    return r;
}

QString helperWhy(const Ran &r)
{
    const QList<QByteArray> lines = r.out.trimmed().split('\n');
    for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
        const QJsonObject o = QJsonDocument::fromJson(*it).object();
        if (o.contains(QLatin1String("error"))) return o.value(QLatin1String("error")).toString();
    }
    const QString err = QString::fromUtf8(r.err).trimmed().section(u'\n', -1);
    return err.isEmpty() ? QStringLiteral("it stopped (%1)").arg(r.code) : err;
}

// ---- Accounts ----

std::optional<Person> person(uint uid)
{
    std::lock_guard<std::mutex> g(g_pw);
    const passwd *pw = getpwuid(uid);
    if (!pw) return std::nullopt;
    return Person{pw->pw_uid, pw->pw_gid, QString::fromLocal8Bit(pw->pw_name), QString::fromLocal8Bit(pw->pw_gecos).section(u',', 0, 0),
                  QString::fromLocal8Bit(pw->pw_dir)};
}

QList<Person> people()
{
    std::lock_guard<std::mutex> g(g_pw);
    QList<Person> out;
    setpwent();
    while (const passwd *pw = getpwent())
        if (isPerson(pw->pw_uid))
            out.append(Person{pw->pw_uid, pw->pw_gid, QString::fromLocal8Bit(pw->pw_name), QString::fromLocal8Bit(pw->pw_gecos).section(u',', 0, 0),
                              QString::fromLocal8Bit(pw->pw_dir)});
    endpwent();
    return out;
}

std::optional<uint> uidOf(const QString &user)
{
    std::lock_guard<std::mutex> g(g_pw);
    const passwd *pw = getpwnam(user.toLocal8Bit().constData());
    if (!pw) return std::nullopt;
    return uint(pw->pw_uid);
}

bool makeAccount(uint uid, const QString &name, const QStringList &groups, QString *why, bool keepPin)
{
    const QString user = accountFor(uid);
    const QString home = QStringLiteral("/home/") + user;
    QStringList have;
    // The groups any desktop program needs, that exist here; never netdev
    // (the owner's Wi-Fi settings), bluetooth (pairings stay behind), sudo
    for (const char *g : {"audio", "video", "render"})
        if (getgrnam(g)) have.append(QString::fromLatin1(g));
    for (const QString &g : groups)
        if (getgrnam(g.toLatin1().constData())) have.append(g);
    if (const auto known = uidOf(user)) {
        if (*known != uid) {
            if (why) *why = QStringLiteral("An account called %1 is here already.").arg(user);
            return false;
        }
        run({QStringLiteral("/usr/sbin/usermod"), QStringLiteral("--comment"), name, QStringLiteral("--groups"), have.join(u','), user});
    } else {
        {
            std::lock_guard<std::mutex> g(g_pw);
            if (getpwuid(uid)) {
                if (why) *why = QStringLiteral("Another account has the number %1.").arg(uid);
                return false;
            }
        }
        const Ran r = run({QStringLiteral("/usr/sbin/useradd"), QStringLiteral("--uid"), QString::number(uid), QStringLiteral("--user-group"),
                           QStringLiteral("--no-create-home"), QStringLiteral("--home-dir"), home, QStringLiteral("--shell"), QStringLiteral("/bin/zsh"),
                           QStringLiteral("--comment"), name, QStringLiteral("--groups"), have.join(u','), QStringLiteral("--key"), QStringLiteral("UMASK=0077"),
                           // No subordinate ids: with them, a process of theirs in a user
                           // namespace runs as an id outside 59000–59099, past every wall
                           QStringLiteral("--key"), QStringLiteral("SUB_UID_COUNT=0"), QStringLiteral("--key"), QStringLiteral("SUB_GID_COUNT=0"), user});
        if (r.code != 0) {
            if (why) *why = QStringLiteral("Their account couldn’t be made: %1").arg(QString::fromUtf8(r.err).trimmed());
            return false;
        }
    }
    if (!dropSubIds(user, uid)) {
        if (why) *why = QStringLiteral("Their account couldn’t be walled off (subordinate ids).");
        return false;
    }
    // No password (greetd and the lock let them in with none, as the stick's
    // guest), until they choose a PIN; a PIN they chose stays after a cut
    if (!keepPin) run({QStringLiteral("/usr/bin/passwd"), QStringLiteral("--delete"), user});
    return true;
}

namespace
{
// Their lines in /etc/subuid or /etc/subgid, by name or number: "FROM-TO" each
QStringList subRanges(const QString &file, const QString &user, uint uid)
{
    QStringList out;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return out;
    for (const QByteArray &line : f.readAll().split('\n')) {
        const QList<QByteArray> w = line.trimmed().split(':');
        if (w.size() != 3) continue;
        if (w[0] != user.toUtf8() && w[0] != QByteArray::number(uid)) continue;
        const qulonglong from = w[1].toULongLong(), count = w[2].toULongLong();
        if (count > 0) out.append(QStringLiteral("%1-%2").arg(from).arg(from + count - 1));
    }
    return out;
}
}

bool dropSubIds(const QString &user, uint uid)
{
    // (useradd is told to give none; an entry made some other way goes too)
    for (int round = 0; round < 2; ++round) {
        const QStringList u = subRanges(QStringLiteral("/etc/subuid"), user, uid), g = subRanges(QStringLiteral("/etc/subgid"), user, uid);
        if (u.isEmpty() && g.isEmpty()) return true;
        QStringList args{QStringLiteral("/usr/sbin/usermod")};
        for (const QString &r : u) args << QStringLiteral("--del-subuids") << r;
        for (const QString &r : g) args << QStringLiteral("--del-subgids") << r;
        args << user;
        run(args);
    }
    return subRanges(QStringLiteral("/etc/subuid"), user, uid).isEmpty() && subRanges(QStringLiteral("/etc/subgid"), user, uid).isEmpty();
}

bool setAccountOpen(uint uid, bool open)
{
    return run({QStringLiteral("/usr/sbin/usermod"), QStringLiteral("--expiredate"), open ? QString() : QStringLiteral("1"), accountFor(uid)}).code == 0;
}

bool isAdmin(const QString &user, uint gid)
{
    const struct group *g = getgrnam("sudo");
    if (!g) return false;
    const gid_t admin = g->gr_gid;
    int n = 64;
    std::vector<gid_t> groups(64);
    const QByteArray u = user.toUtf8();
    if (getgrouplist(u.constData(), gid_t(gid), groups.data(), &n) < 0) {
        groups.resize(size_t(n));
        if (getgrouplist(u.constData(), gid_t(gid), groups.data(), &n) < 0) return false;
    }
    for (int i = 0; i < n; ++i)
        if (groups[size_t(i)] == admin) return true;
    return false;
}

bool removeAccount(uint uid)
{
    const QString user = accountFor(uid);
    const auto known = uidOf(user);
    if (!known) return true;
    if (*known != uid) return false;
    Ran r = run({QStringLiteral("/usr/sbin/userdel"), user});
    if (r.code != 0) r = run({QStringLiteral("/usr/sbin/userdel"), QStringLiteral("--force"), user});
    QFile::remove(QStringLiteral("/var/mail/") + user);
    return !uidOf(user);
}

bool setPin(uint uid, const QByteArray &pin)
{
    const QString user = accountFor(uid);
    if (pin.isEmpty()) return run({QStringLiteral("/usr/bin/passwd"), QStringLiteral("--delete"), user}).code == 0;
    char salt[CRYPT_GENSALT_OUTPUT_SIZE];
    if (!crypt_gensalt_rn("$y$", 0, nullptr, 0, salt, sizeof salt)) return false;
    crypt_data data{};
    const char *hash = crypt_rn(pin.constData(), salt, &data, sizeof data);
    if (!hash || hash[0] == '*') { explicit_bzero(&data, sizeof data); return false; }
    QByteArray line = user.toLatin1() + ':' + QByteArray(hash) + '\n';
    explicit_bzero(&data, sizeof data);
    // The hash through standard input (chpasswd -e), never a command line
    const bool done = run({QStringLiteral("/usr/sbin/chpasswd"), QStringLiteral("--encrypted")}, line).code == 0;
    wipe(line);
    return done;
}

// ---- logind and systemd ----

QList<Session> sessions()
{
    QList<Session> out;
    const QDBusMessage r = loginCall(QStringLiteral("ListSessions"));
    if (!ok(r) || r.arguments().isEmpty()) return out;
    const QDBusArgument arg = r.arguments().constFirst().value<QDBusArgument>();
    arg.beginArray();
    while (!arg.atEnd()) {
        Session s;
        QString user, seat;
        arg.beginStructure();
        arg >> s.id >> s.uid >> user >> seat >> s.path;
        arg.endStructure();
        s.seat = seat;
        QDBusMessage get = QDBusMessage::createMethodCall(kLogin, s.path.path(), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
        get << QStringLiteral("org.freedesktop.login1.Session");
        const QDBusMessage props = QDBusConnection::systemBus().call(get, QDBus::Block, 5000);
        if (ok(props) && !props.arguments().isEmpty()) {
            const QVariantMap p = qdbus_cast<QVariantMap>(props.arguments().constFirst());
            s.active = p.value(QStringLiteral("Active")).toBool();
            s.remote = p.value(QStringLiteral("Remote")).toBool();
            s.cls = p.value(QStringLiteral("Class")).toString();
            s.state = p.value(QStringLiteral("State")).toString();
            s.tty = p.value(QStringLiteral("TTY")).toString();
            s.vt = p.value(QStringLiteral("VTNr")).toUInt();
            s.leader = p.value(QStringLiteral("Leader")).toUInt();
        }
        out.append(s);
    }
    arg.endArray();
    return out;
}

std::optional<Session> sessionOfPid(uint pid)
{
    const QDBusMessage r = loginCall(QStringLiteral("GetSessionByPID"), {pid});
    if (!ok(r) || r.arguments().isEmpty()) return std::nullopt;
    const QString path = r.arguments().constFirst().value<QDBusObjectPath>().path();
    for (const Session &s : sessions())
        if (s.path.path() == path) return s;
    return std::nullopt;
}

std::optional<Session> seatSessionOf(uint uid)
{
    std::optional<Session> best;
    for (const Session &s : sessions()) {
        if (s.uid != uid || s.seat != QLatin1String("seat0") || s.remote || s.state == QLatin1String("closing")) continue;
        if (s.cls != QLatin1String("user")) continue;
        if (!best || (s.active && !best->active)) best = s;
    }
    return best;
}

bool activateSession(const QString &id) { return ok(loginCall(QStringLiteral("ActivateSession"), {id})); }
bool lockSession(const QString &id) { return ok(loginCall(QStringLiteral("LockSession"), {id})); }
bool unlockSession(const QString &id) { return ok(loginCall(QStringLiteral("UnlockSession"), {id})); }
bool terminateUser(uint uid) { return ok(loginCall(QStringLiteral("TerminateUser"), {uid})); }
bool killUser(uint uid, int signal) { return ok(loginCall(QStringLiteral("KillUser"), {uid, signal})); }

bool anyLentProcess()
{
    for (const QString &pid : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool num = false;
        pid.toUInt(&num);
        if (!num) continue;
        QFile f(QStringLiteral("/proc/") + pid + QStringLiteral("/status"));
        if (!f.open(QIODevice::ReadOnly)) continue;
        for (const QByteArray &line : f.readAll().split('\n'))
            if (line.startsWith("Uid:")) {
                const QList<QByteArray> w = line.simplified().split(' ');
                if (w.size() >= 2 && isLentUid(w[1].toUInt())) return true;
                break;
            }
    }
    return false;
}

bool processesLeft(uint uid)
{
    const QStringList pids = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &pid : pids) {
        bool num = false;
        pid.toUInt(&num);
        if (!num) continue;
        QFile f(QStringLiteral("/proc/") + pid + QStringLiteral("/status"));
        if (!f.open(QIODevice::ReadOnly)) continue;
        // readAll: a /proc file's size says nothing
        for (const QByteArray &line : f.readAll().split('\n'))
            if (line.startsWith("Uid:")) {
                const QList<QByteArray> w = line.simplified().split(' ');
                if (w.size() >= 2 && w[1].toUInt() == uid) return true;
                break;
            }
    }
    return false;
}

bool programRunning(uint uid, const QByteArray &name)
{
    const QStringList pids = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &pid : pids) {
        bool num = false;
        pid.toUInt(&num);
        if (!num) continue;
        QFile f(QStringLiteral("/proc/") + pid + QStringLiteral("/status"));
        if (!f.open(QIODevice::ReadOnly)) continue;
        bool named = false;
        for (const QByteArray &line : f.readAll().split('\n')) {
            if (line.startsWith("Name:")) named = line.mid(5).trimmed() == name;
            else if (line.startsWith("Uid:")) {
                const QList<QByteArray> w = line.simplified().split(' ');
                if (named && w.size() >= 2 && w[1].toUInt() == uid) return true;
                break;
            }
        }
    }
    return false;
}

namespace
{
bool unitCall(const QString &method, const QString &unit)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                    QStringLiteral("org.freedesktop.systemd1.Manager"), method);
    m << unit << QStringLiteral("replace");
    return ok(QDBusConnection::systemBus().call(m, QDBus::Block, 30000));
}
}
bool startUnit(const QString &unit) { return unitCall(QStringLiteral("StartUnit"), unit); }
bool stopUnit(const QString &unit) { return unitCall(QStringLiteral("StopUnit"), unit); }
void daemonReload()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                    QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("Reload"));
    QDBusConnection::systemBus().call(m, QDBus::Block, 60000);
}

// ---- The protected lock ----

bool lockUp(uint uid)
{
    const QStringList pids = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &p : pids) {
        bool num = false;
        const uint pid = p.toUInt(&num);
        if (!num) continue;
        QFile comm(QStringLiteral("/proc/") + p + QStringLiteral("/comm"));
        if (!comm.open(QIODevice::ReadOnly) || comm.readAll().trimmed() != "zirah-lock") continue;
        if (zirah_trust::is_protected(pid_t(pid), -1, zirah_trust::protected_program::lock, uid_t(uid))) return true;
    }
    return false;
}

// ---- The space ----

bool swapPartHere() { return QFileInfo::exists(QStringLiteral("/var/lib/zirah/disk/swap")); }

qint64 memoryBytes()
{
    QFile f(QStringLiteral("/proc/meminfo"));
    if (!f.open(QIODevice::ReadOnly)) return 0;
    for (const QByteArray &line : f.readAll().split('\n'))
        if (line.startsWith("MemTotal:")) return line.simplified().split(' ').value(1).toLongLong() * 1024;
    return 0;
}

bool helperMake(const QByteArray &key, const QString &file, qint64 bytes, QString *why)
{
    QStringList argv{kPartsHelper, QStringLiteral("lend-space-make")};
    if (!file.isEmpty()) argv << file << QString::number(bytes);
    const Ran r = run(argv, key, 30 * 60 * 1000);   // (swap off can take a while)
    if (r.code == 0) return true;
    if (why) *why = helperWhy(r);
    return false;
}

bool helperOpen(const QByteArray &key, const QString &file, QString *why)
{
    QStringList argv{kPartsHelper, QStringLiteral("lend-space-open")};
    if (!file.isEmpty()) argv << file;
    const Ran r = run(argv, key, 5 * 60 * 1000);
    if (r.code == 0) return true;
    if (why) *why = helperWhy(r);
    return false;
}

bool helperClose(QString *why)
{
    const Ran r = run({kPartsHelper, QStringLiteral("lend-space-close")}, {}, 120000);
    if (r.code == 0) return true;
    if (why) *why = helperWhy(r);
    return false;
}

bool helperWipe(const QString &file, QString *why)
{
    QStringList argv{kPartsHelper, QStringLiteral("lend-space-wipe")};
    if (!file.isEmpty()) argv << file;
    const Ran r = run(argv, {}, 10 * 60 * 1000);
    if (r.code == 0) return true;
    if (why) *why = helperWhy(r);
    return false;
}

namespace
{
bool makeMountPoint(const QString &where)
{
    const QByteArray p = QFile::encodeName(where);
    if (::mkdir(p.constData(), 0700) != 0 && errno != EEXIST) return false;
    struct stat st{};
    return ::lstat(p.constData(), &st) == 0 && S_ISDIR(st.st_mode);
}
}

bool mountSpace(const QString &where, QString *why)
{
    if (!makeMountPoint(where)) { if (why) *why = QStringLiteral("Their folder couldn’t be made."); return false; }
    if (::mount(kSpaceDev, QFile::encodeName(where).constData(), "ext4", MS_NOSUID | MS_NODEV, nullptr) != 0) {
        if (why) *why = QStringLiteral("Their space couldn’t be opened (%1).").arg(QString::fromLocal8Bit(strerror(errno)));
        return false;
    }
    return true;
}

bool mountMemory(const QString &where, qint64 bytes, uint uid, uint gid, QString *why)
{
    if (!makeMountPoint(where)) { if (why) *why = QStringLiteral("Their folder couldn’t be made."); return false; }
    const QByteArray opts = "mode=0700,uid=" + QByteArray::number(uid) + ",gid=" + QByteArray::number(gid) + ",size=" + QByteArray::number(bytes);
    if (::mount("zirah-lend", QFile::encodeName(where).constData(), "tmpfs", MS_NOSUID | MS_NODEV, opts.constData()) != 0) {
        if (why) *why = QStringLiteral("Their space couldn’t be made in memory (%1).").arg(QString::fromLocal8Bit(strerror(errno)));
        return false;
    }
    return true;
}

bool mounted(const QString &where)
{
    QFile f(QStringLiteral("/proc/self/mountinfo"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    // field 5: the mount point, with spaces and the like as \ooo
    QByteArray want = QFile::encodeName(QDir::cleanPath(where));
    want.replace("\\", "\\134").replace(" ", "\\040").replace("\t", "\\011").replace("\n", "\\012");
    for (const QByteArray &line : f.readAll().split('\n'))
        if (line.split(' ').value(4) == want) return true;
    return false;
}

bool unmount(const QString &where)
{
    const QByteArray p = QFile::encodeName(where);
    for (int i = 0; i < 20 && mounted(where); ++i) {
        if (::umount2(p.constData(), UMOUNT_NOFOLLOW) == 0) continue;
        if (errno != EBUSY) break;
        ::usleep(250 * 1000);
    }
    // Still held (a process that wasn't stopped): out of sight now, gone when let go
    if (mounted(where)) ::umount2(p.constData(), MNT_DETACH | UMOUNT_NOFOLLOW);
    return !mounted(where);
}

bool fillHome(const QString &home, uint uid, uint gid, bool fresh)
{
    const QByteArray h = QFile::encodeName(home);
    if (fresh) {
        run({QStringLiteral("/usr/bin/cp"), QStringLiteral("-rT"), QStringLiteral("--no-preserve=ownership"), QStringLiteral("/etc/skel"), home});
        const QString lost = home + QStringLiteral("/lost+found");
        if (QFileInfo(lost).isDir()) QDir().rmdir(lost);
        run({QStringLiteral("/usr/bin/chown"), QStringLiteral("-R"), QStringLiteral("--no-dereference"),
             QStringLiteral("%1:%2").arg(uid).arg(gid), home});
    }
    if (::chown(h.constData(), uid, gid) != 0 || ::chmod(h.constData(), 0700) != 0) return false;
    // Lockers in their desktop: Podman with only their own id inside (they have
    // no subordinate ids), so an image's other owners become theirs. Written as
    // them: a link of theirs in the home can't send it anywhere else
    run({QStringLiteral("/usr/bin/setpriv"), QStringLiteral("--reuid=") + QString::number(uid), QStringLiteral("--regid=") + QString::number(gid),
         QStringLiteral("--clear-groups"), QStringLiteral("--"), QStringLiteral("/bin/sh"), QStringLiteral("-c"),
         QStringLiteral("umask 077; f=\"$1/.config/containers/storage.conf\"; [ -e \"$f\" ] && exit 0; mkdir -p \"$1/.config/containers\" && "
                        "printf '%s\\n' '# zirah-lendd: no subordinate ids while this computer is lent' '[storage]' 'driver = \"overlay\"' "
                        "'[storage.options.overlay]' 'ignore_chown_errors = \"true\"' > \"$f\""),
         QStringLiteral("zirah-lend"), home});
    return true;
}

Things countThings(const QString &home)
{
    Things t;
    QDirIterator it(home, QDir::Files | QDir::NoSymLinks | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QString rel = it.filePath().mid(home.size());
        if (rel.contains(QLatin1String("/."))) continue;   // settings, caches, apps' own
        const QFileInfo fi = it.fileInfo();
        if (!fi.isFile() || fi.isSymLink()) continue;
        ++t.files;
        t.bytes += fi.size();
        if (t.files > 1000000) break;
    }
    return t;
}

bool copyThings(const QString &from, const QString &to, uint uid, uint gid, const QString &savedBy, QString *why)
{
    // Root reads their things (regular files only, outside the hidden
    // folders: no links followed); the owner makes the folder and writes the
    // copy, so root makes and changes nothing in the owner's home. tar keeps
    // no marks of theirs ("Open normally" among them); each copy is marked as
    // saved by them, so it opens "just this once" first (src/once/CONTRACT.md)
    const Ran r = run({QStringLiteral("/bin/sh"), QStringLiteral("-c"),
                       QStringLiteral("cd \"$1\" && find . -xdev -type f ! -path '*/.*' -print0 | tar --null -T - -cf - | "
                                      "setpriv --reuid=\"$2\" --regid=\"$3\" --init-groups -- "
                                      "sh -c 'umask 077 && mkdir -- \"$1\" && tar -C \"$1\" -xf - --no-same-owner --no-same-permissions && "
                                      "exec /usr/libexec/zirah/zirah-lendd --mark-saved \"$1\" \"$2\"' zirah-lend \"$4\" \"$5\""),
                       QStringLiteral("zirah-lend"), from, QString::number(uid), QString::number(gid), to, savedBy},
                      {}, 60 * 60 * 1000);
    if (r.code != 0) {
        if (why) *why = QStringLiteral("Their things couldn’t all be copied (%1).").arg(QString::fromUtf8(r.err).trimmed().section(u'\n', -1));
        return false;
    }
    return true;
}

int markSaved(const QString &dir, const QString &savedBy)
{
    // As the owner (setpriv above): every regular file under @dir, no links followed
    if (::geteuid() == 0) return 2;
    const QByteArray v = savedBy.toUtf8().left(200);
    int failed = 0;
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QByteArray f = QFile::encodeName(it.next());
        struct stat st {};
        if (::lstat(f.constData(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
        if (::lsetxattr(f.constData(), "user.zirah.saved-by", v.constData(), size_t(v.size()), 0) != 0) ++failed;
        ::lremovexattr(f.constData(), "user.zirah.opened");
    }
    return failed ? 1 : 0;
}

// ---- The Partner's folder ----

namespace
{
// A user namespace whose one id is the owner's, seen as the borrower's: the
// id map an id-mapped mount needs (inside = on the disk, outside = shown)
int mappingNamespace(uint ownerUid, uint ownerGid, uint uid, uint gid)
{
    int ready[2], hold[2];
    if (::pipe2(ready, O_CLOEXEC) != 0) return -1;
    if (::pipe2(hold, O_CLOEXEC) != 0) { ::close(ready[0]); ::close(ready[1]); return -1; }
    const pid_t child = ::fork();
    if (child < 0) { for (int fd : {ready[0], ready[1], hold[0], hold[1]}) ::close(fd); return -1; }
    if (child == 0) {
        // (only async-signal-safe calls here. Its own copy of the hold
        // pipe's writing end goes first, or its read would never end)
        ::close(ready[0]);
        ::close(hold[1]);
        char c = ::unshare(CLONE_NEWUSER) == 0 ? 'y' : 'n';
        (void)!::write(ready[1], &c, 1);
        (void)!::read(hold[0], &c, 1);   // until the parent has the namespace
        ::_exit(0);
    }
    ::close(ready[1]);
    ::close(hold[0]);
    char c = 'n';
    int ns = -1;
    if (::read(ready[0], &c, 1) == 1 && c == 'y') {
        const QString proc = QStringLiteral("/proc/%1/").arg(child);
        const auto put = [&proc](const char *file, const QByteArray &text) {
            QFile f(proc + QLatin1String(file));
            return f.open(QIODevice::WriteOnly) && f.write(text) == text.size();
        };
        if (put("uid_map", QByteArray::number(ownerUid) + ' ' + QByteArray::number(uid) + " 1\n") && put("setgroups", "deny")
            && put("gid_map", QByteArray::number(ownerGid) + ' ' + QByteArray::number(gid) + " 1\n"))
            ns = ::open(QFile::encodeName(proc + QStringLiteral("ns/user")).constData(), O_RDONLY | O_CLOEXEC);
    }
    ::close(ready[0]);
    ::close(hold[1]);
    ::waitpid(child, nullptr, 0);
    return ns;
}
}

bool bindShare(const QString &from, const QString &to, uint ownerUid, uint ownerGid, uint uid, uint gid, QString *why)
{
    const QFileInfo src(from);
    struct stat st{};
    // Exactly the folder named: no link anywhere on the way, the owner's own
    if (src.canonicalFilePath() != QDir::cleanPath(from) || ::lstat(QFile::encodeName(from).constData(), &st) != 0 || !S_ISDIR(st.st_mode)
        || st.st_uid != ownerUid) {
        if (why) *why = QStringLiteral("That folder can’t be shared.");
        return false;
    }
    if (!makeMountPoint(to) || ::chown(QFile::encodeName(to).constData(), uid, gid) != 0) {
        if (why) *why = QStringLiteral("The shared folder’s place couldn’t be made.");
        return false;
    }
    const int tree = int(::syscall(SYS_open_tree, AT_FDCWD, QFile::encodeName(from).constData(), OPEN_TREE_CLONE | OPEN_TREE_CLOEXEC));
    if (tree < 0) {
        if (why) *why = QStringLiteral("That folder can’t be shared (%1).").arg(QString::fromLocal8Bit(strerror(errno)));
        return false;
    }
    mount_attr attr{};
    attr.attr_set = MOUNT_ATTR_RDONLY | MOUNT_ATTR_NOSUID | MOUNT_ATTR_NODEV | MOUNT_ATTR_NOEXEC;
    const int ns = mappingNamespace(ownerUid, ownerGid, uid, gid);
    bool done = false;
    if (ns >= 0) {
        mount_attr idmap = attr;
        idmap.attr_set |= MOUNT_ATTR_IDMAP;
        idmap.userns_fd = quint64(ns);
        done = ::syscall(SYS_mount_setattr, tree, "", AT_EMPTY_PATH, &idmap, sizeof idmap) == 0;
        ::close(ns);
    }
    // Without id mapping (a file system that can't): read-only all the same;
    // they see what anyone may read
    if (!done) done = ::syscall(SYS_mount_setattr, tree, "", AT_EMPTY_PATH, &attr, sizeof attr) == 0;
    if (done) done = ::syscall(SYS_move_mount, tree, "", AT_FDCWD, QFile::encodeName(to).constData(), MOVE_MOUNT_F_EMPTY_PATH) == 0;
    const int e = errno;
    ::close(tree);
    if (!done && why) *why = QStringLiteral("That folder couldn’t be shared (%1).").arg(QString::fromLocal8Bit(strerror(e)));
    return done;
}

// ---- Walls in the file system ----

QJsonObject closeHomes()
{
    QJsonObject before;
    for (const Person &p : people()) {
        if (p.home.isEmpty() || !p.home.startsWith(QLatin1String("/home/"))) continue;
        const QByteArray h = QFile::encodeName(p.home);
        struct stat st{};
        if (::lstat(h.constData(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != p.uid) continue;
        if ((st.st_mode & 077) == 0) continue;
        if (::chmod(h.constData(), 0700) == 0) before.insert(p.home, int(st.st_mode & 07777));
    }
    return before;
}

void reopenHomes(const QJsonObject &before)
{
    for (auto it = before.begin(); it != before.end(); ++it) {
        const QByteArray h = QFile::encodeName(it.key());
        struct stat st{};
        if (::lstat(h.constData(), &st) == 0 && S_ISDIR(st.st_mode) && (st.st_mode & 07777) == 0700) ::chmod(h.constData(), mode_t(it.value().toInt()) & 07777);
    }
}

namespace
{
QString dropIn(const QString &unit) { return QStringLiteral("/run/systemd/system/") + unit + QStringLiteral(".d/50-zirah-lend.conf"); }
QString walledPaths(uint uid)
{
    QStringList paths;
    static const QRegularExpression plain(QStringLiteral("^/[A-Za-z0-9_./@+-]+$"));
    for (const Person &p : people()) {
        if (p.uid == uid) continue;
        // (their apps' names and command lines are in the cgroup tree too)
        for (const QString &path : {p.home, QStringLiteral("/run/user/%1").arg(p.uid), QStringLiteral("/media/") + p.user,
                                    QStringLiteral("/sys/fs/cgroup/user.slice/user-%1.slice").arg(p.uid)})
            if (plain.match(path).hasMatch() && path != QLatin1String("/home") && !path.contains(QLatin1String(".."))) paths.append(u'-' + path);
    }
    return paths.join(u' ');
}
bool put(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(text);
    if (!f.commit()) return false;
    ::chmod(QFile::encodeName(path).constData(), 0644);
    return true;
}
}

bool writeDropIns(uint uid, const QString &user, bool homeDevices, bool internet)
{
    QByteArray walls = walledPaths(uid).toUtf8();
    // Without "Your home devices": no printing through CUPS's socket and no
    // finding devices through Avahi's (both run as root, past the firewall;
    // Avahi's bus name is closed to them in org.zirah.Lend.conf)
    if (!homeDevices) walls += QByteArray(walls.isEmpty() ? "" : " ") + "-/run/cups -/run/avahi-daemon";
    // Without the internet: no names looked up through resolved's own socket
    // (its bus name is closed to them too), which would carry anything out
    if (!internet) walls += QByteArray(walls.isEmpty() ? "" : " ") + "-/run/systemd/resolve";
    const QByteArray paths = walls.isEmpty() ? QByteArray() : "InaccessiblePaths=" + walls + "\n";
    const QByteArray head = "# zirah-lendd (src/lend): the desktop of someone this computer is lent to,\n"
                            "# while it's lent. Their own /tmp, and other people's homes and runtime\n"
                            "# folders not there at all.\n";
    // Their service manager starts every app they open (the shell starts apps
    // as its units), the portals, Flatpak and the terminal: there /proc shows
    // only their own processes, not the owner's frozen apps and the files
    // named in their command lines. No core files of their crashes either: a
    // crashed app's memory holds what they typed and saw, and the owner could
    // read it after they've gone (the journal still names the crash, without
    // that; Console leaves it out of the owner's list, src/console). The
    // desktop's own unit says the same (zirah-lent-session@.service), and so
    // does /etc/security/limits.d/30-zirah-lent.conf, as pam_limits comes after
    const bool a = put(dropIn(QStringLiteral("user@%1.service").arg(uid)),
                       head + "# Only their own processes in /proc; no core files (a crashed app's memory, what they typed).\n"
                              "[Service]\nPrivateTmp=yes\nProtectProc=invisible\nLimitCORE=0\n" + paths);
    // The desktop itself (Wayfire, the shell, the lock and Zirah's helpers)
    // keeps the whole /proc: the kernel hides a setgid program from everyone
    // else there, so Wayfire couldn't know its own shell and lock. Nothing of
    // theirs is to run in it: Workflows' agent and editor, which run a
    // person's own commands, aren't there (apps open as units, above)
    const bool b = put(dropIn(QStringLiteral("zirah-lent-session@%1.service").arg(user)),
                       head + "# Workflows can't start here (it runs a person's own commands).\n"
                              "[Unit]\nJoinsNamespaceOf=user@" + QByteArray::number(uid) + ".service\n[Service]\nPrivateTmp=yes\n"
                       + "InaccessiblePaths=" + walls + (walls.isEmpty() ? "" : " ") + "-/usr/libexec/zirah-workflows-agent -/usr/bin/zirah-workflows\n");
    daemonReload();
    return a && b;
}

void removeDropIns(uint uid, const QString &user)
{
    for (const QString &unit : {QStringLiteral("user@%1.service").arg(uid), QStringLiteral("zirah-lent-session@%1.service").arg(user)}) {
        const QString f = dropIn(unit);
        QFile::remove(f);
        QDir().rmdir(QFileInfo(f).path());
    }
    daemonReload();
}

// ---- Networks, freezing, leftovers ----

QStringList onLinkPrefixes(bool v6)
{
    QStringList out;
    const Ran r = run({QStringLiteral("/usr/sbin/ip"), QStringLiteral("-j"), v6 ? QStringLiteral("-6") : QStringLiteral("-4"), QStringLiteral("route"),
                       QStringLiteral("show"), QStringLiteral("table"), QStringLiteral("main")});
    if (r.code != 0) return out;
    for (const QJsonValue &v : QJsonDocument::fromJson(r.out).array()) {
        const QJsonObject o = v.toObject();
        const QString dst = o.value(QLatin1String("dst")).toString(), dev = o.value(QLatin1String("dev")).toString();
        if (o.contains(QLatin1String("gateway")) || dst.isEmpty() || dst == QLatin1String("default") || dev == QLatin1String("lo")) continue;
        if (o.value(QLatin1String("type")).toString(QStringLiteral("unicast")) != QLatin1String("unicast")) continue;
        out.append(dst);
    }
    out.removeDuplicates();
    return out.mid(0, 64);
}

bool freezeApps(uint uid, bool frozen)
{
    // Their apps, their background services and their containers (the desktop
    // itself and its lock stay, in the session's own scope)
    bool ok = false;
    for (const char *slice : {"app.slice", "background.slice", "user.slice"}) {
        QFile f(QStringLiteral("/sys/fs/cgroup/user.slice/user-%1.slice/user@%1.service/%2/cgroup.freeze").arg(uid).arg(QLatin1String(slice)));
        if (!f.open(QIODevice::WriteOnly)) continue;
        if (f.write(frozen ? "1" : "0") == 1 && qstrcmp(slice, "app.slice") == 0) ok = true;
    }
    return ok;
}

void unmountUnder(const QStringList &roots)
{
    QFile f(QStringLiteral("/proc/self/mountinfo"));
    if (!f.open(QIODevice::ReadOnly)) return;
    QStringList found;
    for (const QByteArray &line : f.readAll().split('\n')) {
        const QList<QByteArray> parts = line.split(' ');
        if (parts.size() < 5) continue;
        // (octal escapes: \040 for a space)
        QByteArray at = parts.at(4);
        for (int i = at.indexOf('\\'); i >= 0 && i + 3 < at.size(); i = at.indexOf('\\', i + 1))
            at.replace(i, 4, QByteArray(1, char(at.mid(i + 1, 3).toInt(nullptr, 8))));
        const QString where = QFile::decodeName(at);
        for (const QString &root : roots)
            if (where == root || where.startsWith(root + u'/')) found.append(where);
    }
    // The deepest first
    std::sort(found.begin(), found.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
    for (const QString &where : found) unmount(where);
}

namespace
{
bool namesLentUid(const QJsonValue &v)
{
    const QJsonObject o = v.toObject();
    if (o.value(QLatin1String("operand")).toString() == QLatin1String("user.id")) {
        bool ok = false;
        const uint u = o.value(QLatin1String("data")).toString().toUInt(&ok);
        if (ok && isLentUid(u)) return true;
    }
    for (const QJsonValue &each : o.value(QLatin1String("list")).toArray())
        if (namesLentUid(each)) return true;
    return false;
}
}

int forgetFirewallAnswers()
{
    int n = 0;
    const QString dir = QStringLiteral("/etc/opensnitchd/rules");
    for (const QString &f : QDir(dir).entryList({QStringLiteral("*.json")}, QDir::Files)) {
        const QJsonObject rule = loadJson(dir + u'/' + f);
        // (the engine drops a rule whose file goes)
        if (namesLentUid(rule.value(QLatin1String("operator"))) && QFile::remove(dir + u'/' + f)) ++n;
    }
    return n;
}

bool opensnitchRunning()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                    QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("GetUnit"));
    m << QStringLiteral("opensnitch.service");
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 5000);
    if (!ok(r) || r.arguments().isEmpty()) return false;
    QDBusMessage get = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), qdbus_cast<QDBusObjectPath>(r.arguments().constFirst()).path(),
                                                      QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    get << QStringLiteral("org.freedesktop.systemd1.Unit") << QStringLiteral("ActiveState");
    const QDBusMessage a = QDBusConnection::systemBus().call(get, QDBus::Block, 5000);
    return ok(a) && !a.arguments().isEmpty() && qdbus_cast<QDBusVariant>(a.arguments().constFirst()).variant().toString() == QLatin1String("active");
}

// ---- The disks here before (for "may they open this stick?") ----

namespace
{
const QString kDisks = QStringLiteral("/run/zirah/lend-disks");
QByteArray hashOf(const QByteArray &serial) { return QCryptographicHash::hash("zirah-lend:" + serial, QCryptographicHash::Sha256).toHex(); }
// udev's record of a block device: its serials
QList<QByteArray> serialsOf(const QString &udevFile)
{
    QList<QByteArray> out;
    QFile f(udevFile);
    if (!f.open(QIODevice::ReadOnly)) return out;
    for (const QByteArray &line : f.read(1 << 16).split('\n'))
        if (line.startsWith("E:ID_SERIAL=") || line.startsWith("E:ID_SERIAL_SHORT=")) {
            const QByteArray v = line.mid(line.indexOf('=') + 1).trimmed();
            if (!v.isEmpty()) out.append(v);
        }
    return out;
}
}

void writeDisksPresent()
{
    QByteArrayList hashes;
    for (const QString &f : QDir(QStringLiteral("/run/udev/data")).entryList({QStringLiteral("b*")}, QDir::Files))
        for (const QByteArray &s : serialsOf(QStringLiteral("/run/udev/data/") + f)) hashes.append(hashOf(s));
    std::sort(hashes.begin(), hashes.end());
    hashes.erase(std::unique(hashes.begin(), hashes.end()), hashes.end());
    QDir().mkpath(QStringLiteral("/run/zirah"));
    QSaveFile out(kDisks);
    if (!out.open(QIODevice::WriteOnly)) return;
    out.write(hashes.join('\n') + '\n');
    if (out.commit()) ::chmod(QFile::encodeName(kDisks).constData(), 0644);
}

void removeDisksPresent() { QFile::remove(kDisks); }

int mountableCheck(const QString &device, const QString &serial)
{
    // 0: a stick that came while it's lent; 1: one that was here before (the
    // owner's), or one that can't be told apart
    QFile f(kDisks);
    if (!f.open(QIODevice::ReadOnly)) return 1;
    const QList<QByteArray> before = f.readAll().split('\n');
    QList<QByteArray> serials;
    if (!serial.isEmpty()) serials.append(serial.toUtf8());
    if (!device.isEmpty()) {
        // (polkitd may have no /dev of its own: then the kernel's block list says the numbers)
        QString numbers;
        struct stat st{};
        if (::stat(QFile::encodeName(device).constData(), &st) == 0 && S_ISBLK(st.st_mode)) {
            numbers = QStringLiteral("%1:%2").arg(major(st.st_rdev)).arg(minor(st.st_rdev));
        } else {
            static const QRegularExpression name(QStringLiteral("^/dev/([A-Za-z0-9._-]{1,64})$"));
            const QString n = name.match(device).captured(1);
            QFile dev(QStringLiteral("/sys/class/block/%1/dev").arg(n));
            if (n.isEmpty() || !dev.open(QIODevice::ReadOnly)) return 1;
            numbers = QString::fromLatin1(dev.readAll()).trimmed();
            if (!QRegularExpression(QStringLiteral("^\\d+:\\d+$")).match(numbers).hasMatch()) return 1;
        }
        serials += serialsOf(QStringLiteral("/run/udev/data/b") + numbers);
    }
    if (serials.isEmpty()) return 1;
    for (const QByteArray &s : serials)
        if (before.contains(hashOf(s))) return 1;
    return 0;
}

// ---- Facts for the note ----

QByteArray startupPrint()
{
    QCryptographicHash all(QCryptographicHash::Sha256);
    for (const char *esp : {"/efi", "/boot/efi", "/boot"}) {
        const QString root = QString::fromLatin1(esp);
        if (!QFileInfo(root + QStringLiteral("/EFI")).isDir()) continue;
        QStringList files;
        QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) files.append(it.next());
        files.sort();
        for (const QString &f : files) {
            QFile in(f);
            if (!in.open(QIODevice::ReadOnly)) continue;
            QCryptographicHash one(QCryptographicHash::Sha256);
            one.addData(&in);
            all.addData(f.toUtf8() + '\0' + one.result());
        }
        break;
    }
    QFile sb(QStringLiteral("/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c"));
    if (sb.open(QIODevice::ReadOnly)) all.addData(QByteArray("SecureBoot\0", 11) + sb.readAll());
    return all.result().toHex();
}

QStringList wifiInterfaces()
{
    QStringList out;
    for (const QString &i : QDir(QStringLiteral("/sys/class/net")).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System))
        if (QFileInfo::exists(QStringLiteral("/sys/class/net/") + i + QStringLiteral("/wireless"))
            || QFileInfo::exists(QStringLiteral("/sys/class/net/") + i + QStringLiteral("/phy80211")))
            out.append(i);
    return out;
}

// ---- Small things ----

QByteArray randomBytes(int n)
{
    QByteArray b(n, '\0');
    qsizetype got = 0;
    while (got < n) {
        const ssize_t r = ::getrandom(b.data() + got, size_t(n - got), 0);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return {};
        got += r;
    }
    return b;
}

bool writeSecret(const QString &path, const QByteArray &data)
{
    const QByteArray p = QFile::encodeName(path), tmp = p + ".new";
    ::unlink(tmp.constData());
    const int fd = ::open(tmp.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return false;
    const bool ok = ::write(fd, data.constData(), size_t(data.size())) == data.size() && ::fsync(fd) == 0;
    ::close(fd);
    if (!ok || ::rename(tmp.constData(), p.constData()) != 0) { ::unlink(tmp.constData()); return false; }
    return true;
}

QByteArray readSecret(const QString &path, qint64 limit)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.read(limit);
}

void wipe(QByteArray &b)
{
    if (!b.isEmpty()) explicit_bzero(b.data(), size_t(b.size()));
    b.clear();
}

bool saveJson(const QString &path, const QJsonObject &o, int mode)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    if (!f.commit()) return false;
    ::chmod(QFile::encodeName(path).constData(), mode_t(mode));
    return true;
}

QJsonObject loadJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(16 << 20)).object();
}
}
