#pragma once
// How Zirah's confined apps (Zirah Reader, Mail) start other apps: never
// themselves, always by asking zirah-open (src/open), which checks the
// request as if a stranger made it and starts the app outside their AppArmor
// profile. Their profiles let them run that and nothing else. Header only,
// so an app needs no build change to use it.
//
//   askOpener({"url", url})               a web or email link
//   askOpener({"url-from-new-sender", url})  a link in mail from someone never written to (it may ask first)
//   askOpener({"file", path})             a document, in its default app
//   askOpener({"folder", folder, item})   Files at a folder, the item selected
//   askOpener({"versions", path})          Files at the file's older versions
//   askOpener({"share", path})            a file, to Nearby Share (Zirah Recorder)
//   askOpener({"edit", path})             a text file, in Notes
//   askOpener({"with", appId, path})      a document, in an app the person picked (Open with)
//   openHelp("app:org.zirah.Mail")       Zirah Help, at the pages about an app or a page
//   openProblemReport("org.zirah.Mail") Help › Report a Problem…, about this app
//
// ZIRAH_OPEN names another zirah-open, for builds that aren't installed.
// (Installed and confined, the apps can only run /usr/libexec/zirah-open.)
#include "launchtoken.h"

#include <QCoreApplication>
#include <QObject>
#include <QProcess>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace zirah
{
inline QString openerProgram()
{
    const QString dev = qEnvironmentVariable("ZIRAH_OPEN");
    return dev.isEmpty() ? QStringLiteral("/usr/libexec/zirah-open") : dev;
}

/** Ask zirah-open, and wait for its answer (it's quick: a check, then a call to
 *  systemd). Returns "" when the app was started, otherwise why not, in words
 *  for the person. */
inline QString askOpener(const QStringList &request)
{
    auto tr = [](const char *s) { return QCoreApplication::translate("zirah::Opener", s); };
    QProcess p;
    p.setProgram(openerProgram());
    p.setArguments(request);
    p.setStandardInputFile(QProcess::nullDevice());
    // The person's click (launchtoken.h): zirah-open hands it to the app it starts
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("XDG_ACTIVATION_TOKEN"));
    if (const QString token = launchToken(); !token.isEmpty()) env.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), token);
    p.setProcessEnvironment(env);
    p.start();
    if (!p.waitForStarted(5000)) return tr("Zirah's opener couldn't start (%1).").arg(p.errorString());
    if (!p.waitForFinished(20000)) {
        p.kill();
        p.waitForFinished(2000);
        return tr("Zirah's opener didn't answer in time.");
    }
    if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) return {};
    // Its reason is one line on stderr
    const QString why = QString::fromUtf8(p.readAllStandardError()).trimmed().section(u'\n', 0, 0).simplified().left(300);
    return why.isEmpty() ? tr("That couldn't be opened.") : why;
}

/** "Older Versions…" in an app's menu: Files, at the shelf with this file's older ones. */
inline QString askOlderVersions(const QString &path) { return askOpener({QStringLiteral("versions"), path}); }

/** What Zirah Help opens for (zirah-open and the shell check it before passing it on). */
inline bool plausibleHelpAbout(const QString &about)
{
    static const QRegularExpression form(QStringLiteral("^((app:org\\.zirah\\.[A-Za-z]{1,40})|(page:[a-z]{1,30}(/[a-z]{1,30})?)|(find:[a-z0-9-]{1,40}))?$"));
    return form.match(about).hasMatch();
}

/** Ask zirah-open without waiting for its answer (Help, a problem report). */
inline void askOpenerLater(const QStringList &request)
{
    auto *p = new QProcess(QCoreApplication::instance());
    p->setProgram(openerProgram());
    p->setArguments(request);
    p->setStandardInputFile(QProcess::nullDevice());
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("XDG_ACTIVATION_TOKEN"));
    if (const QString token = launchToken(); !token.isEmpty()) env.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), token);
    p->setProcessEnvironment(env);
    QObject::connect(p, &QProcess::finished, p, &QObject::deleteLater);
    QObject::connect(p, &QProcess::errorOccurred, p, &QObject::deleteLater);
    p->start();
}

/** Zirah Help (F1, the question marks): "app:org.zirah.Files", "page:displays", a page
 *  of Help by its id ("find:rename"), or "" for its first page. Doesn't wait. */
inline void openHelp(const QString &about) { askOpenerLater({QStringLiteral("help"), about}); }

/** Help › Report a Problem… (src/ui/CommandList.qml): the problem report about this
 *  app, by its desktop id (zirah-problems --app ID --pid PID). Doesn't wait. */
inline void openProblemReport(const QString &appId)
{
    askOpenerLater({QStringLiteral("problems"), appId, QString::number(QCoreApplication::applicationPid())});
}
}
