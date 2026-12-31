#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// The game's Last moves (Match::log's lines) as sentences people read: the
// window's list, the turn card on a guest's Zirah computer, the last move on
// a phone's page.
//
// One whole sentence for each kind of line and each player in it, never a
// name pasted into one frame for everyone: with three computer players, "%1
// sent %2’s piece home" read "The computer sent The computer’s piece home"
// (0.9.13's check, 31 Dec 2026), and "Zirah sent Zirah’s piece home" was how
// the person reading it learned that their own piece went home. Languages
// differ in case and gender too: "you", "the computer" and a name each take
// their own words around them, so each gets its own sentence to translate.
//
// In every sentence %1 is the name of the one who acted and %2 the other
// one's: whose piece went home ("sent"), the seat's colour ("away"). A
// sentence about "you" or "the computer" has no %1.
#include <QJsonObject>
#include <QString>

namespace ludo
{
// Who a player is to the one reading the line
enum class Who {
    Named,      // by their name: a friend at this computer, a phone, another Zirah computer, or a colour
    You,        // the one reading it (the seat marked "(you)")
    Computer,   // a computer player ("The computer"; several are all "the computer")
};

// The English sentence for a line (the text it's translated by): kind as
// Match::log writes it (out, sent, home, star, six, three, none, won, away,
// back, handed, slow, stopped), who acted, and for "sent" whose piece went
// home. A kind it doesn't know: nullptr. Players that can't be in a line
// (the computer never goes quiet) get the sentence with their name.
const char *lineSentence(const QString &kind, Who who, Who other = Who::Named);

// The same, translated, with the names put in (%1 who, %2 other). A kind it
// doesn't know: "".
QString lineText(const QString &kind, Who who, Who other, const QString &whoName, const QString &otherName);

// Every sentence, translated, for the phone page (it has no translations of
// its own): "kind/who/other" → sentence, who and other "name", "you" or
// "computer" ("sent" has every other; the others only "name").
QJsonObject lineSentences();

// %1 and %2 (or %L1, %L2, as the translations for languages written from
// the right have them) replaced in one go: a name with "%2" in it stays as it is
QString fillNames(const QString &text, const QString &one, const QString &two);
} // namespace ludo
