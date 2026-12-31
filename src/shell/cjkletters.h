#pragma once
// Chinese, Japanese and Korean letters that need the CJK fonts add-on
// (src/common/cjkfonts.h: Noto Sans and Serif CJK): without it Zirah has no
// font that draws them (DejaVu, Inter, Liberation, URW, JetBrains Mono,
// Atkinson, Noto Color Emoji), so they show as boxes. Zirah Remote offers the
// fonts once when such letters come from another computer (remotefonts.h).
//
// Han (the Unified Ideographs and all their extensions, the compatibility
// ones, radicals and strokes), Hiragana and Katakana (with their halfwidth
// forms and phonetic extensions), Hangul (syllables and every block of
// jamo), Bopomofo, Kanbun, the CJK punctuation and symbols, enclosed CJK
// letters, CJK compatibility signs, vertical forms, and the fullwidth forms.
// Left out: U+3000, the ideographic space (a space draws nothing); the Yijing
// hexagrams U+4DC0–4DFF (DejaVu has them); and the four emoji among the CJK
// signs, 〰 〽 ㊗ ㊙, which the emoji font draws.
#include <QStringView>

namespace zirah::cjk {

/** A letter that shows as a box until the CJK fonts are here. */
constexpr bool needsFonts(char32_t c)
{
    if (c < 0x1100) return false;
    if (c == 0x3030 || c == 0x303D || c == 0x3297 || c == 0x3299) return false;   // emoji
    return (c >= 0x1100 && c <= 0x11FF)        // Hangul Jamo
        || (c >= 0x2E80 && c <= 0x2FDF)        // CJK Radicals Supplement, Kangxi Radicals
        || (c >= 0x2FF0 && c <= 0x2FFF)        // Ideographic Description Characters
        || (c >= 0x3001 && c <= 0x303F)        // CJK Symbols and Punctuation (not the ideographic space)
        || (c >= 0x3040 && c <= 0x33FF)        // Hiragana, Katakana, Bopomofo, Hangul Compatibility Jamo, Kanbun,
                                               // Bopomofo Extended, CJK Strokes, Katakana Phonetic Extensions,
                                               // Enclosed CJK Letters and Months, CJK Compatibility
        || (c >= 0x3400 && c <= 0x4DBF)        // CJK Unified Ideographs Extension A
        || (c >= 0x4E00 && c <= 0x9FFF)        // CJK Unified Ideographs
        || (c >= 0xA960 && c <= 0xA97F)        // Hangul Jamo Extended-A
        || (c >= 0xAC00 && c <= 0xD7FF)        // Hangul Syllables, Hangul Jamo Extended-B
        || (c >= 0xF900 && c <= 0xFAFF)        // CJK Compatibility Ideographs
        || (c >= 0xFE10 && c <= 0xFE1F)        // Vertical Forms
        || (c >= 0xFE30 && c <= 0xFE4F)        // CJK Compatibility Forms
        || (c >= 0xFF01 && c <= 0xFFEE)        // Halfwidth and Fullwidth Forms
        || (c >= 0x20000 && c <= 0x3FFFD);     // Extensions B to H, Compatibility Ideographs Supplement
}

/** Some letter in the text needs the CJK fonts (a lone surrogate counts as none). */
inline bool hasLetters(QStringView text)
{
    const qsizetype n = text.size();
    for (qsizetype i = 0; i < n; ++i) {
        char32_t c = text[i].unicode();
        if (c < 0x1100) continue;
        if (QChar::isHighSurrogate(c) && i + 1 < n && text[i + 1].isLowSurrogate()) {
            c = QChar::surrogateToUcs4(char16_t(c), text[i + 1].unicode());
            ++i;
        }
        if (needsFonts(c)) return true;
    }
    return false;
}

}   // namespace zirah::cjk
