#pragma once
// Smaller updates (docs/design.md, "Smaller updates"): one file of an update
// (/usr's image, the start file, an add-on) put together in a folder on the
// data partition from
//   - the pieces this computer already has: each 4 KiB piece of the new file
//     is looked up, by its fingerprint, in the files given as sources (both
//     copies of Zirah, the start files on the ESP, the add-on's earlier
//     versions), and copied from there;
//   - byte ranges of the plain file on the update server for the rest (one
//     range per request, as GitHub answers them; a few at once).
// Every piece is checked against the piece list (scripts/pieces.py, itself
// checked by the caller against the doubly signed SHA256SUMS) as it arrives,
// and the whole file against its SHA-256 at the end. What's done is kept
// (NAME.state beside the file), so a download that breaks off, or a restart,
// carries on where it stopped.
//
// Results (finished()): "" when the file is complete and checks out;
// "mismatch" (pieces that didn't check out, twice: the caller downloads the
// whole update instead), "noRanges" (the server sent the whole file for a
// range; never with setWholeAllowed: then the file is taken whole as it
// comes), "brokeOff", "unreachable", "space", "local" (the folder can't be
// written).
#include <QByteArray>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>

#include <atomic>
#include <deque>
#include <thread>

class QNetworkReply;

class PieceJob : public QObject
{
    Q_OBJECT
public:
    // A file or partition whose 4 KiB pieces may be reused; kind 'a' (this
    // copy, or the version running) or 'b' (the second copy, or an older one)
    struct Source {
        QString path;
        qint64 length = -1;   // bytes to look at (-1: all of it)
        char kind = 'a';
    };

    PieceJob(QNetworkAccessManager *net, const QString &dir, const QString &name, const QString &url, QObject *parent = nullptr);
    ~PieceJob() override;

    // The piece list (DIR/NAME.pieces); false when it isn't one, or its
    // SHA-256 of the whole file isn't sha256Hex (from SHA256SUMS)
    bool load(const QString &sha256Hex);
    void setSources(const QList<Source> &sources) { m_sources = sources; }
    // A server that answers a byte range with the whole file: read it whole
    // (one request, each piece still checked) instead of giving up
    void setWholeAllowed(bool on) { m_wholeAllowed = on; }
    // Compares with the sources (once), then downloads what's missing
    void start();
    // Stops downloading; what's done is kept for the next start()
    void stop();

    QString name() const { return m_name; }
    QString path() const;
    QString aux(const char *ext) const;   // DIR/lists/NAME.pieces, .state, .meta
    qint64 size() const { return m_size; }
    qint64 total() const { return m_total; }
    bool running() const { return m_running; }
    QString phase() const { return m_phase; }        // comparing, downloading, checking, done
    int comparePct() const;
    // Bytes: from this copy, from the second copy, downloaded so far, and the
    // whole download (what came plus what's still to come)
    qint64 fromThis() const { return m_bytesA; }
    qint64 fromSecond() const { return m_bytesB; }
    qint64 fetched() const { return m_fetched; }
    qint64 toDownload() const { return m_fetched + m_remaining; }
    // The file in CELLS squares, a letter each: a (this copy), b (the second
    // copy), d (downloaded), n (still to come); a square is d or n when any
    // of its pieces was downloaded or is still to come
    QByteArray map(int cells) const;

signals:
    void changed();
    void finished(const QString &result);

private:
    struct Run {
        qint64 first = 0;      // piece
        qint64 count = 0;
        bool second = false;   // already sent again once after a piece didn't check out
    };
    struct Request {
        QNetworkReply *reply = nullptr;
        Run run;
        qint64 next = 0;       // next piece expected in the body
        QByteArray buf;
        bool bad = false;
        bool progressed = false;
        QUrl asked;            // where it was sent: the download's address or a signed one
    };

    qint64 pieceLen(qint64 i) const;
    QByteArray fingerprint(qint64 i) const { return m_list.mid(56 + i * 16, 16); }
    void compare();
    void compared();
    void planRuns();
    void pump();
    void startRequest(Run run);
    void readReply(Request *r, bool last);
    void replyDone(QNetworkReply *reply);
    void verifyAll();
    void verified(bool whole, const QList<qint64> &bad);
    void saveState();
    void finish(const QString &result);
    QUrl target() const;

    QNetworkAccessManager *m_net;
    QString m_dir, m_name;
    QUrl m_url, m_resolved;
    bool m_resolving = false;
    QList<Source> m_sources;
    QByteArray m_list;            // the piece list as read
    QByteArray m_sha;             // the whole file's SHA-256 (raw)
    qint64 m_size = 0, m_total = 0, m_pieces = 0;   // (the part listed; the whole file: zeros after it)
    int m_head = 64;
    QByteArray m_state;           // one per piece: 0, 'a', 'b', 'd'
    bool m_compared = false;
    int m_verifyRounds = 0;
    bool m_running = false;
    QString m_phase;
    int m_fd = -1;
    std::deque<Run> m_queue;
    QList<Request *> m_active;
    int m_failures = 0;           // requests in a row that brought nothing
    bool m_wholeAllowed = false;
    bool m_whole = false;         // the server sends the whole file: one request at a time, from the start
    qint64 m_bytesA = 0, m_bytesB = 0, m_fetched = 0, m_remaining = 0;
    QTimer m_saveTimer;
    std::thread m_worker;
    std::atomic<bool> m_cancel{false};
    int m_gen = 0;                // each start() and stop(): a thread's late answer for an earlier one is dropped
    std::atomic<qint64> m_scanned{0};
    qint64 m_scanTotal = 0;
};
