#pragma once
// Which word list each language has (docs/design.md, "Spell check everywhere";
// wish 12 for 0.9.6, designed and approved 21 Dec 2026). Every list is
// Debian's, never one of our own: English comes with Zirah (en_US and en_GB in
// /usr/share/hunspell, copied in by mkosi.build.chroot), the others with the
// language's pack (scripts/language-addons.py), Swahili with a pack of its own,
// and (0.9.7) Russian, Ukrainian, Greek, Hebrew, Basque and Galician with
// spelling-only packs, though Zirah doesn't speak them yet.
// Finnish is Voikko's (hunspell has no good Finnish), so it works in Zirah's
// apps only. Urdu, Pashto, Malay and Filipino have no good free list, and
// Chinese needs none: their words are never marked.
#include <QChar>
#include <QString>
#include <QStringList>

namespace zirah::spell
{

enum class Kind {
    Hunspell,   // an .aff and a .dic in /usr/share/hunspell
    Voikko,     // Finnish: libvoikko and voikko-fi's morphology
    None,       // no good free word list (yet)
    Unneeded,   // written without spelling mistakes to mark (Chinese)
};

struct Language
{
    const char *code;       // Zirah's code (src/language/words.py): "de", "pt_BR"
    const char *files;      // hunspell's names, the first one there is used: "de_DE"
    const char *pack;       // the add-on that brings the list: "lang-de" ("": in Zirah)
    Kind kind;
    QChar::Script script;   // the letters it's written in
};

/** The table: Zirah's 34 languages, Swahili and the six spelling-only ones. */
const QList<Language> &languages();

/** The entry for a person's language ("de_AT" → de, "pt_BR" → pt_BR), or nullptr. */
const Language *languageFor(const QString &code);

/** English's list for a person's English: "en_GB" or "en_US". `choice` is
 *  Control Panel's ("en_GB", "en_US"; "" or "auto": by the language's country). */
QString englishList(const QString &code, const QString &choice);

/** The language's own name, as Control Panel shows it: "Deutsch", "English (UK)", "اردو". */
QString nativeName(const QString &code, const QString &englishChoice = QString());

/** The spelling-only language (0.9.7) a word none of the person's lists can
 *  judge looks like, from its letters: Cyrillic "uk" with і, ї, є or ґ, else
 *  "ru" (none for letters of Cyrillic's other languages: Serbian's ђ, Kazakh's
 *  қ…); Greek "el"; Hebrew "he"; anything else "" (Latin letters could be any
 *  of dozens of languages, Basque and Galician among them: no guess). */
QString guessLanguage(const QString &word);

/** True when the language's list can judge the word: every letter of it is in
 *  the language's alphabet. Russian's list can't judge "Привіт" (Ukrainian's і),
 *  Ukrainian's can't judge "объём", neither can judge Serbian's "љубав": such a
 *  word is never marked by them. True for every other language. */
bool alphabetHas(const QString &code, const QString &word);

/** The script a word is written in: the first letter's (Latin, Arabic, Devanagari…),
 *  QChar::Script_Unknown when it has no letter. */
QChar::Script scriptOf(const QString &word);

}   // namespace zirah::spell
