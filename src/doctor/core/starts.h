// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  Start-up (board DoctorMain, startup()): how long each start took, step by
    step, what took long, and what starts when you sign in.

    Nothing measures start-up by itself, so Doctor keeps a note of each one:
    zirah-doctor --record-start (zirah-doctor-starts.timer, a few minutes after
    the first sign-in of a start) calls record(), which writes one entry per
    start (by the kernel's boot_id) into
        ~/.local/state/zirah/doctor/starts.json      the last 30, newest first
    from systemd's own times (the system's service manager over D-Bus, or
    systemd-analyze when D-Bus doesn't answer), the person's own service
    manager (the sign-in went through), and the desktop's "drawn" mark
    ($XDG_RUNTIME_DIR/zirah-desktop-ready, src/shell/main.cpp).

    The steps, as the board draws them:
      Firmware      the computer's own start, before Zirah's start menu
      Boot loader   the start menu
      Zirah starts  from the kernel to the login screen, without the time
                    the disk waited for its password (systemd-cryptsetup@…)
      Signing in    from the password going through to the desktop drawn
    The time the login screen waited for the person isn't counted either.
    The apps that start at sign-in come after the desktop is there; each
    one's processor time in its first minutes is kept (its cgroup's cpu.stat).

    entry { boot, when, version, total, firmware, loader, zirah, signin, unlock,
            atLogin, kernel, initrd, system, apps: [{file, name, cpu}],
            waits: [{mount, unit, ms, ok}], blame: [{unit, ms}] }      (ms)

    Also here: /etc/fstab's network drives (the ones a start waits for),
    systemd-analyze's texts, and the update service's start log
    (/var/lib/zirah-updated/starts.log), all as pure functions for the tests.  */
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace doctor::starts
{
struct Took
{
    QString unit;
    qint64 ms = 0;
};
struct Wait
{
    QString mount, unit;
    qint64 ms = 0;
    bool ok = true;          // it was there (the mount went through)
};
struct AppCost
{
    QString file, name;
    qint64 cpu = -1;         // processor time, ms; -1: not known (it had ended)
};

/** One start's facts, as systemd and the desktop tell them. Times in µs on the
 *  monotonic clock (counted from the kernel's start); 0: not known. */
struct Facts
{
    quint64 firmware = 0, loader = 0, initrd = 0, userspace = 0, finish = 0;
    qint64 kernelRealtime = 0;     // µs since the epoch, when the kernel started
    quint64 userStart = 0;         // the person's own service manager started (the sign-in went through)
    quint64 desktopReady = 0;      // the desktop was drawn
    quint64 unlock = 0;            // the disk waited for its password, and unlocked
    QString version;
    QList<Took> blame;             // the units that took longest, longest first
    QList<Wait> waits;             // network drives in /etc/fstab
    QList<AppCost> apps;           // the sign-in apps that were on
};

/** The board's steps, in ms. */
struct Steps
{
    qint64 firmware = 0, loader = 0, zirah = 0, signin = 0, total = 0;
    qint64 unlock = 0, atLogin = 0;       // left out
    qint64 kernel = 0, initrd = 0, system = 0;   // systemd's own split
    bool signinKnown = false;
};
Steps stepsOf(const Facts &f);

/** The starts.json entry of a start. */
QJsonObject entryOf(const Facts &f, const QString &bootId);

/** ~/.local/state/zirah/doctor/starts.json */
QString startsFile();
/** The starts kept, newest first. */
QJsonArray load(const QString &file = {});
bool save(const QJsonArray &starts, const QString &file = {});
/** `starts` with `entry` first, unless its boot is there already; the last `keep`. */
QJsonArray added(QJsonArray starts, const QJsonObject &entry, int keep = 30);

/** This start's facts: D-Bus (systemd-analyze when it doesn't answer), the desktop's
 *  mark, the network drives, the sign-in apps' processor time. `root` for tests. */
Facts readFacts(const QString &root = {});
/** zirah-doctor --record-start: keeps this start in starts.json, once per start (by
 *  root/proc/sys/kernel/random/boot_id). A start that hasn't finished yet (systemd's
 *  FinishTimestamp is 0) is left for later. `given`: facts read already (tests). */
bool record(const QString &root = {}, const Facts *given = nullptr);

// ---- texts ----

/** systemd's time spans: "1min 2.345s", "345ms", "2.5s", "1h 2min" → ms (-1: not one). */
qint64 parseSpan(const QString &text);
/** systemd-analyze's first line ("Startup finished in 3.1s (firmware) + … = 19.7s"), in µs as Facts holds
 *  them (firmware and loader count back from the kernel's start, as systemd's do). False: not finished. */
bool parseAnalyze(const QString &text, Facts *f);
/** systemd-analyze blame: the units, longest first. */
QList<Took> parseBlame(const QString &text);

struct Mount
{
    QString source, mount, type, options;
    QStringList opts;
    bool network = false, nofail = false;
    bool waits = false;          // a start waits for it: network, and not nofail, noauto or an automount
};
/** /etc/fstab's lines (the mount point's \040 and the like written out). */
QList<Mount> parseFstab(const QString &text);
/** systemd's unit for a mount point ("/mnt/old nas" → "mnt-old\x20nas.mount"). */
QString unitForMount(const QString &mountPoint);
/** The computer a network drive is on ("//192.168.1.40/share" → "192.168.1.40"). */
QString hostOf(const Mount &m);

struct LogEvent
{
    qint64 when = 0;
    QString version, result, reason;   // result: trying | ok | failed
    int tryNo = 0, of = 0;
};
/** /var/lib/zirah-updated/starts.log: "<time> <version> <try> <of> trying|ok|failed [reason]". */
QList<LogEvent> parseStartsLog(const QString &text);

/** Starts that got slower, and since when and why, from the starts kept (newest first). */
struct Slower
{
    int count = 0;           // the newest `count` starts are the slow ones (0: none)
    qint64 since = 0;        // the first slow one's time
    qint64 before = 0, after = 0;   // the usual total, before and since (ms)
    QString kind;            // app | update | unit | drive | "" (not known)
    QString name;            // the app's, the version, the unit's or the drive's
};
Slower whySlower(const QJsonArray &starts, const QList<LogEvent> &log = {});

/** A unit in plain words: "Waiting for the network", "Checking for firmware updates". */
QString plainUnit(const QString &unit, const QString &description = {});

/** The sign-in apps' processor time, from the person's app.slice cgroup folder: autostart file → ms. */
QHash<QString, qint64> signInCosts(const QString &appSlice);
}
