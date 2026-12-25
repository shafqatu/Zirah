#pragma once
// One file downloaded whole, the way a broken-off download carries on: an
// add-on's .xz, an add-on's piece list (docs/design.md, "Smaller updates").
//   - It goes into DEST.part, which stays when the download stops. The next
//     start (after a restart too) reads what is there again for its SHA-256
//     so far, and asks only for the rest (Range: bytes=N-).
//   - A try that breaks off (the connection closes, over HTTP/2 or not; the
//     body comes short; the server answers 5xx or nothing for a minute) is
//     tried again by itself, from where it stopped: at once when the try got
//     further than any before, else after 2 s, 5 s, 15 s, 30 s and 60 s. After
//     that many tries in a row that got nowhere it gives up: "unreachable"
//     when nothing ever came and the server couldn't be reached, else
//     "brokeOff". The address is asked each try (GitHub sends a download on
//     to a signed address that lasts 5 minutes).
//   - A server that answers a range with the whole file (200) is read from
//     the start again.
//   - Never more than the size given (from the add-on's signed .json; a
//     larger file on the server isn't downloaded), and at the end the whole
//     file against its SHA-256 (from the doubly signed SHA256SUMS). A file carried on from an earlier try that doesn't check
//     out is downloaded once more from the start; then it is DEST.
//
// finished(result): "" (DEST is there and checks out), "brokeOff",
// "unreachable", "mismatch" (it didn't check out, nor did a second download
// from the start), "space" (the disk is full), "local" (DEST.part can't be
// written).
#include <QByteArray>
#include <QCryptographicHash>
#include <QFile>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

class FileFetch : public QObject
{
    Q_OBJECT
public:
    // SIZE: the file's size when it is known from a signed list (-1: not known)
    FileFetch(QNetworkAccessManager *net, const QUrl &url, const QString &dest, const QString &sha256Hex, qint64 size = -1,
              QObject *parent = nullptr);
    ~FileFetch() override;

    // The waits after tries that brought nothing (ms); the last one's number is how many there are (tests)
    void setWaits(const QList<int> &ms) { m_waits = ms; }
    void start();
    // Stops; DEST.part stays for the next start()
    void stop();

    bool running() const { return m_running; }
    qint64 have() const { return m_have; }         // bytes in DEST.part
    qint64 size() const { return m_size; }         // the whole file's (-1 until known)
    qint64 fetched() const { return m_fetched; }   // downloaded by this job, every try
    int tries() const { return m_tries; }          // requests sent
    QString dest() const { return m_dest; }

signals:
    void progress();
    void finished(const QString &result);

private:
    void rehash(int gen);
    void request();
    void readReply(QNetworkReply *reply);
    void replyDone(QNetworkReply *reply);
    void tryAgain(bool progressed, bool connection);
    bool fromStart();
    void complete();
    void finish(const QString &result);

    QNetworkAccessManager *m_net;
    QUrl m_url;
    QString m_dest, m_part;
    QByteArray m_want;              // SHA-256, raw
    qint64 m_expected = -1;         // from the signed list
    QFile m_file;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
    qint64 m_have = 0, m_size = -1, m_fetched = 0;
    QNetworkReply *m_reply = nullptr;
    // This try
    int m_status = 0;
    bool m_taking = false;          // its body goes into DEST.part
    bool m_odd = false;             // more than the file, or not where it was asked
    qint64 m_rangeTotal = -1;       // 416's "bytes */TOTAL"
    QString m_writeTrouble;         // space, local
    // All tries
    bool m_running = false;
    bool m_carried = false;         // some of DEST.part came before this try
    bool m_again = false;           // downloaded once more from the start (after a mismatch)
    bool m_everGot = false;
    qint64 m_best = 0;              // the furthest DEST.part got
    int m_failures = 0, m_tries = 0, m_gen = 0;
    QList<int> m_waits{2000, 5000, 15000, 30000, 60000};
    QTimer m_wait;
};
