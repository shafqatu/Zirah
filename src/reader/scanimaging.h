#pragma once
// The pictures of scanning in Zirah Reader: a page straightened by its lines of
// text, the items laid on a scanner's glass found and cut out, the sheet on
// the glass found for auto-crop, the page in a phone photo found and lifted
// out square-on, a bowed page unbent by its lines, the looks a scan is kept
// in, and blank backs told apart from pages.
//
// The ideas are PDFMason's (Deskewer, PageStraightener, PaperEdges,
// PageDewarp, ScanImageFilter, ScanAutoCrop). Vision and Core Image are not
// here, so the ink, the edges and the lines of text are followed by hand.
//
// QtCore and QtGui only. Every analysis works on a reduced copy (about 1000
// pixels on its long side) and maps its answer back, so a 600 dpi page costs
// about what a preview does; only the functions that make a picture touch
// every pixel. All functions are pure (no shared state) and can run on worker
// threads.
//
// Conventions: points, sizes and polygons are in pixels of the picture passed
// in, origin at the top left, a pixel covering [x, x+1) x [y, y+1). Angles are
// the reader's: degrees ANTICLOCKWISE as the picture is shown.
//
// ZIRAH_SCAN_TRACE=1 in the environment prints what each analysis measured
// and why it decided as it did (qDebug).
#include <QColor>
#include <QImage>
#include <QList>
#include <QPolygonF>
#include <QSize>
#include <QSizeF>
#include <optional>

namespace ScanImaging
{
// ---- Straightening a page by its text ----

/**
 * The turn (degrees, anticlockwise as seen) that straightens a page whose
 * lines of text run at an angle: pass it to turned(). Projection profile over
 * +-15 degrees, coarse then fine, to about 0.1 degree.
 * 0 when the page is already within 0.3 degree of straight. nullopt when there
 * isn't enough ink in lines to tell (a photo, a blank page, a page on its
 * side), and when the best answer sits at the edge of the search: a tilt that
 * large is taken to be deliberate.
 */
std::optional<double> deskewDegrees(const QImage &page);

/** How much content turned by `degrees` must grow to still cover a `size` rectangle (>= 1). */
double coverScale(QSizeF size, double degrees);

/**
 * `img` turned by `degrees` (anticlockwise as seen) about its centre, the same
 * size. The wedges a turn uncovers are `paper`; with `fillCorners` the content
 * is enlarged just enough (coverScale) that they fall outside, at the cost of
 * its outer edge. A Grayscale8 picture comes back Grayscale8, anything else RGB32.
 */
QImage turned(const QImage &img, double degrees, bool fillCorners, QColor paper = Qt::white);

// ---- Items on the scanner glass ----

/** An item lying on the glass: the smallest rectangle around it. */
struct Item
{
    /** Top-left, top-right, bottom-right, bottom-left as the item reads once straightened. */
    QPolygonF corners;
    QPointF centre;
    /** Width x height once straightened. */
    QSizeF size;
    /** The turn that straightens it, anticlockwise as seen, in (-45, 45]. */
    double degrees = 0;
};

/**
 * The separate items (photos, receipts, cards) on a preview of the whole glass,
 * in reading order (rows top to bottom, each left to right), in preview pixels.
 * Works with the lid closed (a white-ish, unevenly lit background) and open
 * (dark). Specks, hairs, the glass's edge and anything smaller than about
 * 1 cm2 are left out; pieces of one photo that came apart (a sky the lid's
 * shade) are joined. Items touching at different angles are parted; laid edge
 * to edge at the same angle, or closer than about 2.5 mm, they come back as one.
 */
QList<Item> findItems(const QImage &preview);

/**
 * One item cut out of the full-resolution scan, straightened and cropped:
 * scale = full scan pixels / preview pixels. The result is item.size * scale,
 * RGB32; anything of it that falls off the scan is white.
 */
QImage cutOut(const QImage &fullScan, const Item &item, double scale);

/**
 * The single sheet on the glass (for auto-crop), in preview pixels, or nullopt
 * when it can't be told from the lid with confidence: a white sheet on a white
 * lid without a visible edge, a sheet that fills the glass, content outside
 * the sheet. No crop beats a wrong crop.
 */
std::optional<Item> findPaper(const QImage &preview);

// ---- A page in a phone photo ----

/**
 * The page's four corners in a photo, in reading order (top-left, top-right,
 * bottom-right, bottom-left, clockwise as seen), in photo pixels: a sheet on a
 * desk, a table, a bed or held in a hand. The page must cover the middle of
 * the photo (where people aim). nullopt when no page stands out clearly on all
 * four sides (it runs off the frame, or is the colour of what it lies on).
 * Corners of a page that has run off the frame are not guessed.
 */
std::optional<QPolygonF> findPageCorners(const QImage &photo);

/**
 * The size (pixels) to lift the page at `corners` out at: the paper's real
 * proportions recovered from the perspective (the two vanishing directions of
 * a rectangle's sides are square to each other), snapped to A4/A5 (1:1.414) or
 * Letter (8.5:11) when within 3%, either way up, at the resolution the photo
 * has. `photoSize`, when given, puts the lens's centre at the photo's centre,
 * which makes the proportions more exact; without it the corners' own middle
 * is used.
 */
QSizeF pageSizeFor(const QPolygonF &corners, QSizeF photoSize = QSizeF());

/** The page at `corners` (TL, TR, BR, BL) lifted out square-on at `out` pixels: one perspective resample, bilinear, RGB32. */
QImage flattened(const QImage &photo, const QPolygonF &corners, QSize out);

// ---- A bowed page ----

/**
 * A page whose lines of text bend (photographed while it bowed) with its lines
 * straightened: the lines are found by following their ink strip by strip, one
 * smooth surface of up-and-down movement is fitted to all of them, the page is
 * resampled once, and the result is kept only if its lines measure clearly
 * straighter. Otherwise `page` comes back as it was. Movement is capped at 4%
 * of the height. `linesUsed` gets the number of lines measured.
 */
QImage unbent(const QImage &page, int *linesUsed = nullptr);

// ---- Looks ----

enum class Look {
    Colour,         // the lighting evened out: paper white, ink keeps its colour (RGB32)
    Grey,           // the same in grey (Grayscale8)
    BlackAndWhite,  // ink and paper only, crisp text (Grayscale8, 0 and 255 only)
    Photo,          // only a gentle levels stretch (RGB32)
};
QImage withLook(const QImage &page, Look look);

/** Whether a page is blank (for leaving out blank backs from a duplex feeder). Show-through from the other side, dust and punch holes count as blank. */
bool isBlank(const QImage &page);
}
