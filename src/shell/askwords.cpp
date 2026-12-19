#include "askwords.h"

#include <QCoreApplication>
#include <QRegularExpression>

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

// With the disk it's about, when the message names one ("To mount Samsung SSD 980 (/dev/nvme0n1p2).")
QString withDisk(const QString &text, const QString &message)
{
    const QString own = message.contains(QLatin1String("/dev/")) ? bare(message) : QString();
    return own.isEmpty() ? text : text + u'\n' + own.left(200);
}

// The actions of the system's own parts that people meet in Ferrix. The rest
// keep their own message: better a dry one than a wrong one.
QString known(const QString &action, const QString &message)
{
    const auto is = [&action](const char *start) { return action.startsWith(QLatin1String(start)); };

    // USBGuard's messages say the opposite of what's asked ("Prevents applying a policy…")
    if (action == QLatin1String("org.usbguard.Devices1.applyDevicePolicy") || is("org.usbguard.Policy1.")) return tr("To allow or block a USB device.");
    if (is("org.freedesktop.bolt.")) return tr("To allow a Thunderbolt device.");
    if (is("org.freedesktop.timedate1.")) return tr("To change this computer’s clock or time zone.");
    if (is("org.freedesktop.hostname1.set-")) return tr("To change this computer’s name.");
    if (is("org.freedesktop.locale1.")) return tr("To change the language or keyboard for everyone on this computer.");

    if (action == QLatin1String("org.freedesktop.systemd1.manage-units")) {
        static const QRegularExpression unit(QStringLiteral("to (?:start|stop|restart|reload) '([^']+)'\\.?$"));
        if (const auto m = unit.match(message); m.hasMatch()) {
            QString name = visibleText(m.captured(1));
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
    if (is("org.freedesktop.Flatpak.")) return tr("To add, remove or update apps for everyone on this computer.");
    if (is("org.freedesktop.fwupd.update-") || is("org.freedesktop.fwupd.downgrade-")) return tr("To change the firmware of a part of this computer.");
    return {};
}
}   // namespace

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

Command commandOf(const QString &action, const QString &message)
{
    if (action != QLatin1String("org.freedesktop.policykit.exec")) return {};
    static const QRegularExpression asks(QStringLiteral("^Authentication is needed to run `(.+)' as (?:the super user|user (.+))$"),
                                         QRegularExpression::DotMatchesEverythingOption);
    const auto m = asks.match(message.trimmed());
    if (!m.hasMatch()) return {};
    // ("Alex Morgan (alex)": the name is enough, as for sudo)
    static const QRegularExpression login(QStringLiteral(" \\([^()]+\\)$"));
    return {true, visibleText(m.captured(1)).left(4000), visibleText(m.captured(2).remove(login)).left(200)};
}

}   // namespace askwords
