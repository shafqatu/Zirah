// SPDX-License-Identifier: GPL-3.0-or-later
// Zirah's: libpiper's Japanese phonemizer needs Open JTalk and a 107 MB
// dictionary, and Zirah lists no Japanese voice, so this takes its place:
// load() always says no, which libpiper takes as "no Japanese voice here"
// (piper_create returns NULL for a Japanese voice). The class is libpiper's
// own (src/japanese_phonemizer.h, unchanged).
#include "japanese_phonemizer.h"

namespace piper {

JapanesePhonemizer::JapanesePhonemizer() = default;
JapanesePhonemizer::~JapanesePhonemizer() = default;

bool JapanesePhonemizer::load(const std::string &)
{
    loaded_ = false;
    return false;
}

std::vector<std::string> JapanesePhonemizer::phonemize(const std::string &)
{
    return {};
}

std::vector<std::string> JapanesePhonemizer::splitSentences(const std::string &text)
{
    return {text};
}

std::string JapanesePhonemizer::phonemizeSentence(const std::string &)
{
    return {};
}

}   // namespace piper
