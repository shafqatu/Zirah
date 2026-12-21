#pragma once
// "Words I added": one list for Zirah's apps, Zirah Office and Firefox.
//
//   ~/.config/zirah/spelling/words     word<TAB>app<TAB>when (ISO 8601), one a line
//   ~/.config/zirah/spelling/removed   words taken out in Control Panel, one a line
//
// Office's own list (its profile's user/wordbook/standard.dic) and each
// Firefox profile's persdict.dat are kept in step: a word added there comes
// here (as Office's or Firefox's), a word added here goes there. A word taken
// out in Control Panel is taken out of theirs too and remembered as removed,
// so a copy of Office or Firefox that still had it open doesn't bring it back;
// one taken out only in their own settings comes back from here.
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace zirah::spell
{

class OwnWords
{
public:
    struct Entry
    {
        QString word;
        QString app;      // "Notes", "Office", "Firefox"…
        QDateTime when;
    };

    /** dir: ~/.config/zirah/spelling; home: the person's home (Office's and Firefox's lists). */
    OwnWords(const QString &dir, const QString &home);

    void load();
    QList<Entry> entries() const { return m_entries; }
    QStringList words() const;
    bool has(const QString &word) const;
    /** False when it's there already (or empty, or not one word). */
    bool add(const QString &word, const QString &app);
    bool remove(const QString &word);

    /** Office's and Firefox's lists, both ways (see above). True when ours changed. */
    bool sync();
    /** Their files and folders, to watch. */
    QStringList watched() const;

    /** Office's standard.dic and each Firefox profile's persdict.dat that can be written. */
    QStringList foreignLists() const;

private:
    void save() const;
    void saveRemoved() const;
    static QStringList readList(const QString &path);
    static bool writeList(const QString &path, const QStringList &words);

    QString m_dir, m_home;
    QList<Entry> m_entries;
    QStringList m_removed;
};

}   // namespace zirah::spell
