#pragma once
// Changes to a whole PDF file: pages (rotate, reorder, duplicate, delete,
// insert, extract, combine, straighten), drawn appearances for annotations,
// and the steps of Finalize for sharing (flatten, remove hidden data,
// password). qpdf makes them inside Zirah's safe reader
// (src/reader/render/qpdfops.h): each function here asks a reader and puts its
// answer in Zirah Reader's words. Without a reader of the caller's, each starts
// one for the job and lets it go after, so one PDF's bytes are never parsed
// where another's were.
//
// Making PDFs from pictures, scans and a list of comments happens here, with
// QPdfWriter: nothing is parsed for those.
#include <QByteArray>
#include <QImage>
#include <QList>
#include <QMap>
#include <QPair>
#include <QSizeF>
#include <QString>
#include <QVariantList>

namespace pdfrender { class Client; }

namespace pdfops
{
struct Result
{
    QByteArray bytes;
    QString error;
    bool ok() const { return error.isEmpty(); }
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

struct FinalizeOptions
{
    bool flatten = true;
    bool removeHiddenData = true;
    QByteArray appendPdf;          // e.g. a summary of comments, added at the end
    QString newPassword;           // AES-256 when set
};
Result finalize(const QByteArray &pdf, const QByteArray &password, const FinalizeOptions &options);

/** Pages of a PDF listing comments: rows of { page, kind, author, date, text }. */
QByteArray commentSummary(const QString &title, const QVariantList &rows);
/** A PDF with one picture per page (A4, fitted, turned to suit the picture). */
QByteArray fromImages(const QStringList &paths, QString *error);
/** A scanned page: the picture and the dots per inch it was scanned at. */
struct ScanPicture
{
    QString path;
    int dpi = 300;
};
/**
 * The scanned pictures as a PDF, each page as big as what was scanned, so it
 * prints at its real size. Black and white pages stay sharp; colour and grey
 * are compressed as photos.
 */
QByteArray fromScans(const QList<ScanPicture> &pictures, QString *error);
/**
 * Lay a text-only PDF (Tesseract's, one page per page) over a PDF's pages, so
 * their words can be found, selected and copied while the pages look the same.
 */
Result withTextLayer(const QByteArray &pdf, const QByteArray &textPdf);
/**
 * Is this a PDF qpdf can read? Page count, or -1 with a reason. reader: one
 * to reuse for several files (started again if one of them stops it).
 */
int pageCount(const QByteArray &pdf, const QByteArray &password, QString *error, pdfrender::Client *reader = nullptr);
}
