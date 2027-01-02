#include "askwords.h"

#include <QCoreApplication>
#include <QRegularExpression>

#include <libintl.h>

namespace askwords
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("AdminAgent", s); }

// The message without what the title says already: "Authentication is required to set
// DNS servers." leaves "To set DNS servers." (English only: "" for other languages')
QString bare(const QString &message)
{
    static const QRegularExpression needed(QStringLiteral(
        "^(?:(?:Authentication|An administrator[’']s password|Your password) is (?:required|needed)|Privileges are required) to (\\S.*)$"),
        QRegularExpression::DotMatchesEverythingOption);
    const auto m = needed.match(message);
    if (!m.hasMatch()) return {};
    const QString rest = visibleText(m.captured(1));
    return QStringLiteral("To ") + rest + (rest.endsWith(u'.') ? QString() : QStringLiteral("."));
}

// The parts of a sentence that polkit filled in, when the message is that sentence of the
// system's: in English or as the system's own word list (domain) has it, since polkit asks
// in the person's language. Blanks: "$(unit)" and what may stand there.
using Blanks = QList<std::pair<QString, QString>>;
QStringList filledIn(const char *domain, const char *sentence, const Blanks &blanks, const QString &message)
{
    for (const QString &s : {QString::fromUtf8(sentence), QString::fromUtf8(::dgettext(domain, sentence))}) {
        QString pattern = QRegularExpression::escape(s);
        for (qsizetype i = 0; i < blanks.size(); ++i)
            pattern.replace(QRegularExpression::escape(blanks[i].first), QStringLiteral("(?<b%1>%2)").arg(i).arg(blanks[i].second));
        const auto m = QRegularExpression(u'^' + pattern + QStringLiteral("\\z"), QRegularExpression::DotMatchesEverythingOption).match(message);
        if (!m.hasMatch()) continue;
        QStringList found;
        for (qsizetype i = 0; i < blanks.size(); ++i) found << m.captured(QStringLiteral("b%1").arg(i));
        return found;
    }
    return {};
}

// The service that systemd asks to start, stop, restart or reload: one that's there already
// (a new one with a command of its own is "start transient unit"). "": something else.
QString knownUnit(const QString &message)
{
    for (const char *s : {"Authentication is required to start '$(unit)'.", "Authentication is required to stop '$(unit)'.",
                          "Authentication is required to restart '$(unit)'.", "Authentication is required to reload '$(unit)'."})
        if (const QStringList f = filledIn("systemd", s, {{QStringLiteral("$(unit)"), QStringLiteral("[A-Za-z0-9:_.\\\\@-]+")}}, message); !f.isEmpty())
            return f.first();
    return {};
}

// What pkexec asks to run, as it says it (a long one shortened), and as whom
QStringList saidByPkexec(const QString &message)
{
    const std::pair<QString, QString> command{QStringLiteral("$(cmdline_short)"), QStringLiteral(".+")}, user{QStringLiteral("$(user.display)"), QStringLiteral(".+")};
    if (const QStringList f = filledIn("polkit-1", "Authentication is needed to run `$(cmdline_short)' as the super user", {command}, message); !f.isEmpty())
        return {f.first(), QString()};
    return filledIn("polkit-1", "Authentication is needed to run `$(cmdline_short)' as user $(user.display)", {command, user}, message);
}

// pkexec's way: the first 38 bytes, " ... ", the last 37
constexpr int kHead = 38, kTail = 37;
bool looksShortened(const QByteArray &said) { return said.size() == kHead + 5 + kTail && said.mid(kHead, 5) == " ... "; }

// With the disk it's about, when the message names one ("To mount Samsung SSD 980 (/dev/nvme0n1p2).")
QString withDisk(const QString &text, const QString &message)
{
    const QString own = message.contains(QLatin1String("/dev/")) ? bare(message) : QString();
    return own.isEmpty() ? text : text + u'\n' + own.left(200);
}

