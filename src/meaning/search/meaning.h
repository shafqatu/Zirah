#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Search by meaning, inside zirah-search (docs/design.md, "Search by
// meaning"): reads the person's files once, quietly, through the model
// (embedder.h), and finds them again by what was meant.
//
// It never opens a file: the words are the ones search's sealed reader
// already took out, the pictures its small copies (360 points). It reads the
// newest first, only while the computer is charging and the person is away
// (both can be changed), and stops the moment they're back.
#include "away.h"
#include "embedder.h"
#include "index.h"
#include "passages.h"
#include "settings.h"
#include "store.h"
#include "topics.h"
#include "when.h"

#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

#include <functional>

namespace zirah::meaning
{
class Meaning : public QObject
{
    Q_OBJECT
  public:
    using Answer = std::function<void(const QJsonObject &)>;
    Meaning(Index *index, Settings *settings, Embedder *embedder, QObject *parent = nullptr);

    bool on() const { return m_settings->means(QStringLiteral("words")); }
    bool pictures() const { return on() && m_settings->means(QStringLiteral("pictures")); }

    /** Its switches changed (Control Panel): fetches, reads, or forgets everything */
    void settingsChanged();
    /** Search's index was opened (again): its tables are looked at */
    void indexOpened();
    void indexCloses();
    /** A pause, a call or a full-screen app began or ended */
    void hostChanged();
    bool reading() const { return m_work.busy || m_learning; }
    /** It can tell what this is like without reading it again */
    bool hasRead(const QString &path);
    /** Files came, changed or went */
    void filesChanged();
    /** Why search itself is holding still (a pause, a call, a full-screen app), and the battery: "" to go on */
    void setHost(const std::function<QString()> &why, const std::function<bool()> &onBattery);
    void readNow();
    QJsonObject status();

    // ---- asking. Each answers once, later.
    /** q: as search understood it; options: {limit, anyTime (the time said isn't a filter), marks (look for the closest sentences too)} */
    void find(const Query &q, const QJsonObject &options, const Answer &then);
    /** Why this file was found, for the words */
    void preview(const QString &path, const Query &q, const QJsonObject &options, const Answer &then);
    /** Files and pictures like this one, and then like these words too. thumb: its small copy when the index doesn't know it */
    void similar(const QString &path, const QString &words, const QJsonObject &options, const QByteArray &thumb, const QStringList &text, const Answer &then);
    /** A file's words for the professor, who was told he may read it: all of them, or the parts closest to the question */
    void read(const QString &path, const QString &question, int letters, const Answer &then);
    QJsonObject topic(const QString &id, bool album, int limit);
    QJsonObject albums();
    // The search box is open: the engine is started, and reading files steps aside (a picture
    // already being looked at can't be broken off, and a question would wait behind it)
    void warm() { if (on()) { m_lastAsked.start(); m_embedder->warm(); } }

    // Tests
    Store &store() { return m_store; }
    void readAllNow();

  signals:
    void changed();

  private:
    void pump();
    QString waitReason() const;
    void readNext();
    void embedBatch();
    void fileDone();
    void letGo(const QString &why);
    void learnTopics();
    void learnMore();
    void learned();
    void vectorOf(const QString &words, const std::function<void(const QString &why, const Vec &)> &then);
    void vectorsOf(const QString &words, const QString &more, const std::function<void(const QString &why, const Vec &, const Vec *with)> &then);
    QJsonObject shown(const Store::Hit &h, int closeness, const Query &q, const When &time);
    void mark(QJsonArray files, const Vec &to, const std::function<void(const QJsonArray &)> &then);
    // Why it can’t: the reading goes on by itself later, a question is asked again by hand
    static QString trouble(const QString &why, bool asked = false);

    Index *m_index;
    Settings *m_settings;
    Embedder *m_embedder;
    Store m_store;
    Away m_away;
    std::function<QString()> m_hostWhy;
    std::function<bool()> m_onBattery;
    TopicSpace m_space;
    bool m_learning = false;
    struct
    {
        QJsonArray items;
        QString key;
        QList<Vec> numbers;
    } m_learn;
    bool m_everything = false;     // "Read everything now"
    bool m_stopped = false;        // tests: no waiting for anyone

    // the file being read
    struct Work
    {
        Store::Waiting file;
        struct Bit
        {
            qint64 part;
            Passage place;
            QString text;
        };
        QList<Bit> bits;
        QList<Store::Read> read;
        qsizetype at = 0;
        bool busy = false;
    } m_work;
    QList<Store::Waiting> m_queue;
    QElapsedTimer m_lastAsked;      // since the last question, or the box was opened
    QTimer m_pump, m_unload;
    quint64 m_generation = 0;      // an answer for a file that was let go of is passed over
    QString m_lastTrouble;
    int m_failures = 0;
    // how fast it goes, for "Done by tomorrow morning"
    QElapsedTimer m_session;
    qint64 m_readingMs = 0;
    int m_readFiles = 0;
    QHash<QString, Vec> m_asked;   // the last questions' numbers, in memory only
    QStringList m_askedOrder;
    Store::Counts m_counts;
    qint64 m_countsAt = 0;
};
}
