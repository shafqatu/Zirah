#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Voice typing's "With commands" (docs/design.md, "Voice typing"): plain
// rules in Zirah's own code, no AI. What Whisper heard becomes what is typed:
//   - filler words (um, uh) and a word said twice in a row are left out;
//   - "new line", "new paragraph", "full stop", "comma", "question mark"
//     become what they say (never Enter in a terminal: no new lines there);
//   - "scratch that" takes the last sentence away;
//   - Tidied's requests ("make it shorter", "more polite", "as a list") are
//     taken out and handed on.
// Each language has its own words for these (translated with the others,
// src/language): a language without them yet gets Whisper's own punctuation.
// Pure (Qt Core only), for tests: tests/tst_dictation.cpp.
#include <QString>
#include <QStringList>
#include <functional>

namespace Dictation {

enum class Mode { AsHeard, Commands, Tidied };

// A rule's words in the language spoken: (English text, translators' note)
// → the words, alternatives between "|"; "" when the language has none
using Words = std::function<QString(const char *source, const char *comment)>;

struct Step {
    QString text;       // everything typed in this round, after this piece
    QString request;    // Tidied: "shorter", "polite" or "list", else ""
};

// What a round of voice typing has typed so far (@before) and what was just
// heard: the round's text now
Step apply(const QString &before, const QString &heard, Mode mode, bool terminal, const Words &words);

// Words in a text, for "Done · 21 words"
int countWords(const QString &text);

// The English rule texts (for Words in English, and for the translators)
struct Rule {
    const char *id;
    struct {
        const char *source;
        const char *comment;
    } text;
};
const QList<Rule> &rules();

}   // namespace Dictation