// Zirah's own actions, each one that can ask for a password (allow_active or
// another default auth_…), in the card's words. polkit hands the agent the
// .policy's <message>, in English only: Zirah's policies have no xml:lang
// messages, and its words live here, in the shell's own translations, with the
// rest of the card's. The ones that never ask (yes or no by themselves) aren't
// here: no card ever shows them. tests/tst_askwords.cpp checks this list against
// every org.zirah.*.policy in src/, both ways.
struct OwnAction { const char *action, *words; };
constexpr OwnAction kOwn[] = {
    {"org.zirah.ai.add", QT_TRANSLATE_NOOP("AdminAgent", "To add a model Zirah hasn’t checked: everyone on this computer would use it.")},
    {"org.zirah.ai.admin", QT_TRANSLATE_NOOP("AdminAgent", "To remove a model for everyone, or to turn the assistant on at the Strict level.")},
    {"org.zirah.ai.log", QT_TRANSLATE_NOOP("AdminAgent", "To see what everyone handed the assistant.")},
    {"org.zirah.ai.memory", QT_TRANSLATE_NOOP("AdminAgent", "To give the AI more than three quarters of this computer’s memory: the apps would be left little room.")},
    {"org.zirah.diary.less", QT_TRANSLATE_NOOP("AdminAgent", "To clear the diary or write less in it, so that no app can hide what it did.")},
    {"org.zirah.disk.chip", QT_TRANSLATE_NOOP("AdminAgent", "To set up the security chip again.")},
    {"org.zirah.disk.level", QT_TRANSLATE_NOOP("AdminAgent", "To change the security level, and the disk’s PIN with it.")},
    {"org.zirah.disk.password", QT_TRANSLATE_NOOP("AdminAgent", "To change the disk’s start-up password.")},
    {"org.zirah.disk.pin", QT_TRANSLATE_NOOP("AdminAgent", "To change the disk’s start-up PIN.")},
    {"org.zirah.disk.recoverykey", QT_TRANSLATE_NOOP("AdminAgent", "To make a new recovery key for the disk.")},
    {"org.zirah.disk.reset", QT_TRANSLATE_NOOP("AdminAgent", "To erase everything on this computer: every account, file and setting.")},
    {"org.zirah.disks.erase", QT_TRANSLATE_NOOP("AdminAgent", "To erase a disk.")},
    {"org.zirah.disks.grow-files", QT_TRANSLATE_NOOP("AdminAgent", "To grow Your files, which changes the disk.")},
    {"org.zirah.disks.make-place", QT_TRANSLATE_NOOP("AdminAgent", "To make a new place for files, which changes the disk.")},
    {"org.zirah.disks.restart-to-stick", QT_TRANSLATE_NOOP("AdminAgent", "To start from the USB stick next, which changes the computer’s start list.")},
    {"org.zirah.disks.set-up", QT_TRANSLATE_NOOP("AdminAgent", "To set up a disk.")},
    {"org.zirah.disks.shrink-windows", QT_TRANSLATE_NOOP("AdminAgent", "To make Windows smaller.")},
    {"org.zirah.disks.swap-size", QT_TRANSLATE_NOOP("AdminAgent", "To change the size of the swap part.")},
    {"org.zirah.doctor.check-forget", QT_TRANSLATE_NOOP("AdminAgent", "To let Zirah Doctor delete the check of this computer from the install stick.")},
    {"org.zirah.doctor.check-id", QT_TRANSLATE_NOOP("AdminAgent", "To let Zirah Doctor read which computer this is, for the check of this computer.")},
    {"org.zirah.doctor.check-keep", QT_TRANSLATE_NOOP("AdminAgent", "To let Zirah Doctor keep the check of this computer on the install stick.")},
    {"org.zirah.doctor.check-restart", QT_TRANSLATE_NOOP("AdminAgent", "To let Zirah Doctor carry on with the check of this computer after the stick starts again.")},
    {"org.zirah.doctor.fstab", QT_TRANSLATE_NOOP("AdminAgent", "To let Zirah Doctor change how the computer starts.")},
    {"org.zirah.doctor.fstab-again", QT_TRANSLATE_NOOP("AdminAgent", "To let Zirah Doctor change how the computer starts.")},
    {"org.zirah.finger.change", QT_TRANSLATE_NOOP("AdminAgent", "To change your fingerprints. Your password is asked every time.")},
    {"org.zirah.finger.manage", QT_TRANSLATE_NOOP("AdminAgent", "To change fingerprints for everyone.")},
    {"org.zirah.firmware.report", QT_TRANSLATE_NOOP("AdminAgent", "To send a report about the update that didn’t go in to the LVFS, where the maker can see it: the update’s checksum, the firmware’s words, Zirah’s version and a scrambled ID of this computer.")},
    {"org.zirah.firmware.restart-update", QT_TRANSLATE_NOOP("AdminAgent", "To update this computer’s firmware at a restart. Firmware runs before Zirah starts; the update is signed by the computer’s maker and was checked by fwupd against the LVFS’s list.")},
    {"org.zirah.firmware.settings", QT_TRANSLATE_NOOP("AdminAgent", "To change whether this computer looks for firmware updates.")},
    {"org.zirah.firmware.update", QT_TRANSLATE_NOOP("AdminAgent", "To update a part’s firmware. Firmware runs before Zirah starts; the update is signed by the part’s maker and was checked by fwupd against the LVFS’s list.")},
    {"org.zirah.installsystem.check", QT_TRANSLATE_NOOP("AdminAgent", "To read the check of this computer kept on the install stick.")},
    {"org.zirah.installsystem.copy-files", QT_TRANSLATE_NOOP("AdminAgent", "To copy files from another disk.")},
    {"org.zirah.installsystem.files-room", QT_TRANSLATE_NOOP("AdminAgent", "To see how small Your files on another disk may become.")},
    {"org.zirah.installsystem.install", QT_TRANSLATE_NOOP("AdminAgent", "To install Zirah, which changes a disk.")},
    {"org.zirah.installsystem.list-disks", QT_TRANSLATE_NOOP("AdminAgent", "To look at this computer’s disks for installing Zirah.")},
    {"org.zirah.installsystem.repair", QT_TRANSLATE_NOOP("AdminAgent", "To write Zirah’s system again.")},
    {"org.zirah.installsystem.shrink-files", QT_TRANSLATE_NOOP("AdminAgent", "To make Your files smaller.")},
    {"org.zirah.jobs.system", QT_TRANSLATE_NOOP("AdminAgent", "To let Zirah Jobs change a system job. System jobs run as the system, for everyone on this computer.")},
    {"org.zirah.lockers.devboards-admin", QT_TRANSLATE_NOOP("AdminAgent", "To turn on hardware access for Linux boxes: at the Strict level, an administrator does that.")},
    {"org.zirah.lockers.usb-input", QT_TRANSLATE_NOOP("AdminAgent", "To give this device to the virtual machine. Inside it, the device could type or sign in as you.")},
    {"org.zirah.printbox.install", QT_TRANSLATE_NOOP("AdminAgent", "To put a maker’s driver in the printer box.")},
    {"org.zirah.printbox.manage", QT_TRANSLATE_NOOP("AdminAgent", "To change the printer box.")},
    {"org.zirah.security.level", QT_TRANSLATE_NOOP("AdminAgent", "To change how strictly this computer is protected.")},
    {"org.zirah.security.remote", QT_TRANSLATE_NOOP("AdminAgent", "To let other computers reach this one.")},
    {"org.zirah.security.remote-longer", QT_TRANSLATE_NOOP("AdminAgent", "To let sessions from other computers last longer.")},
    {"org.zirah.security.remote-pair", QT_TRANSLATE_NOOP("AdminAgent", "To let an app on another computer pair with this one.")},
    {"org.zirah.security.remote-rules", QT_TRANSLATE_NOOP("AdminAgent", "To change what may go across in sessions from other computers.")},
    {"org.zirah.security.remote-second", QT_TRANSLATE_NOOP("AdminAgent", "To make signing in from another computer need less: its second step off, asked of fewer apps, removed or set up anew.")},
    {"org.zirah.security.remote-shorter", QT_TRANSLATE_NOOP("AdminAgent", "To shorten Zirah Remote’s times: it ends sessions kept for other people.")},
    {"org.zirah.security.travel", QT_TRANSLATE_NOOP("AdminAgent", "To make this computer less strict while you travel.")},
    {"org.zirah.security.vpn-admin", QT_TRANSLATE_NOOP("AdminAgent", "To add or remove a VPN: at the Strict level, an administrator does that.")},
    {"org.zirah.settings.keyboard", QT_TRANSLATE_NOOP("AdminAgent", "To set the keyboard at start-up and on the login screen.")},
    {"org.zirah.settings.recovery", QT_TRANSLATE_NOOP("AdminAgent", "To start in recovery mode.")},
    {"org.zirah.settings.report", QT_TRANSLATE_NOOP("AdminAgent", "To save a report of updates and start-up problems, which reads the system’s log.")},
    {"org.zirah.software.box", QT_TRANSLATE_NOOP("AdminAgent", "To install an app that Zirah can’t check.")},
    {"org.zirah.software.remove", QT_TRANSLATE_NOOP("AdminAgent", "To uninstall an app.")},
    {"org.zirah.software.windows", QT_TRANSLATE_NOOP("AdminAgent", "To add a Windows app.")},
    {"org.zirah.store.admin", QT_TRANSLATE_NOOP("AdminAgent", "To install a community app, remove an app for everyone, or change where apps come from.")},
    {"org.zirah.updates.addons", QT_TRANSLATE_NOOP("AdminAgent", "To add or remove a system add-on (a driver). The add-on is signed by Zirah and made for this version of the system.")},
    {"org.zirah.updates.channel", QT_TRANSLATE_NOOP("AdminAgent", "To change where this computer’s updates come from.")},
    {"org.zirah.updates.goback", QT_TRANSLATE_NOOP("AdminAgent", "To go back to the previous version.")},
    {"org.zirah.users.add", QT_TRANSLATE_NOOP("AdminAgent", "To add a person to this computer.")},
    {"org.zirah.users.admin", QT_TRANSLATE_NOOP("AdminAgent", "To change who is an administrator.")},
    {"org.zirah.users.autologin", QT_TRANSLATE_NOOP("AdminAgent", "To let this computer log in without a password.")},
    {"org.zirah.users.remove", QT_TRANSLATE_NOOP("AdminAgent", "To remove an account.")},
    {"org.zirah.versions.delete", QT_TRANSLATE_NOOP("AdminAgent", "To delete all older versions of your files.")},
    {"org.zirah.versions.less", QT_TRANSLATE_NOOP("AdminAgent", "To keep fewer older versions of your files, so that no app can do it behind your back.")},
    {"org.zirah.viruses.put-back", QT_TRANSLATE_NOOP("AdminAgent", "To put back a file that is on the list of known viruses.")},
};

