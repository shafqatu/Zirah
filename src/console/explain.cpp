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

// startUp: 1 only for a line from the first seconds of the start (the initrd),
// -1 only for one from the running system, 0 either. level: only for a line of
// that priority (4: a warning), 0 any
struct Rule { QRegularExpression source, message; const char *text; int startUp = 0; int level = 0; };
const QList<Rule> &rules()
{
    static const QList<Rule> list{
        {QRegularExpression(), QRegularExpression("Out of memory: Killed process|oom-kill|invoked oom-killer", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A program used up all free memory, so Linux stopped it to keep the computer running. Closing other apps, or giving the program less work, helps.")},
        {QRegularExpression(), QRegularExpression("segfault at|general protection", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A program tried to use memory it didn't own and was stopped. That's a bug in the program; Crash reports has the details.")},
        {QRegularExpression(), QRegularExpression("apparmor=\"DENIED\"", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "AppArmor stopped an app from doing something its profile doesn't allow. Usually harmless; if an app stops working because of it, its profile needs a change.")},
        // Seen on PCs at every start or all day, and harmless (the Acer's Console, 27 Dec 2026).
        // agetty on a serial port the computer doesn't have: 0.9.10 and older on PCs, every 10 s
        {QRegularExpression("^agetty$"), QRegularExpression("failed to get terminal attributes", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A text login on a serial port (an old-style cable port) couldn't use it: this computer has no such port, or it doesn't answer. Nothing else is affected.")},
        // i915 missed its slot for changing the picture (a vblank passed meanwhile): one late frame
        {QRegularExpression("^kernel$"), QRegularExpression("Atomic update failure on pipe"),
         QT_TRANSLATE_NOOP("Explain", "The Intel graphics driver was a moment late changing the picture, so one frame came a little late. Harmless: at most a tiny stutter.")},
        {QRegularExpression("^kernel$"), QRegularExpression("Failed to probe lspcon", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "The Intel graphics driver looked for a converter chip behind an HDMI port and found none. On computers with two graphics chips that port is often wired to the other one. Harmless if your screens work.")},
        // BlueZ's LE Audio plugin without the kernel's ISO socket (left out since 0.9.11)
        {QRegularExpression("^bluetoothd$"), QRegularExpression("BAP requires ISO Socket|^bap: "),
         QT_TRANSLATE_NOOP("Explain", "Bluetooth LE Audio, a newer way for earbuds to play sound, isn't switched on in Zirah, so that part of Bluetooth didn't start. Earbuds and headphones play over classic Bluetooth. Nothing is wrong.")},
        // A change still on its way when the chip went down (-112: EHOSTDOWN)
        {QRegularExpression("^kernel$"), QRegularExpression("Bluetooth: hci[0-9]+: Opcode 0x[0-9a-fA-F]+ failed: -112"),
         QT_TRANSLATE_NOOP("Explain", "Bluetooth couldn't finish a small change, usually because it was being switched off or the computer was going to sleep just then. Harmless.")},
        {QRegularExpression("^bluetoothd$"), QRegularExpression("Failed to (add|remove) UUID"),
         QT_TRANSLATE_NOOP("Explain", "Bluetooth couldn't finish a small change, usually because it was being switched off or the computer was going to sleep just then. Harmless.")},
        // systemd-sysext merging the signed add-ons: the kernel's keyring has no Zirah key (no
        // Secure Boot, or no MOK), so systemd checks the signature itself and merges
        {QRegularExpression("^kernel$"), QRegularExpression("verity: Root hash verification failed \\(-ENOKEY\\)|device-mapper: ioctl: error adding target to table"),
         QT_TRANSLATE_NOOP("Explain", "Zirah checks the seal on its add-ons (such as the NVIDIA driver) as it starts. Linux tries first with the keys in this computer's firmware; Zirah's key isn't among them (often because Secure Boot is off), so Zirah checks the seal itself and then uses the add-on. Nothing is wrong.")},
        {QRegularExpression(), QRegularExpression("reload ioctl on \\S+-verity .*Required key not available"),
         QT_TRANSLATE_NOOP("Explain", "Zirah checks the seal on its add-ons (such as the NVIDIA driver) as it starts. Linux tries first with the keys in this computer's firmware; Zirah's key isn't among them (often because Secure Boot is off), so Zirah checks the seal itself and then uses the add-on. Nothing is wrong.")},
        // libkmod: a driver the module index names, but whose file isn't there. In the initrd
        // that's all the drivers it doesn't carry (0.9.10 and older); later it's a real fault
        {QRegularExpression("^\\(udev-worker\\)$|^systemd-udevd$"), QRegularExpression("path=\\S+\\.ko\\S* error=No such file or directory"),
         QT_TRANSLATE_NOOP("Explain", "In the first seconds of starting, Zirah has only the drivers it needs to reach the disk, but its list names them all, so it looked for these and missed them. They load from the disk a moment later. Nothing is wrong."), 1},
        {QRegularExpression("^\\(udev-worker\\)$|^systemd-udevd$"), QRegularExpression("path=\\S+\\.ko\\S* error=No such file or directory"),
         QT_TRANSLATE_NOOP("Explain", "Linux's list of drivers names a file that isn't on the disk, so this driver didn't load. If a device doesn't work, this is why: please send a problem report."), -1},
        {QRegularExpression("^kernel$"), QRegularExpression("SGX disabled or unsupported by BIOS", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "This processor's SGX feature (walled-off memory for special programs) is switched off in the computer's firmware. Zirah doesn't use it. Nothing is wrong.")},
        // More of the Acer's (0.9.11, 29 Dec 2026). PCIe's corrected errors: three lines each,
        // all warnings (an uncorrectable one is an error, and keeps the general words)
        {QRegularExpression("^kernel$"), QRegularExpression("PCIe Bus Error: severity=Correct|\\] (RxErr|BadTLP|BadDLLP|Rollover|Timeout|NonFatalErr|CorrIntErr|HeaderOF)\\b|device \\[[0-9a-f]{4}:[0-9a-f]{4}\\] error status/mask="),
         QT_TRANSLATE_NOOP("Explain", "A connection between two parts inside the computer had a small hiccup, which they corrected themselves by sending the data again. Harmless unless something stops working."), 0, 4},
        // acer-wmi: an event number this kernel doesn't know (about once a minute on the Acer)
        {QRegularExpression("^kernel$"), QRegularExpression("acer_wmi: Unknown function number"),
         QT_TRANSLATE_NOOP("Explain", "This laptop's firmware sent Linux a kind of note this version of Linux doesn't know yet (Acer's gaming laptops send them often). Linux leaves it be. Harmless.")},
        // The NVIDIA card's own USB-C controller (01:00.2 on the Acer), set up again as the card wakes
        {QRegularExpression("^kernel$"), QRegularExpression("xHC error in resume.*Reinit"),
         QT_TRANSLATE_NOOP("Explain", "A USB controller lost its settings while it slept and was set up again. On laptops with an NVIDIA card it's often the card's own USB-C controller, waking up with the card. Harmless.")},
        // zirah-versiond's gate (src/versions/service/gate.h): FAN_OPEN_PERM
        {QRegularExpression("^kernel$"), QRegularExpression("^zirah-versiond \\([0-9]+\\): Using fanotify permission checks"),
         QT_TRANSLATE_NOOP("Explain", "Zirah's file versions hold a file for a moment when an app opens it to change it, to copy the earlier version first. Linux notes such holds as \"tainted\", as a stuck hold could make apps wait; Zirah lets every file go within 3 seconds. Nothing is wrong.")},
        {QRegularExpression("^kernel$"), QRegularExpression("taints kernel|Disabling lock debugging due to kernel taint|NVRM: loading NVIDIA"),
         QT_TRANSLATE_NOOP("Explain", "Linux marks itself \"tainted\" when a driver that isn't part of Linux loads, such as NVIDIA's: it's a note for Linux's developers when they look into problems. The driver works as it should. Nothing is wrong.")},
        // MDS, MMIO Stale Data, VMSCAPE … with Hyper-Threading on
        {QRegularExpression("^kernel$"), QRegularExpression("CPU bug present and SMT on|SMT on, STIBP is required"),
         QT_TRANSLATE_NOOP("Explain", "This processor has known design flaws that could let one program read another's data while both run on the same core (Hyper-Threading). Linux guards against most of it; what's left matters mostly on computers that run other people's virtual machines. Switching Hyper-Threading off in the firmware closes it, but makes the computer slower.")},
        // Intel RST ("RAID") hides NVMe drives behind the SATA controller
        {QRegularExpression("^kernel$"), QRegularExpression("remapped NVMe devices|Switch your BIOS from RAID to AHCI"),
         QT_TRANSLATE_NOOP("Explain", "This computer's firmware has its disks set to RAID (Intel RST), which hides an NVMe drive from Linux, so Zirah can't use that drive. Setting the firmware's disk mode to AHCI shows it. Careful: if Windows is on this computer, prepare Windows for the change first, or it won't start.")},
        {QRegularExpression("^kernel$"), QRegularExpression("^ata[0-9.]+: (supports DRM functions|Model .* applying quirks)"),
         QT_TRANSLATE_NOOP("Explain", "Linux noted something about this disk: that it has a copy-protection feature Linux doesn't use, or that Linux talks to this model a little differently, as it knows to. Nothing is wrong.")},
        {QRegularExpression("^kernel$"), QRegularExpression("^ENERGY_PERF_BIAS: |CONFIG_IMA_DISABLE_HTABLE is disabled|PS/2 appears to have AUX port disabled|LE Coded PHY feature bit is set"),
         QT_TRANSLATE_NOOP("Explain", "A note Linux makes as it starts, about this computer's parts or its own settings. Nothing to do.")},
        // Audit records without an audit daemon go to the kernel's log, rate-limited
        {QRegularExpression("^kernel$"), QRegularExpression("kauditd_printk_skb: [0-9]+ callbacks suppressed"),
         QT_TRANSLATE_NOOP("Explain", "Linux's security log (AppArmor's notes, among others) had more lines at once than it writes here, so it left some out. At start-up these are mostly apps' rules being loaded. Nothing to do.")},
        // DNSOverTLS=opportunistic (Security's Standard level) and a router without DNS over TLS
        {QRegularExpression("^systemd-resolved$"), QRegularExpression("Using degraded feature set .* instead of TLS"),
         QT_TRANSLATE_NOOP("Explain", "This network's name server (usually the router) doesn't take encrypted lookups, so names are looked up unencrypted with it, as Security Center's Standard level allows. Its Strict level looks them up encrypted, or not at all.")},
        // PipeWire's Bluetooth part tells headsets the computer's battery (HFP), from UPower
        {QRegularExpression("^wireplumber$"), QRegularExpression("Failed to get percentage from UPower"),
         QT_TRANSLATE_NOOP("Explain", "The sound service looked for the battery level, to pass it on to Bluetooth headsets as a phone does. Zirah reads the battery its own way and has no UPower, so headsets don't see it. Harmless.")},
        {QRegularExpression("^wireplumber$"), QRegularExpression("GattManager1\\.RegisterApplication\\(\\) failed: .*AlreadyExists"),
         QT_TRANSLATE_NOOP("Explain", "The sound service's Bluetooth MIDI part (for music keyboards) was already set up with Bluetooth, so setting it up a second time was refused. Harmless.")},
        // monitor-utils.lua: a UVC camera libcamera also offers, already there through V4L2
        {QRegularExpression("^wireplumber$"), QRegularExpression("skipping device libcamera:"),
         QT_TRANSLATE_NOOP("Explain", "The sound and video service left out a camera it already reaches another way. Harmless.")},
        // (before the general "Failed to start": run0 says that too when it wasn't allowed)
        {QRegularExpression("^run0$"), QRegularExpression("Access denied|authentication required", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A sudo command (run0 on Zirah) didn't run: its question was cancelled, or not answered with the right password or finger.")},
        {QRegularExpression(), QRegularExpression("Failed to start|failed with result|Main process exited, code=exited, status=[1-9]", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "A service didn't start or stopped with an error. Task Manager › Services shows which ones are failing now.")},
        {QRegularExpression("^kernel$"), QRegularExpression("I/O error|critical medium error|Buffer I/O error", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "The disk couldn't read or write somewhere. Once is chance; if it repeats, back up your files soon, as the disk may be failing.")},
        {QRegularExpression("^kernel$"), QRegularExpression("EXT4-fs error|BTRFS error|XFS .*corrupt", QRegularExpression::CaseInsensitiveOption),
         QT_TRANSLATE_NOOP("Explain", "The file system found damage. Zirah will check it at the next start; back up anything important.")},
        {QRegularExpression("^kernel$"), QRegularExpression("ACPI.*(BIOS|firmware) bug|ACPI Error|ACPI BIOS Error|\\[Firmware Bug\\]|port power management may be unreliable", QRegularExpression::CaseInsensitiveOption),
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

QString explain(const QString &source, const QString &message, int priority, bool startUp)
{
    for (const Rule &r : rules()) {
        if (r.startUp && (r.startUp > 0) != startUp) continue;
        if (r.level && priority != r.level) continue;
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
