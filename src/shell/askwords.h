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

/** The command pkexec asks about when the program has no words of its own
 *  ("Authentication is needed to run `/usr/bin/id -u' as the super user"), and the
 *  person it would run as ("": the administrator). ok: it was such a question. */
struct Command { bool ok = false; QString command, user; };
Command commandOf(const QString &action, const QString &message);

/** Text with anything invisible or direction-changing written out (\n, \u{202e}),
 *  so it can't pretend to be something else. *odd: there was some. */
QString visibleText(const QString &s, bool *odd = nullptr);

}   // namespace askwords