// The actions of the system's own parts that people meet in Zirah. The rest
// keep their own message: better a dry one than a wrong one.
QString known(const QString &action, const QString &message)
{
    const auto is = [&action](const char *start) { return action.startsWith(QLatin1String(start)); };

    // USBGuard's messages say the opposite of what's asked ("Prevents applying a policy…")
    if (action == QLatin1String("org.usbguard.Devices1.applyDevicePolicy") || is("org.usbguard.Policy1.")) return tr("To allow or block a USB device.");
    if (is("org.freedesktop.bolt.")) return tr("To allow a Thunderbolt device.");
    if (const QString o = own(action); !o.isEmpty()) return o;
    if (is("org.freedesktop.timedate1.")) return tr("To change this computer’s clock or time zone.");
    if (is("org.freedesktop.hostname1.set-")) return tr("To change this computer’s name.");
    if (is("org.freedesktop.locale1.")) return tr("To change the language or keyboard for everyone on this computer.");

    if (action == QLatin1String("org.freedesktop.systemd1.manage-units")) {
        // (Anything else runsAnything(): the card says so instead of this)
        if (QString name = knownUnit(message); !name.isEmpty()) {
            if (name.endsWith(QLatin1String(".service"))) name.chop(8);
            return tr("To start or stop “%1”, a part of the system.").arg(name.left(120));
        }
        return tr("To change which parts of the system run.");
    }
    if (action == QLatin1String("org.freedesktop.systemd1.manage-unit-files")) return tr("To change which parts of the system run.");

    // (…-other-user, …-others, …-other-seat: a disk someone else opened or plugged in)
    if (is("org.freedesktop.udisks2.filesystem-mount") || is("org.freedesktop.udisks2.filesystem-unmount")
        || is("org.freedesktop.udisks2.encrypted-unlock") || is("org.freedesktop.udisks2.encrypted-lock")
        || is("org.freedesktop.udisks2.eject-media") || is("org.freedesktop.udisks2.power-off-drive"))
        return withDisk(tr("To open or close a disk that isn’t yours alone."), message);
    if (is("org.freedesktop.udisks2.modify-device") || is("org.freedesktop.udisks2.open-device")
        || is("org.freedesktop.udisks2.encrypted-change-passphrase"))
        return withDisk(tr("To change or erase a disk."), message);

    if (is("org.freedesktop.login1.") && action.endsWith(QLatin1String("-ignore-inhibit"))) return tr("To shut down or sleep although an app asks to wait.");
    if (is("org.freedesktop.login1.") && action.endsWith(QLatin1String("-multiple-sessions"))) return tr("To shut down while other people are signed in.");
    // (Not its sources and its limits for children: those keep their own message)
    if (is("org.freedesktop.Flatpak.app-") || is("org.freedesktop.Flatpak.runtime-") || is("org.freedesktop.Flatpak.install-")) return tr("To add, remove or update apps for everyone on this computer.");
    if (is("org.freedesktop.fwupd.update-") || is("org.freedesktop.fwupd.downgrade-")) return tr("To change the firmware of a part of this computer.");
    return {};
}
}   // namespace

