#pragma once
// Changes to a whole PDF file, made with qpdf on the file's bytes, inside the
// safe reader: pages (rotate, reorder, duplicate, delete, insert, extract,
// combine, straighten), drawn appearances for annotations, redacted pages
// replaced by pictures, and the steps of Finalize for sharing (flatten,
// remove hidden data, password). Zirah Reader asks for them through the
// reader's requests (server.cpp) and says what went wrong in its own words:
// code "password" (the password isn't right), "qpdf" (detail: qpdf's
// message) or "memory".
#include <QByteArray>
#include <QImage>
#include <QList>
#include <QMap>
#include <QPair>
#include <QSizeF>
#include <QString>

namespace qpdfops
{
struct Result
{
    QByteArray bytes;
    QString code;
    QString detail;
    bool ok() const { return code.isEmpty(); }
};

/** Turn pages (0-based) by a multiple of 90 degrees, clockwise. */
Result rotate(const QByteArray &pdf, const QByteArray &password, const QList<int> &pages, int degrees);
/** The pages in a new order: indexes into the old pages. Left out = deleted, twice = duplicated. */
Result reorder(const QByteArray &pdf, const QByteArray &password, const QList<int> &order);
/** Insert all pages of another PDF before page `at` (pageCount appends). */
Result insert(const QByteArray &pdf, const QByteArray &password, const QByteArray &other, int at);
/**
 * Turn one page's content by `degrees` (anticlockwise as the page is shown,
 * about the centre of what is shown) to straighten it. The content is drawn
 * again turned, not pictured, so text stays text; the corners the turn
 * uncovers are white paper, or with fillCorners the content is enlarged just
 * enough that they fall off the page. Annotations move with the content.
 */
Result straighten(const QByteArray &pdf, const QByteArray &password, int page, double degrees, bool fillCorners);
/** How much content turned by `degrees` must be enlarged to still cover a `size` rectangle. */
double coverScale(const QSizeF &size, double degrees);
/** A new PDF of some pages. */
Result extract(const QByteArray &pdf, const QByteArray &password, const QList<int> &pages);
/** One PDF of several, in order. */
Result combine(const QList<QByteArray> &pdfs);
/** One piece of an assembled document (a folder's file). */
struct Part
{
    QByteArray pdf;
    QString title;                          // its contents entry
    QString fileName;                       // links to this name jump to it; shown above its first page
    QList<QPair<QString, int>> headings;    // entries under it: title, page within the part
};
/**
 * The parts one after another, with a contents (outline) entry per part and
 * its headings under it; links from one part to another part's file name
 * become jumps inside the document, and each part's first page shows its file
 * name small at the top.
 */
Result assemble(const QList<Part> &parts);
/** Give annotations that have no drawn appearance one, so every viewer (and flattening) shows them. */
Result addAppearances(const QByteArray &pdf, const QByteArray &password);
/** A page as a picture, compressed as soon as it is drawn (a 300 dpi page is 26 MB raw) */
struct PagePicture
{
    QByteArray flate;   // RGB, 8 bits a channel, in zlib's format
    int width = 0;
    int height = 0;
    QSizeF size;        // the page's shown size in points
};
PagePicture pagePicture(const QImage &image, const QSizeF &size);
/**
 * Replace pages with pictures of themselves (redaction): the page's text,
 * drawings and annotations are gone; only the picture is left. Also drops the
 * accessibility tags, which can hold a copy of the text.
 */
Result replaceWithImages(const QByteArray &pdf, const QByteArray &password, const QMap<int, PagePicture> &pictures);

struct FinalizeOptions
{
    bool flatten = true;
    bool removeHiddenData = true;
    QByteArray appendPdf;          // e.g. a summary of comments, added at the end
    QString newPassword;           // AES-256 when set
};
Result finalize(const QByteArray &pdf, const QByteArray &password, const FinalizeOptions &options);

/**
 * Lay a text-only PDF (Tesseract's, one page per page) over a PDF's pages, so
 * their words can be found, selected and copied while the pages look the same.
 */
Result withTextLayer(const QByteArray &pdf, const QByteArray &textPdf);
/** Is this a PDF qpdf can read? Page count, or -1 with the reason in error. */
int pageCount(const QByteArray &pdf, const QByteArray &password, Result *error);
}
