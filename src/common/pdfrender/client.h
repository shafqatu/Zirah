#pragma once
// The client of Zirah's safe PDF reader (zirah-pdf-render, src/reader/render).
// Zirah Reader and Files never parse a PDF themselves: they start a reader with
// a socket as its fd 3 and nothing else, send it the document's bytes and ask
// it for pages, text, annotations, forms and changed bytes (wire.h has the
// protocol). The reader seals itself (seccomp, Landlock, limits; AppArmor's
// zirah-pdf-render profile) before it reads a PDF, so a PDF that takes it
// over finds no files, no network and no programs to run.
//
// A Client is one reader process. It is thread-safe: calls take turns, as
// Poppler's renders and edits did. A call that runs too long kills the
// reader; a reader that dies, or answers something it shouldn't, is gone
// until ensure() starts another. Never fall back to parsing in-process.
//
// Replies are untrusted: Reader and imageFrom() check every field, and a
// reply that fails a check means kill() (the reader is broken or hostile).
#include "wire.h"

#include <QCborArray>
#include <QCborMap>
#include <QCborValue>
#include <QImage>
#include <QMutex>
#include <QString>

#include <atomic>
#include <functional>

namespace pdfrender
{
constexpr int kOpenTimeout = 30000;       // open, render, text, annotations, forms
constexpr int kReshapeTimeout = 120000;   // whole-document work: bytes, pages, redaction, finalizing
constexpr qint64 kSmallReply = qint64(64) << 20;
constexpr qint64 kPdfReply = kMaxPdfBytes + (1 << 20);

struct Reply
{
    bool ok = false;
    QCborValue result;   // ok: what the reader answered (check it)
    QString error;       // not ok: the reader's code ("not-pdf", "password", …) or the client's:
                         // "timeout", "died" (during this request), "protocol" (an answer that
                         // isn't one), "gone" (it had died before this request), "not-running"
    QString detail;      // not ok: the reader's words (length-capped, control characters removed)
    bool died = false;   // the reader is gone (crashed, killed, timed out, broke the protocol)
    bool cancelled = false;
};

class Client
{
  public:
    Client();
    ~Client();
    Client(const Client &) = delete;
    Client &operator=(const Client &) = delete;

    /**
     * A reader that can hold a document of this many bytes: starts one, or
     * starts a new one if it died (even while idle) or its memory limit is too
     * small (only call this before sending a document anew: a new reader
     * knows nothing).
     */
    bool ensure(qint64 documentBytes = 0);
    bool alive() const;
    /** Close the socket (the reader then ends by itself) and reap it. */
    void stop();
    /** Kill it now: an answer failed its checks, or a test. Calls the death callback. */
    void kill(const QString &why);

    /**
     * One request; waits for the reply up to timeoutMs, then kills the reader.
     * maxReply: the longest reply accepted (a longer one kills the reader).
     * cancel: checked while waiting; when it turns true the reader is asked
     * to stop drawing, and answers "cancelled".
     */
    Reply call(const QString &op, QCborMap args = {}, int timeoutMs = kOpenTimeout, qint64 maxReply = kSmallReply,
               const std::atomic<bool> *cancel = nullptr);

    /**
     * A page drawn: "render" with args {page, scale, x, y, w, h, gray}; the
     * picture must come back exactly w × h (rgb32, or gray8), read straight
     * into *picture. Anything else kills the reader (a "protocol" death).
     */
    Reply render(const QCborMap &args, int w, int h, bool gray, QImage *picture, const std::atomic<bool> *cancel = nullptr,
                 int timeoutMs = kOpenTimeout);

    /** Called (on the thread that noticed) once each time a reader dies, with that reader's generation. */
    void setOnDeath(std::function<void(int generation)> callback);
    /** Counts readers started, so a caller can tell a new one from the old. */
    int generation() const;
    /** The reader's process id, or -1 (for tests). */
    qint64 pid() const;
    /** For tests: start readers with their test requests (sleep, alloc, stats, crash). */
    void setTestOps(bool on);

    /** The reader's program: $ZIRAH_PDF_RENDER, /usr/libexec/zirah-pdf-render, or the build tree's. */
    static QString program();
    /**
     * Another safe reader that speaks the same wire (Zirah Reader's book
     * reader, /usr/libexec/zirah-reader-book): started instead of program()
     * from the next ensure() on. Empty: program() again.
     */
    void setProgram(const QString &path);
    /** What a document says when its reader died. */
    static QString diedMessage();

  private:
    struct Picture
    {
        int w, h;
        bool gray;
        QImage image;
    };
    Reply exchange(const QString &op, QCborMap args, int timeoutMs, qint64 maxReply, const std::atomic<bool> *cancel, Picture *picture);
    bool startLocked(qint64 limitMB);
    bool goneLocked();
    void dieLocked(const QString &why, bool killIt);

    mutable QMutex m_mutex;   // held for a whole call; what's below it is read without it
    int m_fd = -1;
    std::atomic<qint64> m_pid{-1};
    std::atomic<bool> m_alive{false};
    std::atomic<int> m_generation{0};
    quint64 m_nextId = 0;
    qint64 m_limitMB = 0;
    bool m_testOps = false;
    QString m_why;
    QString m_program;   // setProgram(); empty: program()
    std::function<void(int)> m_onDeath;
};

/** Reads one map from a reply, checking each field; ok() is false once any check failed. */
class Reader
{
  public:
    explicit Reader(const QCborValue &value);
    explicit Reader(const QCborMap &map) : m_map(map) {}
    bool ok() const { return m_ok; }
    void fail() { m_ok = false; }
    bool has(const char *key) const;
    const QCborMap &map() const { return m_map; }

    // Missing or wrong: fails, unless optional (then the fallback, and still ok)
    qint64 integer(const char *key, qint64 lo, qint64 hi, qint64 fallback = 0, bool optional = false);
    double real(const char *key, double lo, double hi, double fallback = 0, bool optional = false);
    bool boolean(const char *key, bool fallback = false, bool optional = false);
    QString text(const char *key, int maxLength, bool optional = false);
    QByteArray bytes(const char *key, qint64 maxLength, bool optional = false);
    QCborArray array(const char *key, qsizetype maxItems, bool optional = false);
    QCborMap object(const char *key, bool optional = false);

    // The same checks on a bare value (an array's item)
    static bool integerOf(const QCborValue &v, qint64 lo, qint64 hi, qint64 *out);
    static bool realOf(const QCborValue &v, double lo, double hi, double *out);
    static bool textOf(const QCborValue &v, int maxLength, QString *out);

  private:
    QCborMap m_map;
    bool m_ok = true;
};

/**
 * A picture from a reply. exact: it must be w × h; otherwise at most w × h.
 * Null when anything about it is wrong (size, format, byte count). rgb32
 * pictures come back opaque whatever the reader put in the alpha byte.
 */
QImage imageFrom(const QCborValue &value, int w, int h, bool exact, bool gray = false);
/** A picture for a request: { w, h, format "rgb32", pixels }. */
QCborMap imageMap(const QImage &image);
/** Text from the reader for people to read: length-capped, no control characters but newlines and tabs. */
QString cleanText(const QString &text, int maxLength);
}
