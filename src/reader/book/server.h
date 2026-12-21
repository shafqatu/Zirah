#pragma once
// The safe book reader's side of the wire (src/common/pdfrender/wire.h, the
// same framing and CBOR as zirah-pdf-render): one request at a time from
// fd 3, answered on fd 3. Its requests:
//
//   a book (one per reader; Zirah Reader starts a reader per open book)
//     open {epub} → {status: ok|drm|not-epub|damaged, meta, chapters}
//     layout {w, h, em, css, bookCss, scroll} → {chapters: [pages], total, toc, heights?}
//     render {chapter, page, scale, x, y, w, h, bg} → picture (rgb32, exactly w × h)
//     words {chapter, page} · locate {chapter, char} · links {chapter, page}
//     search {text, max} · cover {w, h} → {image?} · close
//   the library (one reader for a whole scan)
//     scan {epub, w, h} → {status, meta, chapters, image?} and forgets the book
//   with --test-ops only: sleep {ms} · alloc {mb} · crash · stats
#include "bookdoc.h"

#include <QByteArray>
#include <QCborMap>
#include <QList>

class Server
{
  public:
    Server(int fd, qint64 maxRequest, bool testOps, BookDoc *doc);
    int run();

  private:
    bool readRequest(QCborMap *request);
    bool takeFrame(QByteArray *frame);
    void handle(const QCborMap &request);
    void dispatch(const QString &op, const QCborMap &args);
    void reply(const QCborValue &result);
    void replyPixels(const QByteArray &pixels, int w, int h);
    void fail(const QString &code, const QString &detail = QString());
    void send(const QCborMap &message);

    int m_fd;
    qint64 m_maxRequest;
    bool m_testOps;
    BookDoc *m_doc;
    QByteArray m_in;
    qint64 m_id = 0;
    bool m_replied = false;
};
