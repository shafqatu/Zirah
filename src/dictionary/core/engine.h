#pragma once
// Zirah Dictionary's words, from the files on this computer: WordNet 3.0
// (meanings, examples, similar words, opposites, word families) and GCIDE
// (Webster's 1913 with additions: older meanings, syllables, origins), both
// in the image under /usr/share/zirah/dictionary; FreeDict's language
// dictionaries come as add-ons into its freedict/ folder, and Zirah's own
// Urdu, Pashto and English are in the image under ur-ps/. Nothing here goes
// online (Wiktionary is asked by zirah-dictionary-fetch, behind its walls).
//
// ZIRAH_DICTIONARY_DATA=DIR reads another folder (tests).
#include "dictd.h"
#include "wordnet.h"

#include <QHash>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

namespace dict
{

class Engine
{
public:
    explicit Engine(const QString &root = defaultRoot());
    static QString defaultRoot();

    bool hasWordNet() const { return m_wordnet.isOpen(); }
    bool hasGcide() const { return m_gcide.isOpen(); }

    /** The word list beside the entry: [{word, pos, from}] in order, at most limit.
        pos: "noun, verb"; from: "wordnet" or "gcide" (only in Webster's) */
    QVariantList list(const QString &prefix, int limit = 200);
    /** Everything about a word (see engine.cpp for the fields) */
    QVariantMap entry(const QString &word);
    /** The shell's card: the first meanings, short */
    QVariantMap card(const QString &word);
    /** Words a mistyped word might have been */
    QStringList suggestions(const QString &word, int limit = 8);

    /** The language dictionaries on this computer: [{id, from, to, name, title, three?}];
        Zirah's Urdu, Pashto and English first, as one ("zirah-three") */
    QVariantList languages();
    QVariantList listIn(const QString &id, const QString &prefix, int limit = 200);
    QVariantMap entryIn(const QString &id, const QString &word);
    /** Urdu, Pashto and English together (engine.cpp has the fields) */
    QVariantList listThree(const QString &prefix, int limit = 200);
    QVariantMap entryThree(const QString &word);
    static bool isArabicScript(const QString &word);

    /** English name of an ISO 639-3 code (FreeDict's file names) */
    static QString languageName(const QString &code);

private:
    Dictd *freedict(const QString &id);
    QVariantMap zirahPair(const QString &id, const QString &word);
    /** The headwords a form or other spelling belongs under (ur-ps/zirah-CODE.forms.gz) */
    QStringList formsOf(const QString &code, const QString &word);

    QString m_root;
    WordNet m_wordnet;
    Dictd m_gcide;
    QHash<QString, std::shared_ptr<Dictd>> m_freedict;
    QHash<QString, QHash<QByteArray, QStringList>> m_forms;   // folded form → headwords
};

}   // namespace dict
