// SPDX-License-Identifier: GPL-3.0-or-later
#include "lines.h"

#include <QCoreApplication>

#include <utility>

namespace ludo
{
namespace
{
struct Line
{
    const char *kind;
    Who who;
    Who other;   // for "sent": whose piece went home (Named for every other kind)
    const char *text;
};

constexpr Who N = Who::Named, Y = Who::You, C = Who::Computer;

// (translated through QCoreApplication::translate: Zirah's .qm files have no
// contexts, so "Ludo" is only for lupdate)
const Line kLines[] = {
    {"out", Y, N, QT_TRANSLATE_NOOP("Ludo", "You brought a piece out")},
    {"out", C, N, QT_TRANSLATE_NOOP("Ludo", "The computer brought a piece out")},
    {"out", N, N, QT_TRANSLATE_NOOP("Ludo", "%1 brought a piece out")},

    {"sent", Y, C, QT_TRANSLATE_NOOP("Ludo", "You sent the computer’s piece home")},
    {"sent", Y, N, QT_TRANSLATE_NOOP("Ludo", "You sent %2’s piece home")},
    {"sent", C, Y, QT_TRANSLATE_NOOP("Ludo", "The computer sent your piece home")},
    {"sent", C, C, QT_TRANSLATE_NOOP("Ludo", "The computer sent another computer’s piece home")},
    {"sent", C, N, QT_TRANSLATE_NOOP("Ludo", "The computer sent %2’s piece home")},
    {"sent", N, Y, QT_TRANSLATE_NOOP("Ludo", "%1 sent your piece home")},
    {"sent", N, C, QT_TRANSLATE_NOOP("Ludo", "%1 sent the computer’s piece home")},
    {"sent", N, N, QT_TRANSLATE_NOOP("Ludo", "%1 sent %2’s piece home")},

    {"home", Y, N, QT_TRANSLATE_NOOP("Ludo", "You brought a piece home")},
    {"home", C, N, QT_TRANSLATE_NOOP("Ludo", "The computer brought a piece home")},
    {"home", N, N, QT_TRANSLATE_NOOP("Ludo", "%1 brought a piece home")},

    {"star", Y, N, QT_TRANSLATE_NOOP("Ludo", "You landed on a star: safe")},
    {"star", C, N, QT_TRANSLATE_NOOP("Ludo", "The computer landed on a star: safe")},
    {"star", N, N, QT_TRANSLATE_NOOP("Ludo", "%1 landed on a star: safe")},

    {"six", Y, N, QT_TRANSLATE_NOOP("Ludo", "You rolled a 6 and went again")},
    {"six", C, N, QT_TRANSLATE_NOOP("Ludo", "The computer rolled a 6 and went again")},
    {"six", N, N, QT_TRANSLATE_NOOP("Ludo", "%1 rolled a 6 and went again")},

    {"three", Y, N, QT_TRANSLATE_NOOP("Ludo", "You rolled three 6s: the turn passes")},
    {"three", C, N, QT_TRANSLATE_NOOP("Ludo", "The computer rolled three 6s: the turn passes")},
    {"three", N, N, QT_TRANSLATE_NOOP("Ludo", "%1 rolled three 6s: the turn passes")},

    {"none", Y, N, QT_TRANSLATE_NOOP("Ludo", "You rolled but no piece could move")},
    {"none", C, N, QT_TRANSLATE_NOOP("Ludo", "The computer rolled but no piece could move")},
    {"none", N, N, QT_TRANSLATE_NOOP("Ludo", "%1 rolled but no piece could move")},

    {"won", Y, N, QT_TRANSLATE_NOOP("Ludo", "You won the game")},
    {"won", C, N, QT_TRANSLATE_NOOP("Ludo", "The computer won the game")},
    {"won", N, N, QT_TRANSLATE_NOOP("Ludo", "%1 won the game")},

    // Only someone on another device goes quiet, comes back, waits too long,
    // or has the computer play for them: no computer player's sentences
    {"away", Y, N, QT_TRANSLATE_NOOP("Ludo", "You went quiet: the computer took your seat")},
    {"away", N, N, QT_TRANSLATE_NOOP("Ludo", "%1 went quiet: the computer took %2")},
    {"back", Y, N, QT_TRANSLATE_NOOP("Ludo", "You’re back")},
    {"back", N, N, QT_TRANSLATE_NOOP("Ludo", "%1 is back")},
    {"slow", Y, N, QT_TRANSLATE_NOOP("Ludo", "You waited too long: the computer moved")},
    {"slow", N, N, QT_TRANSLATE_NOOP("Ludo", "%1 waited too long: the computer moved")},
    {"handed", Y, N, QT_TRANSLATE_NOOP("Ludo", "The computer plays for you now")},
    {"handed", N, N, QT_TRANSLATE_NOOP("Ludo", "The computer plays for %1 now")},

    {"stopped", N, N, QT_TRANSLATE_NOOP("Ludo", "The host ended the game")},

    // Not lines of Last moves: the turn card while a turn passes (PlayPage,
    // the phone's), %2 the dice
    {"turn-three", Y, N, QT_TRANSLATE_NOOP("Ludo", "You rolled three 6s")},
    {"turn-three", C, N, QT_TRANSLATE_NOOP("Ludo", "The computer rolled three 6s")},
    {"turn-three", N, N, QT_TRANSLATE_NOOP("Ludo", "%1 rolled three 6s")},
    {"turn-none", Y, N, QT_TRANSLATE_NOOP("Ludo", "You rolled %2: no piece can move")},
    {"turn-none", C, N, QT_TRANSLATE_NOOP("Ludo", "The computer rolled %2: no piece can move")},
    {"turn-none", N, N, QT_TRANSLATE_NOOP("Ludo", "%1 rolled %2: no piece can move")},
};

const char *const kKinds[] = {"out", "sent", "home", "star", "six", "three", "none", "won", "away", "back", "handed", "slow", "stopped", "turn-three", "turn-none"};

const char *exact(const QString &kind, Who who, Who other)
{
    for (const Line &l : kLines)
        if (kind == QLatin1String(l.kind) && l.who == who && l.other == other) return l.text;
    return nullptr;
}

const char *whoWord(Who w) { return w == Y ? "you" : w == C ? "computer" : "name"; }
} // namespace

const char *lineSentence(const QString &kind, Who who, Who other)
{
    if (kind != QLatin1String("sent")) other = N;
    // A pair no game has (the computer going quiet, your own piece sent
    // home by you): the sentence with the name, the nearest there is
    const std::pair<Who, Who> tries[] = {{who, other}, {who, N}, {N, other}, {N, N}};
    for (const auto &[w, o] : tries)
        if (const char *s = exact(kind, w, o)) return s;
    return nullptr;
}

QString fillNames(const QString &text, const QString &one, const QString &two)
{
    QString out;
    out.reserve(text.size() + one.size() + two.size());
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text.at(i) == u'%') {
            qsizetype j = i + 1;
            if (j < text.size() && text.at(j) == u'L') ++j;
            if (j < text.size() && (text.at(j) == u'1' || text.at(j) == u'2')) {
                out += text.at(j) == u'1' ? one : two;
                i = j;
                continue;
            }
        }
        out += text.at(i);
    }
    return out;
}

QString lineText(const QString &kind, Who who, Who other, const QString &whoName, const QString &otherName)
{
    const char *s = lineSentence(kind, who, other);
    return s ? fillNames(QCoreApplication::translate("Ludo", s), whoName, otherName) : QString();
}

QJsonObject lineSentences()
{
    static constexpr Who all[] = {N, Y, C};
    QJsonObject out;
    for (const char *kind : kKinds) {
        const QString k = QString::fromLatin1(kind);
        const qsizetype others = k == QLatin1String("sent") ? 3 : 1;
        for (Who who : all)
            for (qsizetype o = 0; o < others; ++o)
                out.insert(k + u'/' + QLatin1String(whoWord(who)) + u'/' + QLatin1String(whoWord(all[o])),
                           QCoreApplication::translate("Ludo", lineSentence(k, who, all[o])));
    }
    return out;
}
} // namespace ludo
