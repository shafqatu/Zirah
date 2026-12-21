#pragma once
// The safe reader's side of the protocol (src/common/pdfrender/wire.h): one
// request at a time from fd 3, answered on fd 3. Its requests:
//
//   a document (one per reader; Zirah Reader starts a reader per document)
//     open {pdf, password} · unlock {password} → {status, …layout}
//     render {page, scale, x, y, w, h, gray} → picture (cancellable)
//     words · links · annotations · formFields · text {page}
//     textIn {page, x, y, w, h} · search {from, to, text, matchCase, wholeWords} · textless
//     addAnnotation {page, spec, stamp} · changeAnnotation {page, id, spec} · removeAnnotation {page, id}
//     setField {page, field, value} → {before} · appearances {pages}
//     bytes → {pdf} · redact → {pdf} · describe → {text} · close
//   bytes in, bytes out (qpdfops.h): rotate · reorder · insert · straighten ·
//     extract · combine · assemble · addAppearances · finalize · withTextLayer · pageCount
//   Files' previews: preview {key, pdf?, page, fit "box"|"width", size} → {pages, locked, image?}
//     (the last document stays, by key; "need-bytes" when the key is new)
//   with --test-ops only: sleep {ms} · alloc {mb} · crash · stats
#include "popplerdoc.h"

#include <QByteArray>
#include <QCborMap>
#include <QList>

class Server
{
  public:
    Server(int fd, qint64 maxRequest, bool testOps);
    int run();

  private:
    bool readRequest(QCborMap *request);
    bool takeFrame(QByteArray *frame);
    void handle(const QCborMap &request);
    void dispatch(const QString &op, const QCborMap &args);
    void reply(const QCborValue &result);
    void replyPicture(const QImage &image, bool gray);
    void fail(const QString &code, const QString &detail = QString());
    void send(const QCborMap &message);
    bool checkCancel();
    static bool shouldAbort(const QVariant &closure);

    void renderPage(const QCborMap &args);
    QCborMap preview(const QCborMap &args);

    int m_fd;
    qint64 m_maxRequest;
    bool m_testOps;
    QByteArray m_in;
    QList<QByteArray> m_queued;   // requests that came in while a page was drawing
    qint64 m_id = 0;
    bool m_replied = false;
    bool m_cancelled = false;
    qint64 m_lastPoll = 0;
    PopplerDoc m_doc;
    // Files' previews: the last document asked about
    QString m_previewKey;
    std::unique_ptr<Poppler::Document> m_preview;
};
