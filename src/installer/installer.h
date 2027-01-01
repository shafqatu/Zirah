#pragma once
// The installer's side of the window: the package (zirah::PackageInfo), the
// store's copy when it has one, the one question, and the install itself.
//
// Zirah's own system is sealed, so packages never go into it. Every kind
// goes into a Linux box of the person's own (src/lockers/appsbox.cpp,
// /usr/libexec/zirah/zirah-apps-box, which asks polkit for the
// administrator's password, org.zirah.software.box, before it changes
// anything):
//
//   Debian packages   the Debian apps box (Debian 13), with apt there fetching what it needs
//   RPM packages      the Fedora box, made the first time after a question with its size
//   single-file apps  open just this once (src/once, no password), or kept in Apps (password)
//   Flatpak           for you, with flatpak itself, as before
//   Windows programs  zirah-windows (src/windows/CONTRACT.md): Install (its installer
//                     runs in a C: drive of its own; password, org.zirah.software.windows),
//                     Keep as an app (a portable program copied into its own drive;
//                     password) or Open just this once (src/once, no password). The card
//                     shows the program as itself (src/common/peinfo.h: its icon, name,
//                     maker, version, signature); drivers, kernel anti-cheat, Store
//                     packages, 16-bit and ARM-only programs are refused with why.
//
// Before any of that, a .deb or .rpm is looked up in Zirah Store's checked
// Flathub data (storematch.h): when it clearly has the same app, the store's
// walled copy is offered first. A package that needs the system itself
// (kernel drivers, system services, setuid helpers…) is refused with the
// reason and the other way (Network › VPN, Printers, Drivers, Lockers).
//
// Where the package came from is read from the marks Downloads and browsers
// put on a download (user.xdg.origin.url, user.zirah.downloaded, .via,
// .checksum): "Downloaded from example.com today by Firefox · checksum
// matches". A locked package (Downloads found its checksum didn't match, and
// took every permission away) isn't read at all: the window says why, with
// the site from Downloads (About, on its D-Bus name), and offers Downloads.
//
// Nothing is installed by opening a package: only install() does, after the question.
//
// While this computer is lent (src/lend) to a child, or without installing
// apps, nothing is installed or opened once: the window says
// "Installing isn’t part of this lending" instead.
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVariantMap>

#include "viruscheck.h"
#include <QtQml/qqmlregistration.h>

class QProcess;
class QJsonObject;

