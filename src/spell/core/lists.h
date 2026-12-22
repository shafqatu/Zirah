#pragma once
// One language's word list, as the spelling service reads it: hunspell's
// (libhunspell-1.7.so.0) or, for Finnish, Voikko's (libvoikko.so.1). Both
// libraries are opened when a list is first needed, so the service starts
// without them: English's hunspell is in Zirah, Voikko comes with Finnish's
// pack. Not thread safe; the service asks from one thread.
#include <QString>
#include <QStringList>

#include <memory>

namespace zirah::spell
{

class WordList
{
public:
    virtual ~WordList() = default;
    /** True when the list knows the word (as written: "Paris" yes, "paris" no). */
    virtual bool knows(const QString &word) = 0;
    /** What it might have been, best first. */
    virtual QStringList suggest(const QString &word, int most) = 0;

    /** hunspell's list DIR/NAME.aff and .dic; nullptr when they or the library aren't there. */
    static std::unique_ptr<WordList> hunspell(const QString &dir, const QString &name);
    /** Voikko's Finnish; nullptr without libvoikko or voikko-fi. */
    static std::unique_ptr<WordList> voikko();
    /** True when Finnish's list is on this computer (without loading it). */
    static bool haveVoikko();
};

}   // namespace zirah::spell
