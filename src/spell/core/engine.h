#pragma once
// The spelling service's checker: a person's languages, their word lists and
// their own words. A word is right when any of the person's languages written
// in its letters knows it, or when it is one of their own words. Words in
// letters none of their lists is written in are never marked (Urdu, Chinese,
// Russian…), and Arabic's list is used only when Arabic is the person's and
// Urdu, Pashto, Persian and Sindhi aren't: those share its letters, and a
// list for one marks the others' words wrong.
#include "languages.h"
#include "lists.h"

#include <QHash>
#include <QJsonArray>
#include <QSet>
#include <QString>
#include <QStringList>

#include <memory>
#include <vector>

namespace zirah::spell
{

class Engine
{
public:
    /** dir: where hunspell's lists are ("/usr/share/hunspell"). */
    explicit Engine(const QString &dir = QStringLiteral("/usr/share/hunspell"));

    /** The person's languages in order ("en_GB", "de_DE", "ur_PK") and
     *  Control Panel's English ("", "en_GB", "en_US"). Lists load now. */
    void setLanguages(const QStringList &codes, const QString &english, bool again = false);
    /** True when a list that wasn't here when the languages were set is now
     *  (its pack came): setLanguages(…, true) opens it. */
    bool listArrived() const;
    QStringList codes() const { return m_codes; }
    /** The person's own words (Words I added). */
    void setOwnWords(const QStringList &words);

    /** For Control Panel, menus and the F7 card:
     *  [{code, name, state, pack}]; state: "ready", "pack" (comes with its
     *  pack, which isn't here), "apps" (Finnish: Zirah's apps only),
     *  "none" (no good free list), "unneeded" (Chinese). */
    QJsonArray describe() const;

    /** True when the word is right, or isn't one any list can judge. */
    bool right(const QString &word) const;
    /** A word worth checking that no list of the person's judges, though a
     *  language could (0.9.7: a Russian word for someone with English and
     *  German): that language's code. One of the person's own written in those
     *  letters, its list not here yet, comes first; else guessLanguage(), if
     *  its pack is one there is to have (setPacks). "" for every other word
     *  (checked, not worth checking, letters of a language of theirs with no
     *  list, Latin letters, a language with no pack). */
    QString looksLike(const QString &word) const;
    /** The language packs there are to have ("lang-ru"…): the add-on
     *  catalog's, as catalogPacks() reads them. A guessed language with no
     *  pack is never offered (0.9.7: Hebrew's and Galician's wait for a legal
     *  check; development images have no catalog at all). */
    void setPacks(const QSet<QString> &packs) { m_packs = packs; }
    /** The language packs of an add-on catalog (sealed images:
     *  /usr/share/zirah/addons/lang-*.conf). */
    static QSet<QString> catalogPacks(const QString &dir = QStringLiteral("/usr/share/zirah/addons"));
    /** What it might have been, best first, from the lists of its letters. */
    QStringList suggest(const QString &word, int most = 6) const;
    /** The names of the lists a word in these letters is checked in ("English (UK)", "Deutsch"). */
    QStringList checkedIn(const QString &word) const;

    /** Words not worth checking: one letter, digits, all capitals (an
     *  abbreviation), a capital inside (camelCase, code), several scripts. */
    static bool worthChecking(const QString &word);

private:
    struct Loaded
    {
        QString code;   // the person's ("de_AT")
        QString name;   // "Deutsch"
        QChar::Script script;
        std::unique_ptr<WordList> list;
    };
    const std::vector<const Loaded *> listsFor(QChar::Script script) const;
    /** The lists of the word's letters that can judge it (alphabetHas). */
    const std::vector<const Loaded *> listsFor(const QString &word) const;
    bool own(const QString &word) const;

    QString m_dir;
    QStringList m_codes;
    QString m_english;
    std::vector<Loaded> m_loaded;
    bool m_arabicShared = false;     // Urdu, Pashto, Persian or Sindhi is the person's too
    QSet<QString> m_own, m_ownLower;
    QSet<QString> m_packs;
};

}   // namespace zirah::spell