class Installer : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Installer)
    QML_SINGLETON
    // "virus" (it's on the list of known viruses: src/viruscheck; "away" once it's locked away),
    // "package" (the package's window), "store" (the store has it), "printbox" (a maker's
    // printer or scanner driver: the question for the printer box, src/printbox), "ask"
    // (the question), "cant" (needs the system), "locked" (its checksum
    // didn't match: not installed), "busy", "done"
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // PackageInfo::toMap(), plus "checked" once the package has been looked at in full
    Q_PROPERTY(QVariantMap info READ info NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString progress READ progress NOTIFY changed)
    Q_PROPERTY(double fraction READ fraction NOTIFY changed)   // < 0: not known
    Q_PROPERTY(bool startedAsking READ startedAsking CONSTANT)   // --install: the question came first
    Q_PROPERTY(QString userName READ userName CONSTANT)
    // The store's copy: { id, name, developer, summary, icon } or {}
    Q_PROPERTY(QVariantMap store READ store NOTIFY changed)
    // The box it goes into: { system, title, os, letter, hue, here, size, sizeText, apps, made, metered }
    Q_PROPERTY(QVariantMap box READ box NOTIFY changed)
    // While busy: the steps, [{ key, label, sub, state: done|now|wait }], and whether the box is being made
    Q_PROPERTY(QVariantList stages READ stages NOTIFY changed)
    Q_PROPERTY(bool making READ making NOTIFY changed)
    Q_PROPERTY(bool waitingForPassword READ waitingForPassword NOTIFY changed)
    Q_PROPERTY(QString timeLeft READ timeLeft NOTIFY changed)
    // A driver put in the printer box: { maker, models, added: [names], made, scanner }
    Q_PROPERTY(QVariantMap printDone READ printDone NOTIFY changed)
    // What was installed: the apps in Apps now, [{ id, name }]
    Q_PROPERTY(QVariantList doneApps READ doneApps NOTIFY changed)
    // A package with no window: its commands in Zirah Terminal
    Q_PROPERTY(QStringList doneCommands READ doneCommands NOTIFY changed)
    // A single-file app is being opened once (not kept)
    Q_PROPERTY(bool once READ once NOTIFY changed)
    // "Open just this once" (src/once) is offered, and picked first: it came from the
    // internet, and Security Center says to ask for programs from there
    Q_PROPERTY(bool onceOffered READ onceOffered NOTIFY changed)
    Q_PROPERTY(bool onceSuggested READ onceSuggested NOTIFY changed)
    // A Windows program: what's being done ("install", "keep", "once", or ""), and why it
    // failed as a code ("" = it didn't fail: a "cant" without it is a refusal), see CONTRACT.md
    Q_PROPERTY(QString windowsAction READ windowsAction NOTIFY changed)
    Q_PROPERTY(QString failCode READ failCode NOTIFY changed)
    // Where it came from: { known, line, check, tone ("ok", "warn", ""), site, locked }
    Q_PROPERTY(QVariantMap origin READ origin NOTIFY changed)
    // The virus check of a program from the internet, when its checker is here and Security
    // Center says so: { state: "" (none) | "checking" | "none" | "not" | "found", title, text,
    // waiting (Install was pressed: it goes on when the check is done), name, system, does, busy }
    Q_PROPERTY(QVariantMap virus READ virus NOTIFY changed)
    // While this computer is lent to a child, or lent without installing apps (src/lend):
    // nothing is installed or opened from here, and the window says why
    Q_PROPERTY(bool noInstalls READ noInstalls NOTIFY changed)
    // While it's lent, why nothing is installed from here: "noApps" (a child, or
    // lent without installing apps), "unchecked" (any borrower: a package Zirah
    // can't check needs an administrator, and a borrower has none; checked apps
    // come from the Store), or ""
    Q_PROPERTY(QString lentOff READ lentOff NOTIFY changed)
    // A part of Windows that a Windows program needs (zirah-windows' card, --windows-part,
    // src/windows/parts.h): { key, title, maker, size, keep, version, page, for, icon }
    // while the state is "part". Its stage: "ask", "getting", "unpack", "error", "done"
    Q_PROPERTY(QVariantMap part READ part NOTIFY changed)
    Q_PROPERTY(QString partStage READ partStage NOTIFY changed)
    // A Windows program's own installer has been open a minute: if no window of its
    // came, the person can stop it (stopInstaller)
    Q_PROPERTY(bool installerSlow READ installerSlow NOTIFY changed)
  public:
    explicit Installer(QObject *parent = nullptr);

    /** Before the window: the package, and whether to ask at once. show: a state, for snapshots. */
    static void setStart(const QString &path, bool askNow, const QString &show);
    /** Instead: the card for a part of Windows (zirah-windows --windows-part's JSON). */
    static void setPartStart(const QString &about);

    QString state() const { return m_state; }
    QVariantMap info() const { return m_info; }
    QString error() const { return m_error; }
    QString progress() const { return m_progress; }
    double fraction() const { return m_fraction; }
    bool startedAsking() const;
    QString userName() const;
    QVariantMap store() const { return m_store; }
    QVariantMap box() const { return m_box; }
    QVariantList stages() const { return m_stages; }
    QVariantMap printDone() const { return m_printDone; }
    bool making() const { return m_making; }
    bool waitingForPassword() const { return m_waitingForPassword; }
    QString timeLeft() const { return m_timeLeft; }
    QVariantList doneApps() const { return m_doneApps; }
    QStringList doneCommands() const { return m_doneCommands; }
    bool once() const { return m_once; }
    bool onceOffered() const { return m_onceOffered; }
    bool onceSuggested() const { return m_onceOffered && m_onceSuggested; }
    QString windowsAction() const { return m_windowsAction; }
    QString failCode() const { return m_failCode; }
    QVariantMap origin() const { return m_origin; }
    QVariantMap virus() const { return m_virus; }
    bool noInstalls() const;
    QString lentOff() const;
    QVariantMap part() const { return m_part; }
    QString partStage() const { return m_partStage; }
    bool installerSlow() const { return m_installerSlow; }

    /** The part's card: Get it (zirah-windows fetches it from Microsoft), Stop, Not now. */
    Q_INVOKABLE void getPart();
    Q_INVOKABLE void stopPart();
    Q_INVOKABLE void closePart();
    /** Microsoft's page about the part, in the person's browser. */
    Q_INVOKABLE bool openPartPage();
    /** A Windows program's installer that showed nothing: its walls stopped. */
    Q_INVOKABLE void stopInstaller();

    /** The app was dragged to Applications (or Install… pressed): the question. */
    Q_INVOKABLE void ask();
    /** Back from the question to the package's window. */
    Q_INVOKABLE void back();
    Q_INVOKABLE void install();
    /** In a locker of its own that sees only this file, thrown away when it closes (zirah-once). */
    Q_INVOKABLE void openOnce();
    /** Zirah Store at the store's copy. */
    Q_INVOKABLE bool getFromStore();
    /** "The other way" for a package that needs the system (a Control Panel page, Lockers). */
    Q_INVOKABLE bool openOtherWay();
    /** Start the installed app. */
    Q_INVOKABLE bool openApp();
    /** A Windows program: "install", "keep", "once", "run" (a shortcut to an app installed here)
     *  or "start" (a shortcut to a program beside it, in a scratch drive). */
    Q_INVOKABLE void runWindows(const QString &action);
    /** One of the Windows apps just installed (Installer.doneApps' index). */
    Q_INVOKABLE bool openWindowsApp(int index);
    /** The window was hidden while installing: say so when it's done. */
    Q_INVOKABLE void carryOnHidden();
    /** A known virus: sealed for 30 days (Security Center › Viruses › Locked away), or opened
     *  just this once anyway. */
    Q_INVOKABLE void lockAway();
    Q_INVOKABLE void openVirusOnce();
    /** A locked package: Downloads, with its download chosen. */
    Q_INVOKABLE bool openDownloads();

  signals:
    void changed();
    /** Show the window again (an error after it was hidden). */
    void raiseRequested();

  private slots:
    // The printer box's service: a line of its job (src/printbox/work.h)
    void printBoxProgress(const QString &job, const QString &line);

  private:
    void startPart();
    void partLine(const QJsonObject &o);
    QVariantMap m_part;
    QString m_partStage;
    QByteArray m_partIn;
    bool m_installerSlow = false, m_installerStopped = false;
    QTimer m_slowInstaller;
    void lookUpPrintBox();
    void printBoxInstall();
    QString m_printJob;
    QVariantMap m_printDone;   // what the printer box said when it was done
    void setState(const QString &s, const QString &error = {});
    void runBox(const QStringList &args);
    void readBoxOutput();
    void boxEvent(const QVariantMap &e);
    void setStage(const QString &key, const QString &state, const QString &sub = {});
    void finished(bool ok, const QString &message);
    void notify(const QString &title, const QString &body);
    void afterChecked();
    void lookUpBox();
    void sample(const QString &show);
    void sampleWindows(const QString &show);
    void askDownloads();
    void checkForViruses();
    void virusChecked();
    bool waitForCheck(const QString &what);   // true: it goes on by itself when the check is done
    void windowsEvent(const QVariantMap &e);
    void windowsFailed(const QString &code, const QString &message);
    void addWindowsChoices();
    void lookUpShortcut();
    bool launchWindows(const QStringList &args, const QString &unitHint);
    QString m_path;
    QString m_state;
    QVariantMap m_info, m_store, m_box, m_origin;
    QString m_error, m_progress, m_timeLeft;
    double m_fraction = -1;
    QVariantList m_stages, m_doneApps;
    QStringList m_doneCommands;
    bool m_making = false, m_waitingForPassword = false, m_hidden = false, m_once = false;
    bool m_onceOffered = false, m_onceSuggested = false;
    bool m_checked = false, m_storeLooked = false;
    QString m_windowsAction, m_failCode, m_windowsId, m_runPath;
    QStringList m_runArgs;
    QVariantMap m_virus;
    zirah::viruses::Service *m_viruses = nullptr;
    zirah::viruses::Checker *m_checker = nullptr;
    zirah::viruses::Item m_known;
    QString m_waitingFor;        // "install", "keep", …: pressed while the check was still on
    QVariantMap m_shortcutApp;   // a shortcut's program, installed here: { id, n, name }
    bool m_windowsReady = false; // Open once: the account's Windows drive is made
    QProcess *m_process = nullptr;
    QByteArray m_output, m_lastWords;
    QElapsedTimer m_clock;
};
