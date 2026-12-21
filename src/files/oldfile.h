#pragma once
// An older version of a file, read for Files' "Older versions" view: its
// bytes fetched (from zirah-versiond, or from the backup on the drive that's
// plugged in), what's in it, and how that differs from the file as it is now.
// Nothing is read inside Files that Files doesn't read elsewhere: office files
// and PDFs go through their sealed readers, rare pictures through Pictures'.
//
// Everything here waits (a service, a reader, a disk): call it off the
// window's thread, on pool(). What was read is kept for the last files seen.
#include "compare.h"

#include <QImage>
#include <QQuickAsyncImageProvider>
#include <QSize>
#include <QThreadPool>

#include <memory>

namespace oldfile
{
/** Two at a time: a shelf of a hundred pages doesn't take the computer. */
QThreadPool *pool();

/**
 * Which one: "now" (the file itself), "v<number>" (kept by the service) or
 * "b<snapshot>" (in the backup). `stamp` tells one state from another: the
 * time it was changed, in ms.
 */
struct Source
{
    QString path;    // the file, as it is called now
    QString key;
    qint64 stamp = 0;
    QString name() const { return path + u'\n' + key + u'\n' + QString::number(stamp); }
};

/** A file with its bytes under its own name, to read only ("" if it can't be had). Made once for each. */
QString bytesOf(const Source &source);
/** This process's copies, gone. */
void clear();
/** Copies left by a Files that isn't running any more, and ones opened to look at two days ago. */
void tidy();
/** A folder for a copy that's opened in its app; it outlives the view (tidy() takes it). */
QString lookFolder(const Source &source);

struct Content
{
    QString kind = QStringLiteral("other");   // text, sheet, picture, pdf, other
    QList<versions::Block> blocks;
    QList<versions::Sheet> sheets;
    QImage small;          // a picture, 192 px
    QSize pixels;          // and its real size
    int pages = 0;         // of a PDF
    qint64 size = 0;
    bool code = false;     // a program or settings file: the fixed-width font
    bool cut = false;      // only its start was read
};
std::shared_ptr<const Content> contentOf(const Source &source);

struct Change
{
    QString kind;          // text, sheet, picture, pdf, other; "" if the old one can't be had
    bool same = false;
    QString summary;       // "Has 34 words that are gone now. 12 words came since."
    QString brief;         // "34 words gone since"
    versions::TextChange text;
    QList<versions::SheetChange> sheets;
    QString thenPath, nowPath;   // pictures and PDFs: what to show
    int thenPages = 0, nowPages = 0;
    qint64 thenSize = 0, nowSize = 0;
    bool code = false, cut = false;
};
Change compare(const Source &then, const Source &now);
/** What "now" looks like alone. */
Change alone(const Source &now);

/** Put `from`'s bytes at `to`: beside it first, then in its place, so there's never half a file. Its mode and tags stay. "" or why not. */
QString putInPlace(const QString &from, const QString &to, qint64 stamp = 0);
/** A new file beside `path` with `from`'s bytes: "Trip plan (10 Dec 14.05).odt". Its path, or "" and why not. */
QString putBeside(const QString &from, const QString &path, const QString &when, qint64 stamp, QString *why);
QString datedName(const QString &name, const QString &when);
/** A copy to open and look at, which can't be changed by mistake. Its path, or "". */
QString copyToLook(const Source &source, const QString &name);

/** image://oldpage/<key>/<stamp>/<how full, 0-100>/<percent-encoded path>: the little page on the shelf, only its marks (the paper is QML's). With ?ink: black and grey, for Mono. */
class PageProvider : public QQuickAsyncImageProvider
{
  public:
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
};
}
