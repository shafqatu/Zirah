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

// The actions of the system's own parts that people meet in Zirah. The rest
// keep their own message: better a dry one than a wrong one.
QString known(const QString &action, const QString &message)
{
    const auto is = [&action](const char *start) { return action.startsWith(QLatin1String(start)); };

    // USBGuard's messages say the opposite of what's asked ("Prevents applying a policy…")
    if (action == QLatin1String("org.usbguard.Devices1.applyDevicePolicy") || is("org.usbguard.Policy1.")) return tr("To allow or block a USB device.");
    if (is("org.freedesktop.bolt.")) return tr("To allow a Thunderbolt device.");
    if (action == QLatin1String("org.zirah.security.remote-longer")) return tr("To let sessions from other computers last longer.");
    if (action == QLatin1String("org.zirah.security.remote-second"))
        return tr("To make signing in from another computer need less: its second step off, asked of fewer apps, removed or set up anew.");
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
