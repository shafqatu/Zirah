#pragma once
// One EPUB book inside zirah-reader-book, drawn by MuPDF. Everything that
// parses the book (the zip, its XHTML, CSS, pictures and fonts) happens here,
// in the sealed helper, never in Zirah Reader itself.
//
// Places that survive a new layout are "chapter + character": the chapter's
// number in the book's reading order (its spine) and how many characters
// that aren't spaces come before the place in that chapter. A different page
// size, type or font moves the pages, not those counts.
#include <QByteArray>
#include <QCborArray>
#include <QCborMap>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

struct fz_context;
struct fz_document;
struct fz_archive;

class BookDoc
{
  public:
    BookDoc();
    ~BookDoc();
    BookDoc(const BookDoc &) = delete;
    BookDoc &operator=(const BookDoc &) = delete;

    /** Before sealing: MuPDF's context, the font lookups, a small built-in book laid out and drawn. */
    bool warmUp();
    /** After sealing (--check-sandbox): lays out and draws the built-in book with a font loaded now. */
    bool drawsText();
    /** The font a letter missing from Times is drawn with (another script's), or empty: a box. */
    QString fontFor(uint codepoint, int language = 0);

    /**
     * open {epub}: reads what the book says about itself (container, package,
     * DRM). Status "ok", "drm" (the details say who locked it), "not-epub" or
     * "damaged". With "ok" the book is ready for layout.
     */
    QCborMap open(const QByteArray &epub);
    /** layout {w, h, em, css, bookCss} → {chapters: [pages], total, toc, scroll} */
    QCborMap layout(const QCborMap &args, QString *error);
    /** render {chapter, page, scale, x, y, w, h, bg}: rgb32 pixels, exactly w × h */
    bool render(const QCborMap &args, QByteArray *pixels, int *w, int *h, QString *error);
    /** words {chapter, page} → {chars (where the page starts), words: [[x, y, w, h, char, length, text, line]]} */
    QCborMap words(int chapter, int page, QString *error);
    /** locate {chapter, char} → {page} */
    QCborMap locate(int chapter, qint64 character, QString *error);
    /** links {chapter, page} → [{x, y, w, h, uri} or {…, chapter, page}] */
    QCborArray links(int chapter, int page, QString *error);
    /** search {text, max} → {hits: [{chapter, page, char, before, match, after, boxes}], more} */
    QCborMap search(const QString &text, int maxHits, QString *error);
    /** cover {w, h}: the cover picture fitted in w × h (or the first page), rgb32 */
    bool cover(int boxW, int boxH, QByteArray *pixels, int *w, int *h, QString *error);
    void close();

  private:
    struct Chapter
    {
        QString href;
        int pages = -1;
        QList<qint64> starts;   // characters before each page (filled when first needed)
    };
    bool loadPackage(QCborMap *meta, QString *status);
    QCborArray tocOf();
    bool ensureStarts(int chapter, QString *error);
    bool openDoc(const QByteArray &css, bool bookCss);
    QByteArray entry(const QString &name);

    fz_context *m_ctx = nullptr;
    fz_document *m_doc = nullptr;
    fz_archive *m_zip = nullptr;
    fz_archive *m_fonts = nullptr;   // Look's type, read before sealing ("zirah-fonts/")
    QByteArray m_fontCss;            // its @font-face rules
    QByteArray m_css;                // Zirah's stylesheet the book is open with now
    bool m_bookCss = true;
    QByteArray m_bytes;         // the book, kept while MuPDF reads it
    QString m_opfDir;           // where the package file is, inside the zip
    QString m_coverHref;        // the cover picture's entry, if the book names one
    QString m_coverType;
    QList<Chapter> m_chapters;  // in reading order, as MuPDF counts them
    QStringList m_spine;        // the package's own reading order
    bool m_laidOut = false;
    bool m_scroll = false;
    float m_w = 0, m_h = 0, m_em = 0;
};
