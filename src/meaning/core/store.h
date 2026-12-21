#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// What search by meaning knows, inside search's own index (index.db, in the
// person's home on the encrypted disk, readable by them alone):
//
//   meaning  one row for each passage of a file (which part of it, where it
//            starts, how long) or for a picture, with its 256 numbers
//   meant    one row for each file: whether its words and its picture have
//            been read (0 waiting, 1 read, 2 couldn't), and the topic it's
//            closest to (topics.h), with its place on the map
//   albums   the albums a picture belongs in, and how closely
//
// The numbers say nothing by themselves, but words can be compared with them,
// so they go exactly when the file's words go: triggers on search's own
// tables delete them with the file, its parts, or a change to it, whoever
// deletes those. Nothing is left to forget separately.
#include "topics.h"
#include "vectors.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>

struct sqlite3;
struct sqlite3_stmt;

namespace zirah::meaning
{
class Store
{
  public:
    ~Store();
    /** Makes its tables in search's open index; `version` names the model: another one's numbers are thrown away */
    bool open(sqlite3 *db, const QString &version);
    bool isOpen() const { return m_db != nullptr; }
    void close();
    /** All of it goes, tables too (search by meaning turned off) */
    void forgetAll();
    static void drop(sqlite3 *db);

    /** What's still to read, newest first; `pictures`: only those with their small copy (search's previews) */
    struct Waiting
    {
        qint64 file = 0;
        QString path, name, title, thumb;
        bool words = false, picture = false;
    };
    QList<Waiting> waiting(bool pictures, int limit);
    struct Part
    {
        qint64 id = 0;
        int n = 0;
        QString text;
    };
    QList<Part> partsOf(qint64 file);
    QString partText(qint64 part, int *n = nullptr);

    struct Read
    {
        qint64 part;
        int at, length;
        Vec numbers;
    };
    void putWords(qint64 file, const QList<Read> &passages, const TopicSpace &space);
    void putPicture(qint64 file, const Vec &numbers, const TopicSpace &space);
    void couldnt(qint64 file, bool picture);
    /** Pictures turned off again: their numbers go, the words' stay */
    void forgetPictures();
    /** The fixed lists changed (topics.h): every file finds its topic again from its numbers */
    void sortAgain(const TopicSpace &space);

    struct Hit
    {
        qint64 file = 0, part = 0;
        int at = 0, length = 0;
        bool picture = false;
        float close = 0;
    };
    /** The closest passage or picture of each file, closest first */
    QList<Hit> closest(const Vec &to, bool pictures, int limit);
    /** A file's own passages, closest first */
    QList<Hit> within(qint64 file, const Vec &to);
    /** A file's own direction: its picture, or its passages together; false when it isn't read */
    bool numbersOf(qint64 file, bool picture, Vec *out);

    struct Counts
    {
        int files = 0, read = 0;             // files there are to read, and read
        int words = 0, pictures = 0;         // read, by kind
        int passages = 0;
        QJsonArray years;                    // [{year (0: older), files, read}], newest first
        QJsonArray topics;                   // [{id, label, colour, x, y, files, dots: [[x, y]…], coming: [[x, y]…]}]
    };
    Counts counts(bool pictures);
    /** Files of a topic or album, closest to it first: ids */
    QList<qint64> inTopic(const QString &id, bool album, int limit, int *total = nullptr);
    QJsonArray albums(int covers);           // [{id, label, files, covers: [thumb…]}]
    /** Bytes these tables take */
    qint64 bytes();
    /** Not asked anything for a while: give the memory back */
    void unload();
    bool damaged() const { return m_damaged; }

  private:
    bool exec(const char *sql);
    sqlite3_stmt *prepare(const char *sql);
    bool step(sqlite3_stmt *s);
    void run(sqlite3_stmt *s);
    void load();
    void place(qint64 file, const Vec &v, bool picture, const TopicSpace &space);
    static void touched(void *self, int, const char *, const char *table, long long);

    sqlite3 *m_db = nullptr;
    bool m_damaged = false;
    // All the numbers side by side, for searching: read in when first asked
    struct Row
    {
        qint64 file, part;
        int at, length;
    };
    QList<Row> m_words, m_pictures;
    QByteArray m_wordNumbers, m_pictureNumbers;
    bool m_loaded = false, m_stale = true;
};
}
