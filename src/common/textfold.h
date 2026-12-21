#pragma once
// Text as search compares it (docs/design.md, "Urdu and Pashto": search).
// Searching finds what was meant, not only the exact letters typed:
//
//   - capitals and small letters are the same, and Latin accents go
//     (é is e, Ö is o);
//   - Arabic-script letters written more than one way are one letter: Arabic
//     ي and ى are Urdu ی, Arabic ك is Urdu ک, Arabic ه, ة and Urdu ۃ and ۀ
//     are Urdu ہ, Pashto ګ is گ, the alefs with hamza or madda (أ إ آ ٱ) are
//     ا, and ئ ؤ ۓ are the letters under their hamza;
//   - vowel marks (zabar, zer, pesh, tashdeed, khari zabar, the hamza mark),
//     Quranic marks, the kashida (ـ) and the invisible joiners and direction
//     marks (ZWNJ, ZWJ, LRM, RLM) are left out;
//   - digits are digits: ۱۲۳ and ١٢٣ are 123.
//
// Urdu's own letters that are really different stay apart: ے and ی, ھ and
// ہ, ں and ن, ٹ and ت, and Pashto's ښ ږ ځ څ ټ ډ ړ ڼ ې ۍ.
//
//   zirah::fold(text)              the folded text
//   zirah::fold(text, &from)       and where each of its characters came from
//                                   (from has one more entry: the text's end),
//                                   to mark a match in the original text
//   zirah::foldContains(hay, needle)   needle, already folded, in hay
#include <QList>
#include <QString>

namespace zirah
{
namespace detail
{
// Marks search leaves out
inline bool foldDropped(char32_t c)
{
    return (c >= 0x0300 && c <= 0x036F)        // Latin, Greek and Cyrillic accents (after decomposing)
        || (c >= 0x0610 && c <= 0x061A)        // Arabic honorifics and small marks
        || (c >= 0x064B && c <= 0x065F)        // zabar, zer, pesh, tanween, tashdeed, sukun, hamza marks
        || c == 0x0670                         // khari zabar (superscript alef)
        || (c >= 0x06D6 && c <= 0x06ED)        // Quranic marks
        || c == 0x0640                         // kashida (tatweel)
        || c == 0x061C                         // Arabic letter mark
        || (c >= 0x200B && c <= 0x200F)        // zero-width space, ZWNJ, ZWJ, LRM, RLM
        || (c >= 0x202A && c <= 0x202E)        // embeddings and overrides
        || (c >= 0x2066 && c <= 0x2069)        // isolates
        || c == 0xFEFF;
}

// One letter's search form (before case folding); 0: left out
inline char32_t foldLetter(char32_t c)
{
    switch (c) {
    case 0x064A:   // ي Arabic yeh
    case 0x0649:   // ى alef maksura
    case 0x06CC:   // ی Farsi/Urdu yeh
        return 0x06CC;
    case 0x0643:   // ك Arabic kaf
    case 0x06A9:   // ک keheh
        return 0x06A9;
    case 0x0647:   // ه Arabic heh
    case 0x06C1:   // ہ heh goal (Urdu)
    case 0x0629:   // ة teh marbuta
    case 0x06C3:   // ۃ teh marbuta goal
    case 0x06C0:   // ۀ heh with yeh above
    case 0x06C2:   // ۂ heh goal with hamza above
    case 0x06D5:   // ە ae
        return 0x06C1;
    case 0x06AB:   // ګ Pashto gaf
        return 0x06AF;
    case 0x0671:   // ٱ alef wasla
    case 0x0672:   // ٲ alef with wavy hamza
    case 0x0673:   // ٳ
        return 0x0627;
    default: break;
    }
    if (c >= 0x0660 && c <= 0x0669) return U'0' + (c - 0x0660);   // ٠–٩
    if (c >= 0x06F0 && c <= 0x06F9) return U'0' + (c - 0x06F0);   // ۰–۹
    if (c >= 0x0660 && c <= 0x0669) return U'0' + (c - 0x0660);   // ٠–٩ (Arabic)
    if (c >= 0x0966 && c <= 0x096F) return U'0' + (c - 0x0966);   // ०–९ (Hindi)
    return c;
}
}   // namespace detail

inline QString fold(const QString &text, QList<int> *from = nullptr)
{
    QString out;
    out.reserve(text.size());
    if (from) {
        from->clear();
        from->reserve(text.size() + 1);
    }
    auto put = [&](char32_t c, int at) {
        if (c < 0x10000) {
            out += QChar(char16_t(c));
            if (from) from->append(at);
        } else {
            out += QChar(QChar::highSurrogate(c));
            out += QChar(QChar::lowSurrogate(c));
            if (from) from->append({at, at});
        }
    };
    const int n = int(text.size());
    for (int i = 0; i < n;) {
        const int at = i;
        char32_t c = text.at(i).unicode();
        ++i;
        if (QChar::isHighSurrogate(c) && i < n && text.at(i).isLowSurrogate()) {
            c = QChar::surrogateToUcs4(char16_t(c), text.at(i).unicode());
            ++i;
        }
        if (c < 0x80) {   // ASCII: only capitals change
            put(c >= 'A' && c <= 'Z' ? c + 32 : c, at);
            continue;
        }
        if (detail::foldDropped(c)) continue;
        // Arabic presentation forms (old fonts' shaped letters, ﻻ): the letters
        if ((c >= 0xFB50 && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF)) {
            const QString d = QChar::decomposition(c);
            if (!d.isEmpty() && QChar::decompositionTag(c) != QChar::NoDecomposition) {
                for (const QChar &part : d)
                    if (!detail::foldDropped(part.unicode())) put(detail::foldLetter(part.unicode()), at);
                continue;
            }
        }
        // A letter with marks: its base letter (é → e, أ → ا, ئ → ي → ی, ۓ → ے),
        // the marks left out. Only in Latin, Greek, Cyrillic and Arabic: Korean
        // syllables and Japanese kana decompose too, into different letters.
        const bool decomposes = c < 0x0590 || (c >= 0x0600 && c <= 0x06FF) || (c >= 0x1E00 && c <= 0x1FFF);
        for (int depth = 0; decomposes && depth < 4 && QChar::decompositionTag(c) == QChar::Canonical; ++depth) {
            const QString d = QChar::decomposition(c);
            if (d.isEmpty()) break;
            c = d.at(0).unicode();
        }
        if (detail::foldDropped(c)) continue;
        c = detail::foldLetter(c);
        c = QChar::toCaseFolded(c);
        put(c, at);
    }
    if (from) from->append(n);
    return out;
}

// needle already folded (fold it once, outside a loop over many hays)
inline bool foldContains(const QString &hay, const QString &foldedNeedle)
{
    return foldedNeedle.isEmpty() || fold(hay).contains(foldedNeedle);
}
}   // namespace zirah
