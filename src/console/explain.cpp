#include "explain.h"
#include "opener.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QList>
#include <QMutex>
#include <QRegularExpression>

namespace console
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("Explain", s); }

struct Rule { QRegularExpression source, message; const char *text; };
const QList<Rule> &rules()
{
    static const QList<Rule> list{
        {QRegularExpression(), QRegularExpression("Out of memory: Killed process|oom-kill|invoked oom-killer", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A program used up all free memory, so Linux stopped it to keep the computer running. Closing other apps, or giving the program less work, helps.")},
        {QRegularExpression(), QRegularExpression("segfault at|general protection", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A program tried to use memory it didn't own and was stopped. That's a bug in the program; Crash reports has the details.")},
        {QRegularExpression(), QRegularExpression("apparmor=\"DENIED\"", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "AppArmor stopped an app from doing something its profile doesn't allow. Usually harmless; if an app stops working because of it, its profile needs a change.")},
        // (before the general "Failed to start": run0 says that too when it wasn't allowed)
        {QRegularExpression("^run0$"), QRegularExpression("Access denied|authentication required", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A sudo command (run0 on Zirah) didn't run: its question was cancelled, or not answered with the right password or finger.")},
        {QRegularExpression(), QRegularExpression("Failed to start|failed with result|Main process exited, code=exited, status=[1-9]", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A service didn't start or stopped with an error. Task Manager › Services shows which ones are failing now.")},
        {QRegularExpression("^kernel$"), QRegularExpression("I/O error|critical medium error|Buffer I/O error", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "The disk couldn't read or write somewhere. Once is chance; if it repeats, back up your files soon, as the disk may be failing.")},
        {QRegularExpression("^kernel$"), QRegularExpression("EXT4-fs error|BTRFS error|XFS .*corrupt", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "The file system found damage. Zirah will check it at the next start; back up anything important.")},
        {QRegularExpression("^kernel$"), QRegularExpression("ACPI.*(BIOS|firmware) bug|ACPI Error|ACPI BIOS Error", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A small mistake in this computer's firmware that Linux works around. Usually harmless.")},
        {QRegularExpression("^kernel$"), QRegularExpression("Direct firmware load .* failed|firmware: failed to load", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A device asked for firmware that isn't installed. It may work without it, or need it: Control Panel › Drivers lists what this computer needs.")},
        {QRegularExpression("^kernel$"), QRegularExpression("usb .*: New USB device found|new .*USB device number", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A USB device was plugged in.")},
        {QRegularExpression("^kernel$"), QRegularExpression("USB disconnect", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A USB device was unplugged.")},
        {QRegularExpression("^kernel$"), QRegularExpression("nouveau .*(fault|error)", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "The free NVIDIA driver hit a problem. It usually recovers; Control Panel › Drivers says whether a better driver exists for this GPU.")},
        {QRegularExpression("^(sudo|su|polkitd|polkit-agent-helper-1|unix_chkpwd|login|greetd)$"), QRegularExpression("authentication failure|incorrect password|password check failed|FAILED", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "Someone typed a wrong password. If it wasn't you, check who has access to this computer.")},
        {QRegularExpression("^sudo$"), QRegularExpression("COMMAND=", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A command was run as administrator, after a password was given.")},
        // sudo is run0 on Zirah: polkitd's line names the command ([run0 -- …]), systemd's the file that ran
        {QRegularExpression("^polkitd$"), QRegularExpression("authorization for action org\\.freedesktop\\.systemd1\\.manage-units .*\\[run0[ \\]]"),
         QT_TRANSLATE_NOOP("Explain", "Someone allowed a command to run as administrator with sudo (run0 on Zirah), with the password or a finger. The command is in brackets.")},
        {QRegularExpression("^systemd$"), QRegularExpression("^(Started|Starting) run-[^ ]+\\.service - \\[run0\\]"),
         QT_TRANSLATE_NOOP("Explain", "A command ran as administrator through sudo (run0 on Zirah), after it was allowed.")},
        {QRegularExpression("^sshd$"), QRegularExpression("Failed password|Invalid user", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "Someone tried to log in to this computer over the network with a wrong name or password.")},
        {QRegularExpression("^systemd-logind$"), QRegularExpression("Lid (opened|closed)|suspend|sleep", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "The computer went to sleep or woke up.")},
        {QRegularExpression("^systemd-logind$"), QRegularExpression("New session|Removed session", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "Someone logged in or out.")},
        {QRegularExpression("^systemd-timesyncd$"), QRegularExpression("synchroni", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "The clock was set from a time server on the internet.")},
        {QRegularExpression("^(systemd-networkd|NetworkManager)$"), QRegularExpression("Gained carrier|Lost carrier|link (up|down)|state change", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A network connection came up or went down.")},
        {QRegularExpression("^systemd$"), QRegularExpression("^Started |^Finished |^Reached target", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "Part of Zirah started normally.")},
        {QRegularExpression("^systemd$"), QRegularExpression("^Stopped |^Stopping |^Removed slice", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "Part of Zirah stopped, as it was asked to.")},
        {QRegularExpression("^systemd-coredump$"), QRegularExpression("dumped core|Process .* terminated", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A program crashed and Zirah kept a report of it. See Crash reports.")},
        {QRegularExpression("^(apt|apt-get|unattended-upgrade|dpkg)"), QRegularExpression(""),
         QT_TRANSLATE_NOOP("Explain", "Software was installed, updated or removed.")}};
    return list;
}
}

QString explain(const QString &source, const QString &message, int priority)
{
    for (const Rule &r : rules()) {
        if (!r.source.pattern().isEmpty() && !r.source.match(source).hasMatch()) continue;
        if (!r.message.pattern().isEmpty() && !r.message.match(message).hasMatch()) continue;
        return QCoreApplication::translate("Explain", r.text);
    }
    if (priority <= 3) return tr("Something didn't work in %1. One error on its own is often harmless; many in a row mean something to look into.").arg(source);
    if (priority == 4) return tr("%1 noticed something unusual but carried on.").arg(source);
    return tr("A note from %1 about what it is doing. Nothing to do.").arg(source);
}

QString signalName(int signal)
{
    switch (signal) {
    case 4: return "SIGILL"; case 5: return "SIGTRAP"; case 6: return "SIGABRT"; case 7: return "SIGBUS";
    case 8: return "SIGFPE"; case 9: return "SIGKILL"; case 11: return "SIGSEGV"; case 31: return "SIGSYS";
    default: return QString("signal %1").arg(signal);
    }
}

QString crashSummary(const QString &kind, int signal)
{
    if (kind == QLatin1String("oom")) return QObject::tr("Stopped for using all the memory");
    if (signal == 6) return QObject::tr("Stopped itself after a problem");
    if (signal == 11) return QObject::tr("Used memory it didn't own");
    return QObject::tr("Stopped unexpectedly (%1)").arg(signalName(signal));
}

QString crashedApp(const QString &program, QString *appId)
{
    static QMutex lock;
    const QMutexLocker locked(&lock);
    const QString name = QFileInfo(program).fileName();
    const QString id = name.isEmpty() ? QString() : zirah::appForProgram(program);
    if (appId) *appId = id;
    return id.isEmpty() ? name : zirah::appName(id);
}

QString signalMeaning(int signal)
{
    switch (signal) {
    case 11: return tr("It tried to use memory it didn't own, so Zirah stopped it to keep the rest of the system safe. That's a bug in the program.");
    case 6: return tr("It found a problem it couldn't recover from and stopped itself.");
    case 7: return tr("It tried to read memory that wasn't there any more, often a file that changed while it used it.");
    case 8: return tr("It tried a calculation that can't be done, such as dividing by zero.");
    case 4: return tr("It tried to run an instruction this processor doesn't have. It may be built for another kind of computer.");
    case 5: return tr("It stopped at a debugging point. Programs being developed do this.");
    case 31: return tr("It tried something its sandbox doesn't allow, and was stopped.");
    default: return tr("It stopped unexpectedly.");
    }
}
}
