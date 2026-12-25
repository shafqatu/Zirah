#include "camerastrict.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QProcess>

#include <QProcessEnvironment>
#include <QRegularExpression>

#include <grp.h>
#include <pwd.h>
#include <unistd.h>
#include <sys/xattr.h>

namespace camerastrict
{
namespace
{
const char *kRule = "/run/udev/rules.d/71-zirah-camera-strict.rules";
const QByteArray kRuleText =
    "# Written by Zirah's security service (src/securityd/camerastrict.h): the\n"
    "# Strict level. Cameras belong to the group only PipeWire and WirePlumber run\n"
    "# with, and no one gets an ACL for them: every camera use goes through PipeWire,\n"
    "# where Zirah asks. Removed again at Standard.\n"
    "SUBSYSTEM==\"video4linux\", TAG-=\"uaccess\", GROUP=\"zirah-camera\", MODE=\"0660\"\n"
    "SUBSYSTEM==\"media\", TAG-=\"uaccess\", GROUP=\"zirah-camera\", MODE=\"0660\"\n";

void dropAcls()
{
    const QDir dev(QStringLiteral("/dev"));
    for (const QString &n : dev.entryList({QStringLiteral("video*"), QStringLiteral("media*"), QStringLiteral("v4l-subdev*")}, QDir::System))
        ::removexattr(dev.filePath(n).toLocal8Bit().constData(), "system.posix_acl_access");
}

const char *kDropIn = "/run/systemd/system/user@.service.d/60-zirah-camera.conf";
const QStringList kUserUnits{QStringLiteral("pipewire.socket"), QStringLiteral("pipewire.service"), QStringLiteral("wireplumber.service")};

// The signed-in people (their user managers run): /run/user/<uid> with a systemd folder
QList<uint> signedIn()
{
    QList<uint> out;
    for (const QString &n : QDir(QStringLiteral("/run/user")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        const uint uid = n.toUInt(&ok);
        if (ok && uid >= 1000 && QFileInfo::exists(QStringLiteral("/run/user/%1/systemd/private").arg(uid))) out << uid;
    }
    return out;
}

int sysCtl(const QStringList &args)
{
    return QProcess::execute(QStringLiteral("systemctl"), args);
}

// The person's own PipeWire units masked (all users, until the next start), and
// user@.service wanting the Strict ones for anyone who signs in later
void setMasks(bool strict)
{
    // Readable by every person's user manager (this service's umask is 0077)
    QDir().mkpath(QStringLiteral("/run/systemd/user"));
    QFile::setPermissions(QStringLiteral("/run/systemd/user"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup
                                                               | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther);
    for (const QString &u : kUserUnits) {
        const QString path = QStringLiteral("/run/systemd/user/") + u;
        QFile::remove(path);
        if (strict) QFile::link(QStringLiteral("/dev/null"), path);
    }
    QFile dropIn(QString::fromLatin1(kDropIn));
    if (strict) {
        QDir().mkpath(QFileInfo(dropIn).path());
        if (dropIn.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            dropIn.write("# Written by Zirah's security service at the Strict level (camerastrict.h)\n"
                         "[Unit]\nWants=zirah-pipewire@%i.service zirah-wireplumber@%i.service\n");
            dropIn.close();
            dropIn.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
        }
    } else {
        dropIn.remove();
    }
    sysCtl({QStringLiteral("daemon-reload")});
}

// One person's PipeWire changes over, in the background (SetLevel answers at once), as a
// transient system service (outside this service's own walls). Changes run one at a time
// (a lock), each applies the level as it is when it runs (the drop-in is there at Strict),
// and each checks the result and tries again (up to three times): the person's own units
// stop (killed after two seconds) before the Strict ones start, and the other way round
void switchUser(uint uid, bool)
{
    const passwd *pw = ::getpwuid(uid);
    if (!pw) return;
    const QString name = QString::fromLocal8Bit(pw->pw_name);
    static const QRegularExpression plain(QStringLiteral("^[a-z_][a-z0-9_.-]*$"));
    if (!plain.match(name).hasMatch()) return;
    const QString u = QString::number(uid);
    QString script = QStringLiteral(
        "exec 9>/run/zirah-camera-switch.lock; flock 9\n"
        "U=\"@U@\"; R=\"timeout 20 runuser -u @NAME@ -- env XDG_RUNTIME_DIR=/run/user/@U@ DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/@U@/bus systemctl --user\"\n"
        "up() { $R is-active -q \"$1\"; }\n"
        "sysup() { systemctl is-active -q \"$1\"; }\n"
        "for try in 1 2 3; do\n"
        "  $R daemon-reload\n"
        "  if [ -e @DROPIN@ ]; then\n"
        "    $R stop --no-block pipewire.socket pipewire.service wireplumber.service\n"
        "    sleep 2; $R kill --signal=SIGKILL pipewire.service wireplumber.service 2>/dev/null\n"
        "    timeout 20 systemctl start zirah-pipewire@$U.service zirah-wireplumber@$U.service\n"
        "    if ! up pipewire.service && ! up wireplumber.service && sysup zirah-pipewire@$U.service && sysup zirah-wireplumber@$U.service; then break; fi\n"
        "  else\n"
        "    systemctl stop --no-block zirah-wireplumber@$U.service zirah-pipewire@$U.service\n"
        "    sleep 2; systemctl kill --signal=SIGKILL zirah-wireplumber@$U.service zirah-pipewire@$U.service 2>/dev/null\n"
        "    $R reset-failed pipewire.socket pipewire.service wireplumber.service 2>/dev/null\n"
        "    $R start pipewire.socket pipewire.service wireplumber.service\n"
        "    if up pipewire.service && up wireplumber.service && ! sysup zirah-pipewire@$U.service; then break; fi\n"
        "  fi\n"
        "  sleep 2\n"
        "done\n"
        // PipeWire's other long-lived clients don't connect again by themselves: the
        // PulseAudio server and the portals (screen sharing, the camera portal)
        "$R try-restart pipewire-pulse.service xdg-desktop-portal.service xdg-desktop-portal-zirah.service\n");
    script.replace(QStringLiteral("@U@"), u).replace(QStringLiteral("@NAME@"), name).replace(QStringLiteral("@DROPIN@"), QString::fromLatin1(kDropIn));
    QProcess::startDetached(QStringLiteral("systemd-run"),
                            {QStringLiteral("--no-block"), QStringLiteral("--collect"), QStringLiteral("--quiet"),
                             QStringLiteral("--unit=zirah-camera-switch-%1-%2").arg(u).arg(QDateTime::currentMSecsSinceEpoch()),
                             QStringLiteral("/bin/sh"), QStringLiteral("-c"), script});
}

void retrigger()
{
    QProcess::execute(QStringLiteral("udevadm"), {QStringLiteral("control"), QStringLiteral("--reload")});
    QProcess::execute(QStringLiteral("udevadm"), {QStringLiteral("trigger"), QStringLiteral("--action=change"),
                                                  QStringLiteral("--subsystem-match=video4linux"), QStringLiteral("--subsystem-match=media")});
    QProcess::execute(QStringLiteral("udevadm"), {QStringLiteral("settle"), QStringLiteral("--timeout=5")});
}
}

bool apply(bool strict)
{
    QFile rule(QString::fromLatin1(kRule));
    // Which PipeWire runs: switched only when the level changes (or what runs doesn't match it)
    const bool strictNow = QFileInfo::exists(QString::fromLatin1(kDropIn));
    if (strict && !::getgrnam("zirah-camera")) return false;   // without the group PipeWire would lose the cameras too
    if (strict != strictNow && QFileInfo::exists(QStringLiteral("/usr/lib/systemd/system/zirah-pipewire@.service"))) {
        setMasks(strict);
        for (uint uid : signedIn()) switchUser(uid, strict);
    }
    if (strict) {
        bool changed = true;
        if (rule.open(QIODevice::ReadOnly)) {
            changed = rule.readAll() != kRuleText;
            rule.close();
        }
        if (changed) {
            QDir().mkpath(QStringLiteral("/run/udev/rules.d"));
            if (!rule.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
            rule.write(kRuleText);
            rule.close();
        }
        retrigger();
        dropAcls();   // the ACL the person's sign-in gave stays otherwise
        return true;
    }
    if (rule.exists()) {
        rule.remove();
        retrigger();   // systemd's uaccess hands the ACL to whoever is signed in again
        // …and the devices go back to Debian's group
        const QDir dev(QStringLiteral("/dev"));
        const group *video = ::getgrnam("video");
        for (const QString &n : dev.entryList({QStringLiteral("video*"), QStringLiteral("media*"), QStringLiteral("v4l-subdev*")}, QDir::System))
            if (video && ::chown(dev.filePath(n).toLocal8Bit().constData(), 0, video->gr_gid) != 0)
                qWarning("zirah-securityd: /dev/%s stays the strict cameras' group: %s", qPrintable(n), strerror(errno));
    }
    return true;
}

void answer(unsigned uid, const QString &node, bool allow)
{
    QProcess p;
    QProcessEnvironment env;
    env.insert(QStringLiteral("PIPEWIRE_REMOTE"), QStringLiteral("/run/user/%1/pipewire-0").arg(uid));
    env.insert(QStringLiteral("XDG_RUNTIME_DIR"), QStringLiteral("/run/user/%1").arg(uid));
    p.setProcessEnvironment(env);
    p.start(QStringLiteral("pw-metadata"), {QStringLiteral("-n"), QStringLiteral("zirah-camera"), QStringLiteral("0"),
                                            QStringLiteral("answer.") + node, allow ? QStringLiteral("allow") : QStringLiteral("deny")});
    if (!p.waitForFinished(5000)) p.kill();
}

void userSession(unsigned uid, bool strict)
{
    if (strict && QFileInfo::exists(QString::fromLatin1(kDropIn))) switchUser(uid, true);
}
}