QString own(const QString &action)
{
    if (!action.startsWith(QLatin1String("org.zirah."))) return {};
    for (const OwnAction &o : kOwn)
        if (action == QLatin1String(o.action)) return tr(o.words);
    return {};
}

QString visibleText(const QString &s, bool *odd)
{
    QString shown;
    for (const QChar c : s) {
        const QChar::Category cat = c.category();
        if (cat == QChar::Other_Control || cat == QChar::Other_Format || cat == QChar::Separator_Line
            || cat == QChar::Separator_Paragraph || (c.isSpace() && c != u' ')) {
            shown += c == u'\n' ? QStringLiteral("\\n") : c == u'\t' ? QStringLiteral("\\t")
                                                         : QStringLiteral("\\u{%1}").arg(c.unicode(), 4, 16, QLatin1Char('0'));
            if (odd) *odd = true;
        } else {
            shown += c;
        }
    }
    return shown;
}

QString what(const QString &action, const QString &message)
{
    const QString text = message.trimmed();
    if (const QString k = known(action, text); !k.isEmpty()) return k;
    if (const QString b = bare(text); !b.isEmpty()) return b;
    return text.isEmpty() ? tr("To change something for everyone on this computer.") : text;
}

bool runsAnything(const QString &action, const QString &message)
{
    // (A yes to changing service files is one to starting them too: systemd's policy says "imply")
    if (action == QLatin1String("org.freedesktop.systemd1.manage-unit-files")) return true;
    return action == QLatin1String("org.freedesktop.systemd1.manage-units") && knownUnit(message.trimmed()).isEmpty();
}

