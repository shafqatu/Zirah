// What a password card says will happen, in words people know (Overlay.qml's
// adminCard; asked by polkitagent.cpp). No shell in it: tested by
// "make tests APP=askwords".
#pragma once

#include <QString>

namespace askwords
{

/** What saying yes does, for polkit's action id and its message (names already filled
 *  in; polkit hands the agent nothing else but process numbers): "To change this
 *  computer's name." for a known action of the system's own parts; else the message,
 *  without its "Authentication is required" when it begins like that (the card's title
 *  says it). Never empty. */
QString what(const QString &action, const QString &message);

/** What saying yes to one of Zirah's own actions (org.zirah.…) does, in the person's
 *  language: the card's words for every one that can ask for a password, whatever its
 *  .policy's English message says. "": not Zirah's, or one that never asks. */
QString own(const QString &action);

/** Saying yes lets the asker run anything as the administrator, and polkit doesn't say
 *  what: a new service of its own ("start transient unit"), service files, or a sentence
 *  about the system's services that isn't known. Then what() would play it down. */
bool runsAnything(const QString &action, const QString &message);

/** The command pkexec asks about when the program has no words of its own
 *  ("Authentication is needed to run `/usr/bin/id -u' as the super user", in the person's
 *  language), and the person it would run as ("": the administrator). ok: it was such a
 *  question. shortened: pkexec left out the middle of a long command. */
struct Command { bool ok = false; QString command, user; bool shortened = false; };
Command commandOf(const QString &action, const QString &message);

/** The whole of a command pkexec shortened, from the words pkexec was started with.
 *  "": they don't go with what it said. */
QString wholeCommand(const QString &message, const QList<QByteArray> &started);

/** Text with anything invisible or direction-changing written out (\n, \u{202e}),
 *  so it can't pretend to be something else. *odd: there was some. */
QString visibleText(const QString &s, bool *odd = nullptr);

}   // namespace askwords
