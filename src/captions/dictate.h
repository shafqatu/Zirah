#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Voice typing's way of listening (docs/design.md, "Voice typing"), inside the
// captions engine's walls. engine.cpp loads the model and says it's ready,
// then hands over here when the first line asked for {"mode":"dictate"}.
#include <string>
#include <vector>

struct whisper_context;

namespace zirah::dictate {

// "Agree twice": each new reading of the growing sound is held against the
// reading before; the words both give, from the start, are settled and never
// taken back (the local agreement idea). Pure, for tests.
struct Agreement {
    std::vector<std::string> fixed;   // settled words
    std::vector<std::string> last;    // the previous reading

    // A new reading: returns the words to show (the settled ones, then what
    // the newest reading has after them)
    std::vector<std::string> add(const std::vector<std::string> &reading);
    void clear() { fixed.clear(); last.clear(); }
};

// Words as Whisper wrote them, split at spaces, and back
std::vector<std::string> words(const std::string &text);
std::string join(const std::vector<std::string> &w);
// A word compared without its case and the marks around it ("Hello," == "hello")
std::string plain(const std::string &word);
// Whisper's sound marks ("[Music]", "(laughs)", "♪") taken out: never typed
std::string withoutMarks(const std::string &text);
// What Whisper is known to write on near-silence ("Thank you.", "Thanks for
// watching!"); thrown away when it comes from a moment of sound
bool invented(const std::string &text);

// One line of JSON to the listener; false once it has gone
using Say = bool (*)(const std::string &json);

// Reads the sound on standard input (16-bit little-endian, one channel,
// 16 000 a second) until it ends, and writes one JSON object per line:
//   {"talking":true}          someone started talking;
//   {"live":"…","fixed":N}    the words heard so far in this stretch of talk
//                             (the first N are settled);
//   {"final":"…"}             at a pause (or after 15 s of talk without
//                             one): what was said, to be typed;
//   {"talking":false}         the stretch of talk is over;
//   {"done":true}             the sound has ended and everything is said.
// Returns the program's exit code.
int run(whisper_context *ctx, const std::string &language, Say say);

}   // namespace zirah::dictate
