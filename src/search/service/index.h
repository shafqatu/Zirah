#pragma once
// Search's index: one SQLite file in the person's home on the encrypted disk
// (~/.local/share/zirah/search/index.db, readable by them alone), with
// SQLite's full-text search (FTS5):
//
//   files    every file found: path, name, folder, kind, size, when changed,
//            and whether its words have been read (done: 0 waiting, 1 read,
//            2 couldn't be read, 3 names only)
//   names    the files' names, in trigrams, so part of a name finds it
//            ("dget" finds Budget 2027.xlsx)
//   parts    a file's parts: a PDF's pages, a deck's slides, a book's chapters
//   body     each part's words (unicode61, accents folded), for "Inside files"
//   recent   recent files, apps and settings, kept as long as the person chose
//   work     how much processor time search took, hour by hour (the chart)
//   kv       the index's own notes (version, when the first look finished)
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

struct sqlite3;
struct sqlite3_stmt;

struct Query
{
    QString text;           // as typed
    QStringList words;      // the words left after filters
    QString name;           // name:"…" (by name only)
    QStringList kinds;      // kind:pdf (filters, from kinds.h's filter words, plus "folder")
    int year = 0;           // year:2025
    QString in;             // in:Documents
    qint64 after = 0, before = 0;   // after:1 Mar, before:2026-01-01 (seconds since 1970)
    QJsonArray chips;       // the filters as the box shows them ({kind, label, text})
    bool empty() const { return words.isEmpty() && name.isEmpty(); }
};

class Index
{
  public:
    ~Index();
    bool open(const QString &path, QString *error = nullptr);
    void close();
    bool isOpen() const { return m_db != nullptr; }
    /** Something in the file isn't what SQLite wrote (a disk's fault, a crash): it's made again from the files */
    bool damaged() const;
    /** The open file, for search by meaning's tables beside these (src/meaning/core/store.h) */
    sqlite3 *db() const { return m_db; }
    QString path() const { return m_path; }

    void begin();
    void commit();

    struct Known
    {
        qint64 id = 0, size = 0, mtime = 0;
        int done = 0;
    };
    /** Every file under `folder` (or everything, for an empty folder) */
    QHash<QString, Known> known(const QString &folder = {});
    qint64 put(const QString &path, qint64 size, qint64 mtime, int done, bool folder = false);
    void remove(qint64 id);
    void removeUnder(const QString &folder);
    /** Everything kept about these files and folders goes, from the disk too (travel mode, src/travel) */
    void forget(const QStringList &paths);
    /** What was deleted is gone from the files on the disk: no old pages, nothing in the write-ahead log */
    void clean();
    /** Files whose words wait to be read, newest first */
    struct Pending
    {
        qint64 id;
        QString path;
        QString reader;
    };
    QList<Pending> pending(int limit);
    int pendingCount();
    /** The sealed reader's answer for a file (extract.h): its words, title, details, picture */
    void store(qint64 id, const QJsonObject &result, const QString &thumbPath);
    void setDone(qint64 id, int done);

    QJsonObject search(const Query &q, int limit, bool inside);
    QJsonObject preview(const QString &path, const QStringList &words);
    /** A file by its number, as search() gives it (with title, thumb, meta and group); {} when the filters of `q` leave it out */
    QJsonObject file(qint64 id, const Query &q = {});
    qint64 idOf(const QString &path);
    /** These words are nowhere in the file or its name */
    QStringList missing(qint64 id, const QStringList &words);
    /** The closest word the index knows, when `word` finds nothing ("forcast" → "forecast") */
    QString suggest(const QString &word);

    struct Counts
    {
        int files = 0, read = 0, waiting = 0, failed = 0;
        QJsonObject groups;     // group → {files, read, bytes}
        QJsonArray folders;     // the home folder's own folders: {name, files, bytes, group}
    };
    Counts counts();
    qint64 lastChange();

    void noteUsed(const QString &kind, const QString &key, const QString &title, const QString &detail, qint64 at);
    QJsonArray recent(const QString &kind, int limit, qint64 since);
    void clearRecent();
    void prune(qint64 olderThan);

    void addWork(qint64 hour, qint64 cpuMs, int files);
    QJsonArray work(qint64 fromHour, int hours);

    QString kv(const QString &key);
    void setKv(const QString &key, const QString &value);

    static QJsonObject fileJson(const QString &path, const QString &name, const QString &folder, const QString &kindLabel,
                                const QString &filter, qint64 size, qint64 mtime);

  private:
    bool exec(const char *sql);
    sqlite3_stmt *prepare(const char *sql);
    sqlite3 *m_db = nullptr;
    bool m_again = false;   // open() is making a damaged index again
    QString m_path;
};
