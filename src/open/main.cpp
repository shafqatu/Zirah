// zirah-open: the one way Zirah's confined apps (Zirah Reader, Mail) start
// other apps.
//
//   zirah-open url URL             a web or email link, in its default app
//   zirah-open url-from-new-sender URL   the same, from a mail whose sender the person never wrote to:
//                                   asked about first when Security Center says so (Just this once, or normally)
//   zirah-open file PATH           a document, in its default app; one with macros or from a new
//                                   sender is asked about first (src/common/once.h)
//   zirah-open folder PATH [ITEM]  Files at a folder (with ITEM in it selected)
//   zirah-open versions PATH       Files at a document's older versions (src/versions)
//   zirah-open edit PATH           a text file, in Notes
//   zirah-open share PATH          a file, to Nearby Share (which asks who to send it to)
//   zirah-open with APP PATH       a document, in an app the person picked ("Open with"): an
//                                   installed app that says it opens that kind of file
//   zirah-open printers            Control Panel › Printers & Scanners (the print sheet's "Add a
//                                   printer…"); nothing of the caller's is passed on
//   zirah-open language            Control Panel › Language & Region at its Typing card, where the
//                                   fonts for Chinese, Japanese and Korean are got (Zirah Reader:
//                                   a book needs them); fixed, nothing of the caller's is passed on
//   zirah-open spelling            Control Panel › Language & Region at its Spelling card (any app's
//                                   "Spelling languages › Language & Region…"); fixed, like language
//   zirah-open add-spelling [LANG] Control Panel's Add a language, showing the languages Zirah can
//                                   check (an app's "Check Russian spelling too…", 0.9.7), with LANG
//                                   picked: only one of the spelling-only ones (ru uk el he eu gl sw)
//   zirah-open wallpaper PATH      a picture, as the desktop's wallpaper (Zirah Pictures' "Set as
//                                   wallpaper"), handed to the shell
//   zirah-open wifi CODE           a Wi-Fi code (WIFI:S:…;;) Zirah Camera read, handed to the shell,
//                                   whose card asks whether to join (the password is never shown)
//   zirah-open contact VCARD       a contact card from a code: Contacts opens with it to check
//   zirah-open event ICS           an event from a code: Zirah Calendar opens with it to check
//   zirah-open help ABOUT          Zirah Help, at the pages about an app ("app:org.zirah.Mail"), a page
//                                   of Control Panel ("page:printers") or one of its own ("find:rename"); "" its first page
//   zirah-open privacy             Control Panel › Privacy › Camera (Zirah Camera's "Open Privacy…")
//   zirah-open problems APP PID    a problem report about a Zirah app (Help › Report a Problem…,
//                                   src/ui/CommandList.qml): zirah-problems --app APP --pid PID
//   zirah-open scan                Zirah Scan (Zirah Reader's "Scan…" with nothing open); nothing of
//                                   the caller's is passed on
//   zirah-open scan-into TOKEN PAGES PAGE SIGNED TITLE
//                                   Zirah Reader's Scan with a PDF open: Zirah Scan, told that a PDF
//                                   waits for the pages (Reader's number for it, its page count, the page
//                                   shown, signed 0 or 1, its title to show). Only Zirah Reader asks
//   zirah-open scanned FILE TOKEN WHERE PAGE
//                                   Zirah Scan handing the pages back: Zirah Reader puts FILE (a PDF in
//                                   $XDG_RUNTIME_DIR/zirah-scan-out) into the PDF waiting as TOKEN, after,
//                                   before or instead of page PAGE. Only Zirah Scan asks
//   zirah-open voice-typing        voice typing into the caller's text box (right-click › Start voice
//                                   typing, src/ui/SpellCheck.qml): the shell's, as Ctrl twice; it
//                                   listens only for the text box in front, and never in a password box
//   zirah-open read-aloud          read the selected text aloud (right-click › Read aloud in an app
//                                   walled off from D-Bus): the shell's, as Super+R; it reads the
//                                   selection itself, nothing of the caller's is passed on
//   zirah-open --dry-run …         check, and print the app and its command instead of starting it
//   zirah-open --serve             (systemd --user, zirah-open@.service) one request from a sealed app
//
// The apps read files and mail from anyone, so whatever they ask is checked
// as if a stranger asked (opencheck.h): links are http, https or mailto;
// files and folders are in the home folder's visible folders, on the
// person's drives (/media/<user>) or among the attachments Mail opened
// ($XDG_RUNTIME_DIR/zirah-mail), decided on the real path; programs,
// scripts, desktop entries and packages are never handed on. The app then
// starts as a user service in app.slice (launch.h), with the service
// manager's environment: nothing the caller set (its environment, its
// folder) reaches it, except an activation token (XDG_ACTIVATION_TOKEN, the
// person's click in the caller, src/common/activation.h), so the app comes
// forward; the token is checked to be one, and only works once.
//
// Installed as /usr/libexec/zirah-open, with its own AppArmor profile
// (zirah.open): it may read what it needs to decide and ask systemd --user
// to start the app, nothing else.
//
// The sealed apps (src/seal) have no session bus inside their walls: there
// zirah-open passes the request to the one systemd --user starts on its
// socket (relay.h), which checks who asks and then the request, as here.
//
// Exit status: 0 started (or would be, with --dry-run), 1 refused, 2 wrong
// use, 3 no app for it, or it couldn't be started. The reason is one line on
// stderr, in words for the person: the caller shows it as it is.
#include "askopener.h"
#include "launch.h"
#include "relay.h"
#include "launchtoken.h"
#include "once.h"
#include "opencheck.h"
#include "opener.h"
#include "packagekind.h"

