#pragma once
// A dictionary in dictd's file format, read directly (no dictionary server):
// NAME.index (one line per headword: the word, then where its text starts and
// how long it is, both in dictd's base-64 numbers) and NAME.dict.dz (the text,
// compressed with dictzip: gzip in chunks that can each be unpacked alone, so
// one entry is read without unpacking the whole file) or NAME.dict.
//
// Used for GCIDE (Webster's 1913 and additions, in the image) and FreeDict's
// language dictionaries (add-ons). The index is read into memory and sorted
// by its own folded keys (lower case, letters, digits and spaces only), since
// dictd's files are sorted by whichever locale built them.
#include <QByteArray>
#include <QFile>
#include <QList>
#include <QString>
#include <QStringList>

#include <memory>
#include <string>
#include <vector>

namespace dict
{

/** A dictzip (or plain gzip, or uncompressed) file, read by offset. */
class DictText
{
public:
    bool open(const QString &path);
    bool isOpen() const { return m_file.isOpen() || !m_whole.isEmpty(); }
    /** The bytes at offset..offset+length of the uncompressed text. */
    QByteArray read(qint64 offset, qint64 length);

private:
    QByteArray chunk(int i);

    QFile m_file;
    bool m_chunked = false;
    qint64 m_chunkLength = 0;
    std::vector<qint64> m_chunkStart;   // where each compressed chunk starts in the file
    std::vector<int> m_chunkSize;       // and how long it is
    QByteArray m_whole;                 // a file that isn't dictzip: all of it, unpacked
    // The last few chunks unpacked (entries next to each other share them)
    struct Cached { int index; QByteArray data; };
    std::vector<Cached> m_cache;
};

/** Fold a word for comparing: lower case, letters, digits and single spaces;
    Arabic-script letters as Zirah's search folds them (textfold.h). */
std::string foldKey(const QString &word);
/** A file's bytes, unpacked if it's gzipped */
QByteArray readFile(const QString &path);

class Dictd
{
public:
    struct Hit {
        QString headword;
        qint64 offset = 0;
        qint64 length = 0;
    };

    /** base: the path without .index / .dict.dz */
    bool open(const QString &base);
    bool isOpen() const { return m_open; }
    QString base() const { return m_base; }
    /** 00-database-short: the dictionary's own name for itself */
    QString shortName();
    int count() const { return int(m_entries.size()); }

    /** Every headword that folds to the same key as word */
    QList<Hit> find(const QString &word) const;
    /** Headwords starting with prefix (folded), in order, at most limit */
    QStringList startingWith(const QString &prefix, int limit) const;
    /** An entry's text */
    QString text(const Hit &hit);
    /** All entries for word, their texts one after another (each once) */
    QStringList texts(const QString &word);

private:
    struct Entry {
        std::string key;
        quint32 line;   // where the index line starts in m_index
    };
    Hit hitAt(const Entry &e) const;
    std::vector<Entry>::const_iterator lowerBound(const std::string &key) const;

    bool m_open = false;
    QString m_base;
    QByteArray m_index;
    std::vector<Entry> m_entries;
    std::unique_ptr<DictText> m_text;
};

}   // namespace dict
