// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Zirah's problem reports (../CONTRACT.md): what every part shares. Where
// reports go, the person's choice and the date of their yes, the reports kept
// on this computer, and the limits on the ones that go by themselves.
//
//   /usr/share/zirah/problems/receiver          where reports go; missing or empty: reports are off
//   ~/.config/zirah/problems.json               {mode: ask | itself | never, since, words}
//   ~/.local/share/zirah/problems/reports/*.json   each report: waiting, sent or refused
//   ~/.local/share/zirah/problems/asks/*.json   a crash the desktop noticed, to be made into a report
//   ~/.local/share/zirah/problems/state.json    how many went, today's automatic ones, the last check
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace problems
{
// The words someone agrees to for "Send them by themselves" (Welcome, Control
// Panel and the card all show version 1). A new version asks again.
constexpr int kWords = 1;
// What goes, and how long anything is kept (the privacy page says the same)
constexpr int kMaxBody = 64 * 1024;       // the receiver takes no more
constexpr int kMaxText = 60000;           // the report's text, within that
constexpr int kItselfPerDay = 5;          // automatic reports a day…
constexpr int kKeepWaitingDays = 30;      // …unsent ones are deleted after this
constexpr int kKeepDays = 90;             // the receiver deletes them then, and so do we

/** Where reports go (the receiver file's first line), or "": then reports are off everywhere. */
QString receiver();
inline bool available() { return !receiver().isEmpty(); }

/** ~/.local/share/zirah/problems (ZIRAH_PROBLEMS_HOME for tests) */
QString folder();
/** Makes folder() and its reports/ and asks/ only the person's (0700), and puts
 *  an older one's mode right (made 0775 by the window before 0.9.10). Every
 *  part that writes there calls it: the window, the agent, Control Panel, the
 *  shell's card. False if one couldn't be made or closed. */
bool makeFolders();
/** ~/.config/zirah/problems.json (ZIRAH_PROBLEMS_HOME/problems.json for tests) */
QString choiceFile();

/** What the person chose, and when they said yes to "by themselves" (and to which words). */
struct Choice {
    QString mode = QStringLiteral("ask");     // ask, itself, never
    QDateTime since;                          // when "itself" was chosen
    int words = 0;                            // the version of the words they saw
};
Choice choice();
/** Keeps the choice. Choosing "itself" records now and kWords. Leaving it
 *  deletes the automatic reports still waiting (the legal check: turning it
 *  off is as easy as turning it on, and nothing more goes by itself). */
bool setChoice(const QString &mode);

/** Zirah's own program: in Zirah's folders of /usr, or one of Zirah's apps.
 *  Only these may send by themselves; anything else only by hand. */
bool ownProgram(const QString &exe, const QString &appId);

// ---- Reports kept here --------------------------------------------------------
//
// A report: {id, made, sentBy: person | itself, kind, title, appName, appId,
// state: waiting | sent | refused, body: what goes to the receiver, number,
// key (to ask for it to be deleted), sentAt, status: sent | read | fixed |
// gone, fixedIn, askedDelete}
QString newId();
QJsonObject load(const QString &id);
bool save(const QJsonObject &report);
bool remove(const QString &id);
/** Newest first */
QList<QJsonObject> all();
QList<QJsonObject> waiting();

/** How many have gone from this computer, ever (Privacy's counter) */
int sentEver();
void countSent();

/** May an automatic report about this crash go now? At most kItselfPerDay a
 *  day, and the same crash (its signature) once a day. */
bool itselfAllowed(const QString &signature);
void itselfSent(const QString &signature);

/** When the receiver was last asked about this computer's reports (once a day) */
QDate lastChecked();
void checked();

/** Unsent reports older than kKeepWaitingDays and sent ones older than kKeepDays go; but not a
 *  check sent for the public list (its key removes its row there, which outlives the report). */
void tidy(const QDateTime &now = QDateTime::currentDateTime());

// ---- A crash the desktop noticed ----------------------------------------------
/** The shell writes this only when the person chose "by themselves";
 *  zirah-problems-agent makes the report and sends it. In "Ask me each time"
 *  a crash never comes here: the card opens the report window, and the person
 *  sends it from there. Answers the ask's id ("" if it couldn't be written). */
QString ask(qint64 pid, const QString &appId, const QString &appName, bool desktop = false);
/** The asks waiting for the agent, oldest first, each with its id ("ask"); it drops
 *  one with doneAsk() once its report is made (or none will be), so an ask is never
 *  gone before its report is there */
QList<QJsonObject> asksWaiting();
void doneAsk(const QString &id);
/** Every ask, dropped at once (Off: nothing is made) */
QList<QJsonObject> takeAsks();
/** How the report the desktop asked for is doing (the card's line): "waiting" (the
 *  ask not handled yet, or its report waiting to go), "sent" (the receiver has it),
 *  "refused", or "" when none was made (the same crash went today, five went
 *  today, by themselves was turned off) or it's gone */
QString askState(const QString &id);

/** Writes a file whole or not at all (a temporary file, then renamed). */
bool writeAtomically(const QString &path, const QByteArray &data);
QJsonObject readJson(const QString &path);
}
