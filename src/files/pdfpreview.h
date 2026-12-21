#pragma once
// PDFs in Files: page counts and pictures of pages for thumbnails, Quick
// Look and the details pane, from Zirah's safe reader (zirah-pdf-render,
// src/common/pdfrender/client.h). Files never parses a PDF itself, not even
// for a thumbnail of a PDF that only sits in an open folder.
//
// One reader serves this Files process: started on first use, and again
// after it dies. A file that stopped it gets no preview for the rest of the
// session (it isn't tried again). Thread-safe; requests take turns.
#include <QImage>
#include <QString>

#include <atomic>

namespace pdfpreview
{
// The biggest PDF Files previews
constexpr qint64 kMaxBytes = qint64(400) << 20;

struct Info
{
    bool ok = false;       // a PDF the reader could open
    bool locked = false;   // it needs a password
    int pages = 0;
};
Info info(const QString &path);

/**
 * A page as a picture: fitted in a `size` px square (thumbnails), or `size`
 * px wide (Quick Look, at most 300 dpi). Null if it can't be had.
 */
QImage page(const QString &path, int page, int size, bool toWidth, const std::atomic_bool *cancel = nullptr);
}