#include <QCoreApplication>
#include <QFile>
#include <QDir>
#include <QDateTime>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pwd.h>
#include <unistd.h>

namespace
{
enum Exit { Started = 0, Refused = 1, WrongUse = 2, NotStarted = 3 };

QString tr(const char *s) { return QCoreApplication::translate("zirah::Open", s); }

using zirahopen::Outcome;

Outcome say(int code, const QString &line) { return {code, line.simplified(), {}}; }

// Nothing of the caller's environment is used: a taken-over app chooses it
// (XDG_DATA_DIRS could bring its own desktop entries, PATH its own programs).
// What's needed is rebuilt from the user's number and the password database,
// before Qt reads any of it.
QString g_activationToken;   // the caller's, taken before the environment is cleaned
bool g_sealed = false;       // run inside a sealed app's walls (ZIRAH_SEALED)

void cleanEnvironment()
{
    if (const char *token = std::getenv("XDG_ACTIVATION_TOKEN"); token && std::strlen(token) < 257)
        g_activationToken = QString::fromLatin1(token);
    g_sealed = std::getenv("ZIRAH_SEALED") != nullptr;
    const uid_t uid = ::getuid();
    const passwd *pw = ::getpwuid(uid);
    const QByteArray home = pw && pw->pw_dir && pw->pw_dir[0] == '/' ? QByteArray(pw->pw_dir) : QByteArray("/nonexistent");
    const QByteArray user = pw && pw->pw_name ? QByteArray(pw->pw_name) : QByteArray();
    // The language for messages, if it's a plain locale name
    QByteArray lang = qgetenv("LANG");
    for (const char c : lang)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == '-' || c == '@')) { lang.clear(); break; }
    ::clearenv();
    ::setenv("HOME", home.constData(), 1);
    if (!user.isEmpty()) {
        ::setenv("USER", user.constData(), 1);
        ::setenv("LOGNAME", user.constData(), 1);
    }
    ::setenv("PATH", "/usr/local/bin:/usr/bin:/bin", 1);
    ::setenv("XDG_RUNTIME_DIR", QByteArray("/run/user/" + QByteArray::number(uid)).constData(), 1);
    if (!lang.isEmpty() && lang.size() < 64) ::setenv("LANG", lang.constData(), 1);
    // XDG_CONFIG_HOME, XDG_DATA_HOME, XDG_DATA_DIRS and XDG_CONFIG_DIRS stay
    // unset: Qt then uses the standard places under HOME, /usr/local/share,
    // /usr/share and /etc/xdg
}

