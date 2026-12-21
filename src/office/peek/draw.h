#pragma once
// Pages drawn from what model.h read: Zirah's own picture of a document,
// a sheet or a deck from its words, cells and pictures (not the editor's
// exact layout: that comes from zirah-office-render once LibreOffice is
// here). Drawn with Qt in the sealed process; the pictures inside the file
// are decoded here too, capped in size.
#include "model.h"

#include <QImage>
#include <QList>

namespace office
{
/** Up to `maxPages` pages, each `width` pixels wide. */
QList<QImage> drawPages(const Doc &doc, int width, int maxPages);

/** The file's first page to fit a `edge` pixel square: the picture the file
 *  carries of itself when there is one, else the first page drawn. */
QImage thumbnail(const Doc &doc, int edge);

/** How many pages drawPages() would give (documents: by laying out the words). */
int pageCount(const Doc &doc);
}
