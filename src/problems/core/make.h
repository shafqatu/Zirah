// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Making a report: what systemd-coredump and the computer's log say about a
// crash (or what an app wrote while something went wrong), the person's own
// words, and this computer's facts, as the text that goes, cleaned
// (scrub.h). The text is in English, as the makers read it; the window around
// it speaks the person's language.
#include "scrub.h"
#include "store.h"

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include <functional>

namespace problems
{
/** Zirah's version, the chip, memory, graphics and language: "0.9.6 · arm64 · 8 GB · panthor · en_GB" */
struct Facts {
    QString zirah, arch, memory, graphics, language;
    QString line() const;
};
Facts facts();

struct Frame {
    QString name;       // "QImage::transformed()", or "n/a +0x2c2f10"
    QString module;     // "libQt6Gui.so.6"
};

/** A program that stopped by mistake, as systemd-coredump wrote it down */
struct Crash {
    bool found = false;
    qint64 pid = 0;
    QDateTime when;
    int signal = 0;
    QString exe;              // "/usr/bin/zirah-paint"
    QList<Frame> frames;      // the crashing thread, at most 16
    QStringList log;          // "14:31:40  message", its last lines before it stopped
    // Stopped by Linux for using all the memory (signal 9, no core dump, no stack):
    // the figures the kernel wrote in its "Out of memory: Killed process" line
    bool outOfMemory = false;
    QString memory;           // "anon-rss 3712345 kB · file-rss 1024 kB · … · oom_score_adj 0"
    qint64 heldKb = 0;        // what it held: anon-rss + file-rss + shmem-rss
    qint64 ramKb = 0;         // this computer's memory
    QString bootId;           // the start it happened in, as the journal writes it ("" when not known)
};
/** The newest crash of this process of the person's (coredumpctl, journalctl) */
Crash readCrash(qint64 pid);
/** The desktop's own: the newest crash of the shell or Wayfire in the last five minutes */
Crash readDesktopCrash();
/** A program Linux stopped for using all the memory (Console's "oom"): the kernel's line
 *  about that process within two minutes of when, and what it wrote before. By hand only. */
Crash readOutOfMemory(qint64 pid, const QDateTime &when);
/** The kernel's "Out of memory: Killed process 1234 (name) total-vm:…kB, anon-rss:…" line,
 *  read into the crash (pid, program, figures; never the UID). False if it isn't one. */
bool parseOutOfMemory(const QString &message, Crash *into);

/** A line of the computer's log the person picked (Console › Log), and the same process's
 *  lines around it, in this boot. By hand only. */
struct Picked {
    bool found = false;
    QDateTime when;
    QString level;               // error, warning, notice, info
    QString program, unit, exe;  // "NetworkManager", "NetworkManager.service", "/usr/sbin/NetworkManager"
    QString line;                // "22:41:03  message"
    QStringList before, after;   // up to `around` each, oldest first
};
Picked readLogLine(const QString &cursor, int around = 5);
/** A cursor as journalctl writes them: "s=…;i=…;b=…;m=…;t=…;x=…" (nothing else reaches journalctl) */
bool cursorLooksRight(const QString &cursor);

/** What a running app wrote in the last minutes ("14:31:40  message") */
QStringList readLog(qint64 pid, int minutes, int maxLines);
/** systemd-coredump's "Stack trace of thread" block, as frames (for the tests too) */
QList<Frame> parseFrames(const QString &coredumpInfo, int most = 16);
/** The start a crash happened in, from coredumpctl info's "Boot ID:" line ("" if none) */
QString parseBootId(const QString &coredumpInfo);
/** "_ZN6QImage11transformed…" → "QImage::transformed()" */
QString shortName(const QString &symbol);

/** SIGSEGV for 11 */
QString signalName(int signal);
/** What it means, in the report's English: "used memory it didn’t own" */
QString signalWords(int signal);

/** The app's version: Zirah's for Zirah's own, the package's for Debian's, or "" */
QString appVersion(const QString &exe, const QString &appId);

/** This start of the computer: its id, Zirah's version, when it began, and Zirah Doctor's
 *  record of starts (~/.local/state/zirah/doctor/starts.json: the start id and Zirah's
 *  version of each of the last 30 starts with a sign-in, since 0.9.7) */
struct Start {
    QString boot, zirah, startsFile;
    QString recorded;   // this Zirah as Zirah Doctor writes it down: IMAGE_VERSION, else VERSION_ID
    QDateTime began;
};
Start thisStart();
/** A start's id as the journal writes it: 32 small hex digits ("" if it isn't one) */
QString bootKey(const QString &id);
/** Zirah's version in a start, from Doctor's record of starts ("" when not kept) */
QString zirahIn(const QString &boot, const QString &startsFile);

/** When a crash happened, not when the report is made: whether it was in an earlier start,
 *  and Zirah's and the app's versions then ("" when not known). In this start they're
 *  today's: Zirah's system can't change while it runs. In an earlier one Zirah's comes from
 *  Doctor's record of starts; the app's is Zirah's for Zirah's own, and a package's only when
 *  Zirah was the same version then (Debian's programs come with Zirah's sealed system). */
struct Then {
    bool earlierStart = false;
    QString zirah, app;
};
Then versionsAt(const Crash &c, const QString &appId);
/** The same, with the start given (for the tests); appNow is asked for the app's version
 *  today only when that's also the version then */
Then versionsAt(const Crash &c, bool own, const Start &now, const std::function<QString()> &appNow);

/** A report being made: its parts, which the person can switch off */
struct Draft {
    QString kind = QStringLiteral("crash");     // crash | problem
    QString sentBy = QStringLiteral("person");  // person | itself
    QString appId, appName, appVersion;
    QString problemKind;                         // doesnt-work | looks-wrong | too-slow | closed-or-froze | idea
    QString about;                               // "": as kind says; "oom": Linux stopped it for its memory (a crash);
                                                 // "log": a line of the log the person picked (a problem)
    Crash crash;                                 // for a crash
    Then then;                                   // for a crash: the versions when it happened
    Picked picked;                               // for a line of the log
    QStringList log;                             // for a problem: what the app wrote lately
    int logMinutes = 10;
    QString words;                               // a crash: what they were doing
    QString happened, expected;                  // a problem
    bool withFrames = true, withLog = true, withFacts = true;
    QStringList takenOut;                        // what the person selected and took out
    Facts facts;
    Choice consent;                              // sent by itself: when they said yes, and to which words
};

/** The same crash, wherever it happens: app, signal and the first three frames */
QString signature(const Draft &d);
/** The whole report as it goes, cleaned; counts says what was taken out (tag → times). */
QString text(const Draft &d, const Scrubber &scrubber, QMap<QString, int> *counts = nullptr);
/** An app's id as the receiver takes it (org.zirah.Paint, or a program's name): other
 *  characters become "-" ("Web Content" → "Web-Content", "user@1000.service" → "user-1000.service") */
QString receiverAppId(const QString &id);
/** What goes to the receiver: the receiver's format 1 (receiver/README.md) */
QJsonObject body(const Draft &d, const QString &text, const Scrubber &scrubber);
}