Outcome usage()
{
    return say(WrongUse, QStringLiteral("usage: zirah-open [--dry-run] url URL | url-from-new-sender URL | file PATH | folder PATH [ITEM] | versions PATH | edit PATH | share PATH | with APP PATH | printers | language | spelling | add-spelling [LANG] | wallpaper PATH | wifi CODE | contact VCARD | event ICS | privacy | search | help ABOUT | problems APP PID | voice-typing | read-aloud | scan | scan-into TOKEN PAGES PAGE SIGNED TITLE | scanned FILE TOKEN WHERE PAGE"));
}

QString programPath(const QString &program)
{
    if (program.startsWith(u'/')) return QFileInfo(program).isExecutable() ? program : QString();
    return QStandardPaths::findExecutable(program);
}

// A card or event from a code (text from anyone), written for the app that
// shows it to check: a fresh file in the runtime folder, only the person's,
// removed after an hour
QString handoffFile(const QString &text, const QString &suffix)
{
    const QString dir = QStringLiteral("/run/user/%1/zirah-open-handoff").arg(::getuid());
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    for (const QFileInfo &old : QDir(dir).entryInfoList(QDir::Files))
        if (old.lastModified().secsTo(QDateTime::currentDateTime()) > 3600) QFile::remove(old.filePath());
    const QString path = dir + QStringLiteral("/code-%1%2").arg(QDateTime::currentMSecsSinceEpoch()).arg(suffix);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return {};
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    f.write(text.toUtf8());
    return path;
}