Command commandOf(const QString &action, const QString &message)
{
    if (action != QLatin1String("org.freedesktop.policykit.exec")) return {};
    const QStringList said = saidByPkexec(message.trimmed());
    if (said.size() != 2) return {};
    // ("Alex Morgan (alex)": the name is enough, as for sudo)
    static const QRegularExpression login(QStringLiteral(" \\([^()]+\\)$"));
    return {true, visibleText(said[0]).left(4000), visibleText(QString(said[1]).remove(login)).left(200), looksShortened(said[0].toUtf8())};
}

QString wholeCommand(const QString &message, const QList<QByteArray> &started)
{
    const QStringList f = saidByPkexec(message.trimmed());
    const QByteArray said = f.value(0).toUtf8();
    if (!looksShortened(said)) return {};
    // Its own options come first; the program follows, which it may have looked up itself
    for (qsizetype i = 1; i < started.size(); ++i) {
        QByteArray program = started[i];
        if (!program.startsWith('/')) {
            const qsizetype at = said.left(kHead).indexOf('/' + program + ' ');
            if (program.isEmpty() || at < 0) continue;
            program = said.left(at + 1 + program.size());
        }
        const QByteArray whole = QByteArrayList(QByteArrayList{program} + started.mid(i + 1)).join(' ');
        if (whole == said || (whole.size() > said.size() && whole.left(kHead) == said.left(kHead) && whole.right(kTail) == said.right(kTail)))
            return visibleText(QString::fromUtf8(whole));
    }
    return {};
}

}   // namespace askwords
