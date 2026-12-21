#pragma once
// The open document inside the safe reader: Poppler reads, draws and edits
// it (annotations, form fields), as Zirah Reader's PdfDocument did in its own
// process before (src/reader/pdfdocument.cpp keeps undo, caches and signals and
// asks for these through the reader's requests, server.cpp).
//
// Coordinates are fractions of the page (0–1, from the top left), so they fit
// any zoom. Results are CBOR, as they go back to Zirah Reader.
#include <QByteArray>
#include <QCborArray>
#include <QCborMap>
#include <QImage>
#include <QRectF>
#include <QString>
#include <QVariantMap>

#include <memory>
#include <poppler-qt6.h>

namespace Poppler { class Annotation; }

class PopplerDoc
{
  public:
    /** "ok", "password" (locked: unlock() next) or "error" (not a PDF Poppler can read) */
    QString open(const QByteArray &pdf, const QByteArray &password);
    QString unlock(const QByteArray &password);
    void close();
    bool isOpen() const { return m_doc && !m_doc->isLocked(); }
    int pageCount() const { return isOpen() ? m_doc->numPages() : 0; }

    /** pages: [[w, h, label]] in points; outline: [{title, level, page, top}]; forms, encrypted, signed */
    QCborMap layout() const;
    /**
     * A w × h slice of a page drawn at `scale` pixels per point, from (x, y)
     * in those pixels: exactly w × h, rgb32 or gray8. Null with error set
     * ("too-big", "no-page", "cancelled", "failed").
     */
    QImage render(int page, double scale, int x, int y, int w, int h, bool gray, Poppler::Page::ShouldAbortQueryFunc abort,
                  const QVariant &closure, QString *error) const;
    /** The same for any page (Files' previews) */
    static QImage draw(Poppler::Page *page, double scale, int x, int y, int w, int h, bool gray, Poppler::Page::ShouldAbortQueryFunc abort,
                       const QVariant &closure, QString *error);
    /** [[text, x, y, w, h, spaceAfter]] */
    QCborArray words(int page) const;
    /** [{x, y, w, h, kind "page" (page, top) or "url" (url)}] */
    QCborArray links(int page) const;
    /** The annotations Zirah Reader shows (not links, form widgets or hidden ones), as specs */
    QCborArray annotations(int page) const;
    QString text(int page) const;
    QString textIn(int page, const QRectF &fractions) const;
    /** Matches of text on pages from..to: [[page, x, y, w, h]] */
    QCborArray search(int from, int to, const QString &text, bool matchCase, bool wholeWords) const;
    /** Pages with no text at all (pictures of pages) */
    QCborArray textless() const;

    bool addAnnotation(int page, const QVariantMap &spec, const QImage &stamp);
    bool changeAnnotation(int page, const QString &id, const QVariantMap &spec);
    bool removeAnnotation(int page, const QString &id);

    QCborArray formFields(int page) const;
    /** Set a field; the value it had before, or undefined when there's no such (writable) field */
    QCborValue setField(int page, int fieldId, const QCborValue &value);

    /** Draw pages (tiny) so free-text boxes get the appearance Poppler makes when drawing them */
    void drawAppearances(const QList<int> &pages);
    /** The document's bytes with every change (Poppler's PDFConverter) */
    QByteArray bytes() const;
    /** Redaction: each page with boxes becomes a picture of itself with the boxes black (qpdfops). */
    QByteArray redacted(QString *code, QString *detail, int *failedPage);
    /** For tests (zirah-reader --info): what the document holds, as text */
    QString describe() const;

  private:
    void prepare();
    void ensureNames();
    std::unique_ptr<Poppler::Annotation> findAnnot(Poppler::Page *page, const QString &id) const;
    QCborMap specOf(Poppler::Annotation *a, int page) const;
    std::unique_ptr<Poppler::Annotation> create(const QVariantMap &spec, const QImage &stamp) const;
    void applySpec(Poppler::Annotation *a, const QVariantMap &spec) const;

    std::unique_ptr<Poppler::Document> m_doc;
    QByteArray m_bytes;
    QByteArray m_password;
};