// One request: check it, and start the app (or say why not). @p caller: the
// sealed app that asked through the relay, by its program's name
// ("zirah-reader"); "" when zirah-open was run directly, outside any walls
Outcome handle(QStringList args, const QString &activationToken, const QString &caller = QString())
{
    bool dryRun = false;
    if (args.value(0) == QLatin1String("--dry-run")) {
        dryRun = true;
        args.removeFirst();
    }
    const QString what = args.value(0);
    const zirahopen::Places places = zirahopen::Places::forUser();
    if (places.home.isEmpty()) return say(NotStarted, tr("Zirah's opener can't tell where your home folder is."));

    QString appId, target, label, older;
    bool askFirst = false;   // "Just this once, or normally?" comes before the app
    bool noFile = false;     // no file for the app: only `passed` goes on
    QStringList passed;      // what follows the app's own command
    if ((what == QLatin1String("url") || what == QLatin1String("url-from-new-sender")) && args.size() == 2) {
        const zirahopen::Verdict v = zirahopen::checkUrl(args.at(1));
        if (!v.ok()) return say(Refused, v.error);
        target = v.target;
        const QString scheme = QUrl(target).scheme().toLower();
        askFirst = what != QLatin1String("url") && scheme != QLatin1String("mailto") && QFile::exists(QString::fromLatin1(zirah::once::kProgram))
                   && zirah::once::Settings::load().askLinks;
        appId = zirah::defaultAppForType("x-scheme-handler/" + scheme);
        if (appId.isEmpty() && scheme != QLatin1String("mailto"))
            appId = zirah::defaultAppForTypes({scheme == QLatin1String("http") ? "x-scheme-handler/https" : "x-scheme-handler/http",
                                                "text/html"});
        if (appId.isEmpty())
            return say(NotStarted, scheme == QLatin1String("mailto") ? tr("There's no app for email links on this computer.")
                                                                     : tr("There's no web browser on this computer."));
    } else if ((what == QLatin1String("file") || what == QLatin1String("edit")) && args.size() == 2) {
        const zirahopen::Verdict v = what == QLatin1String("edit") ? zirahopen::checkTextFile(args.at(1), places)
                                                                    : zirahopen::checkFile(args.at(1), places);
        if (!v.ok()) return say(Refused, v.error);
        target = v.target;
        label = QFileInfo(target).fileName();
        appId = what == QLatin1String("edit") ? QStringLiteral("org.zirah.Notes") : zirah::defaultAppFor(target);
        if (appId.isEmpty()) return say(NotStarted, tr("No app on this computer can open “%1”.").arg(label));
        // Packages are refused above; the installer is never started from here
        if (appId == QLatin1String("org.zirah.Installer"))
            return say(Refused, zirah::windowsProgramKind(target).isEmpty()
                                    ? tr("“%1” is a software package, so it isn't opened from here.").arg(label)
                                    : tr("“%1” is a Windows program, so it isn't opened from here.").arg(label));
        askFirst = what == QLatin1String("file") && !zirah::once::whyAsk(target).isEmpty();
    } else if (what == QLatin1String("share") && args.size() == 2) {
        // Zirah Recorder's Share: one file, checked as a document is, handed to
        // Nearby Share, which still asks who it goes to (nothing is sent from here)
        const zirahopen::Verdict v = zirahopen::checkFile(args.at(1), places);
        if (!v.ok()) return say(Refused, v.error);
        target = v.target;
        label = QFileInfo(target).fileName();
        appId = QStringLiteral("org.zirah.Nearby");
    } else if (what == QLatin1String("versions") && args.size() == 2) {
        // "Older Versions…" in an app's menu: Files shows them, and the person
        // decides there; the app that asked gets nothing back
        const zirahopen::Verdict v = zirahopen::checkFile(args.at(1), places);
        if (!v.ok()) return say(Refused, v.error);
        older = v.target;
        appId = QStringLiteral("org.zirah.Files");
    } else if (what == QLatin1String("with") && args.size() == 3) {
        // "Open with" (Zirah Pictures): the document checked as for "file"; the app must be
        // installed and say it opens this kind of file (picture editors take any picture),
        // so a taken-over app can't name a program of its choosing
        const zirahopen::Verdict v = zirahopen::checkFile(args.at(2), places);
        if (!v.ok()) return say(Refused, v.error);
        target = v.target;
        label = QFileInfo(target).fileName();
        appId = args.at(1);
        const QString mime = QMimeDatabase().mimeTypeForFile(target).name();
        static const QStringList pictureEditors{QStringLiteral("org.zirah.Paint"), QStringLiteral("org.zirah.Whiteboard")};
        const bool opensIt = zirah::appsForType(mime).contains(appId)
                             || (mime.startsWith(QLatin1String("image/")) && pictureEditors.contains(appId));
        if (!opensIt || appId == QLatin1String("org.zirah.Installer"))
            return say(Refused, tr("“%1” isn't opened in that app from here.").arg(label));
    } else if (what == QLatin1String("folder") && (args.size() == 2 || args.size() == 3)) {
        const zirahopen::Verdict folder = zirahopen::checkFolder(args.at(1), places);
        if (!folder.ok()) return say(Refused, folder.error);
        target = folder.target;
        if (args.size() == 3) {
            const zirahopen::Verdict item = zirahopen::checkFolderItem(folder.target, args.at(2), places);
            if (!item.ok()) return say(Refused, item.error);
            target = item.target;   // Files opens its folder with it selected
        }
        appId = QStringLiteral("org.zirah.Files");
    } else if (what == QLatin1String("printers") && args.size() == 1) {
        // The print sheet's "Add a printer…": one fixed page of Control Panel
        appId = QStringLiteral("org.zirah.ControlPanel");
    } else if (what == QLatin1String("language") && args.size() == 1) {
        // Zirah Reader's "Get the fonts…": one fixed page of Control Panel (the
        // page and the place on it chosen here, not by the app)
        appId = QStringLiteral("org.zirah.ControlPanel");
    } else if (what == QLatin1String("spelling") && args.size() == 1) {
        // Spell check's "Language & Region…" (src/ui/SpellCheck.qml), the same way
        appId = QStringLiteral("org.zirah.ControlPanel");
    } else if (what == QLatin1String("add-spelling") && (args.size() == 1 || args.size() == 2)) {
        // Spell check's "Check Russian spelling too…": the sheet, with the
        // language picked; adding it is still the person's click (and password)
        static const QStringList known{QStringLiteral("ru"), QStringLiteral("uk"), QStringLiteral("el"), QStringLiteral("he"),
                                       QStringLiteral("eu"), QStringLiteral("gl"), QStringLiteral("sw")};
        if (args.size() == 2 && !known.contains(args.at(1))) return usage();
        appId = QStringLiteral("org.zirah.ControlPanel");
    } else if (what == QLatin1String("wallpaper") && args.size() == 2) {
        // Zirah Pictures' "Set as wallpaper": a picture from an allowed place, handed to
        // the shell (which copies it among the person's wallpapers)
        const zirahopen::Verdict v = zirahopen::checkFile(args.at(1), places);
        if (!v.ok()) return say(Refused, v.error);
        if (!QMimeDatabase().mimeTypeForFile(v.target).name().startsWith(QLatin1String("image/")))
            return say(Refused, tr("“%1” isn't a picture.").arg(QFileInfo(v.target).fileName()));
        if (dryRun) return {Started, {}, QStringLiteral("wallpaper: %1\n").arg(v.target)};
        if (const QString why = zirahopen::setWallpaper(v.target); !why.isEmpty()) return say(NotStarted, why);
        return {};
    } else if (what == QLatin1String("voice-typing") && args.size() == 1) {
        // Right-click › Start voice typing: the shell's voice typing, for the text box in
        // front (it decides; nothing of the caller's is passed on)
        if (dryRun) return {Started, {}, QStringLiteral("voice-typing: shell\n")};
        if (const QString why = zirahopen::shellAction(QStringLiteral("voice-typing")); !why.isEmpty()) return say(NotStarted, why);
        return {};
    } else if (what == QLatin1String("read-aloud") && args.size() == 1) {
        // Right-click › Read aloud where the app can't reach the shell: Super+R's reading
        // of the selection (the shell takes it, as Look Up does)
        if (dryRun) return {Started, {}, QStringLiteral("read-aloud: shell\n")};
        if (const QString why = zirahopen::shellAction(QStringLiteral("read-aloud")); !why.isEmpty()) return say(NotStarted, why);
        return {};
    } else if (what == QLatin1String("wifi") && args.size() == 2) {
        // Zirah Camera's Wi-Fi code: the shell asks whether to join; nothing joins here
        const QString code = args.at(1);
        if (!code.startsWith(QLatin1String("WIFI:"), Qt::CaseInsensitive) || code.size() > 1024) return say(Refused, tr("That isn't a Wi-Fi code."));
        if (dryRun) return {Started, {}, QStringLiteral("wifi: shell\n")};
        if (const QString why = zirahopen::joinWifiCode(code); !why.isEmpty()) return say(NotStarted, why);
        return {};
    } else if ((what == QLatin1String("contact") || what == QLatin1String("event")) && args.size() == 2) {
        // A card or an event from a code: the app opens with it to check; nothing is saved until the person says so there
        const bool contact = what == QLatin1String("contact");
        const QString text = args.at(1);
        if (text.size() > 8192 || !text.trimmed().startsWith(contact ? QLatin1String("BEGIN:VCARD") : QLatin1String("BEGIN:VCALENDAR"), Qt::CaseInsensitive))
            return say(Refused, contact ? tr("That isn't a contact card.") : tr("That isn't a calendar event."));
        appId = contact ? QStringLiteral("org.zirah.Contacts") : QStringLiteral("org.zirah.Calendar");
        if (dryRun) {
            target = QStringLiteral("/run/user/%1/zirah-open-handoff/code%2").arg(::getuid()).arg(contact ? ".vcf" : ".ics");
        } else {
            target = handoffFile(text, contact ? QStringLiteral(".vcf") : QStringLiteral(".ics"));
            if (target.isEmpty()) return say(NotStarted, tr("The card couldn't be handed over."));
        }
    } else if (what == QLatin1String("privacy") && args.size() == 1) {
        // Zirah Camera's "Open Privacy…": one fixed page of Control Panel
        appId = QStringLiteral("org.zirah.ControlPanel");
    } else if (what == QLatin1String("search") && args.size() == 1) {
        // Zirah Pictures' "Find it by what's in it", when that isn't on: Control Panel › Search
        appId = QStringLiteral("org.zirah.ControlPanel");
    } else if (what == QLatin1String("help") && args.size() == 2) {
        // F1 and the question marks: Zirah Help, at the pages about an app or a page of
        // Control Panel. Only a name of that form goes on, and Help only looks it up
        if (!zirah::plausibleHelpAbout(args.at(1))) return say(Refused, tr("That isn't a page of Zirah Help."));
        appId = QStringLiteral("org.zirah.Help");
    } else if (what == QLatin1String("problems") && args.size() == 3) {
        // Help › Report a Problem…: a Zirah app's desktop id and a process number, nothing
        // else. (Both are only what the app says; the report checks them itself.)
        static const QRegularExpression appForm(QStringLiteral("^org\\.zirah\\.[A-Za-z]{1,40}$"));
        static const QRegularExpression pidForm(QStringLiteral("^[1-9][0-9]{0,9}$"));
        if (!appForm.match(args.at(1)).hasMatch() || !pidForm.match(args.at(2)).hasMatch())
            return say(Refused, tr("That isn't an app to report a problem about."));
        appId = QStringLiteral("org.zirah.Problems");
    } else if (what == QLatin1String("scan") && args.size() == 1) {
        // Zirah Reader's "Scan…" with nothing open: Zirah Scan, as from the app grid
        appId = QStringLiteral("org.zirah.Scan");
        noFile = true;
    } else if (what == QLatin1String("scan-into") && args.size() == 6) {
        // Zirah Reader's Scan with a PDF open: Zirah Scan learns that a PDF waits
        // for pages, nothing of the PDF itself. Only numbers and a title to show
        // go on, each in the "--name=value" form (a title starting with "-" stays a title)
        if (!caller.isEmpty() && caller != QLatin1String("zirah-reader")) return say(Refused, tr("Only Zirah Reader asks for that."));
        const int pages = zirahopen::plainNumber(args.at(2), 100000);
        const int page = pages ? zirahopen::plainNumber(args.at(3), pages) : 0;
        const QString signedNow = args.at(4);
        if (!zirahopen::plausibleScanToken(args.at(1)) || !page || (signedNow != QLatin1String("0") && signedNow != QLatin1String("1")))
            return say(Refused, tr("That isn't a scan Zirah Reader can ask for."));
        const zirahopen::Verdict title = zirahopen::checkScanTitle(args.at(5));
        if (!title.ok()) return say(Refused, title.error);
        appId = QStringLiteral("org.zirah.Scan");
        noFile = true;
        passed << QStringLiteral("--for=") + args.at(1) << QStringLiteral("--pages=%1").arg(pages) << QStringLiteral("--page=%1").arg(page)
               << QStringLiteral("--signed=") + signedNow << QStringLiteral("--title=") + title.target;
    } else if (what == QLatin1String("scanned") && args.size() == 5) {
        // Zirah Scan handing the finished pages back: one PDF it wrote in the
        // hand-off folder (Zirah Reader may only read there), into the PDF
        // waiting under that number, where the person chose
        if (!caller.isEmpty() && caller != QLatin1String("zirah-scan")) return say(Refused, tr("Only Zirah Scan hands pages back."));
        const zirahopen::Verdict file = zirahopen::checkScanned(args.at(1), places);
        if (!file.ok()) return say(Refused, file.error);
        static const QStringList wheres{QStringLiteral("after"), QStringLiteral("before"), QStringLiteral("instead")};
        const int at = zirahopen::plainNumber(args.at(4), 100000);
        if (!zirahopen::plausibleScanToken(args.at(2)) || !wheres.contains(args.at(3)) || !at)
            return say(Refused, tr("That isn't a place in a PDF for scanned pages."));
        appId = QStringLiteral("org.zirah.Reader");
        noFile = true;
        passed << QStringLiteral("--insert-scan=") + file.target << QStringLiteral("--into=") + args.at(2)
               << QStringLiteral("--where=") + args.at(3) << QStringLiteral("--at=%1").arg(at);
    } else {
        return usage();
    }

    QStringList command = what == QLatin1String("problems")
                              ? QStringList{QStringLiteral("zirah-problems"), QStringLiteral("--app"), args.at(1), QStringLiteral("--pid"), args.at(2)}
                              : zirah::appCommand(appId, target);
    if (what == QLatin1String("printers") && !command.isEmpty()) command << QStringLiteral("--page") << QStringLiteral("printers");
    if (what == QLatin1String("language") && !command.isEmpty()) command << QStringLiteral("--page") << QStringLiteral("language/fonts");
    if (what == QLatin1String("spelling") && !command.isEmpty()) command << QStringLiteral("--page") << QStringLiteral("language/spelling");
    if (what == QLatin1String("add-spelling") && !command.isEmpty())
        command << QStringLiteral("--page") << QStringLiteral("language/add-spelling") + (args.size() == 2 ? u'-' + args.at(1) : QString());
    if (!older.isEmpty() && !command.isEmpty()) command << QStringLiteral("--older-versions") << older;
    if (what == QLatin1String("privacy") && !command.isEmpty()) command << QStringLiteral("--page") << QStringLiteral("privacy/camera");
    if (what == QLatin1String("search") && !command.isEmpty()) command << QStringLiteral("--page") << QStringLiteral("search");
    if (what == QLatin1String("help") && !command.isEmpty() && !args.at(1).isEmpty()) command << QStringLiteral("--for") << args.at(1);
    if (noFile && !command.isEmpty()) {
        command.removeAll(QString());   // the empty place a file would have had (Exec's %F)
        command << passed;
    }
    QString name = zirah::appName(appId);
    if (name.isEmpty() && what == QLatin1String("problems")) name = tr("Problem reports");
    if (askFirst) {
        command = {QString::fromLatin1(zirah::once::kProgram), QStringLiteral("ask"), target};
        appId = QStringLiteral("org.zirah.Once");
        name = tr("Just this once");
    }
    if (command.isEmpty()) return say(NotStarted, tr("%1 isn't installed, or can't start.").arg(name));
    // The program by its full path (systemd wants one), found in the system's own folders
    const QString program = programPath(command.first());
    if (program.isEmpty()) return say(NotStarted, tr("%1's program isn't on this computer.").arg(name));
    command[0] = program;

    if (dryRun) {
        Outcome o;
        o.out = QStringLiteral("app: %1\n").arg(appId);
        for (const QString &a : std::as_const(command)) o.out += QStringLiteral("arg: %1\n").arg(a);
        return o;
    }
    if (const QString why = zirahopen::startApp(command, appId, name, places.home,
                                                 zirah::plausibleActivationToken(activationToken) ? activationToken : QString());
        !why.isEmpty())
        return say(NotStarted, why);
    return {};
}

int finish(const Outcome &o)
{
    if (!o.out.isEmpty()) std::fputs(o.out.toUtf8().constData(), stdout);
    if (!o.error.isEmpty()) std::fprintf(stderr, "%s\n", o.error.toUtf8().constData());
    return o.code;
}
}

int main(int argc, char *argv[])
{
    // systemd --user, for a connection on zirah-open.socket: one request from a
    // sealed app (relay.h), on the socket it hands over as stdin
    const bool serving = argc == 2 && std::strcmp(argv[1], "--serve") == 0;
    cleanEnvironment();
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-open"));
    if (serving) {
        const zirahopen::Request r = zirahopen::receive(STDIN_FILENO);
        const Outcome o = r.error.isEmpty() ? handle(r.args, r.token, r.caller) : say(Refused, r.error);
        std::fprintf(stderr, "zirah-open: %s asked \"%s\": %s\n", r.caller.isEmpty() ? "an unknown program" : qPrintable(r.caller),
                     qPrintable(r.args.value(0) == QLatin1String("--dry-run") ? r.args.value(1) : r.args.value(0)),
                     o.code == Started ? "done" : qPrintable(o.error));
        zirahopen::reply(STDIN_FILENO, o);
        return 0;
    }

    QStringList args;
    for (int i = 1; i < argc; ++i) args << QString::fromLocal8Bit(argv[i]);
    // Inside a sealed app's walls there's no session bus: the zirah-open outside them does it
    if (g_sealed) return finish(zirahopen::forward(args, g_activationToken));
    return finish(handle(args, g_activationToken));
}
