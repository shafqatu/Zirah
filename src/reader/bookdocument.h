#pragma once
// One EPUB book open in Zirah Reader (a tab). The book itself lives in its
// own safe reader, zirah-reader-book (src/reader/book), started with the PDF
// reader's client (src/common/pdfrender/client.h) pointed at that program:
// MuPDF unzips, parses, lays out and draws there, and every answer is checked
// here field by field before it is used. Zirah Reader never reads a byte of
// a book's HTML, CSS, pictures or fonts itself.
//
// What the person makes (where they are, bookmarks, highlights, notes, time
// spent) is kept beside the book, never in it:
//   ~/.local/share/zirah/reader/books/<id>.json
// <id> comes from the book's own identifier (or its bytes when it has none),
// so a renamed or moved book keeps its notes; "sha256" there tells editions
// apart. Places are "chapter + character" (bookdoc.h), which survive any new
// layout, with the words quoted so a later engine can still find them.
#include "client.h"

#include <QHash>
#include <QJsonObject>
#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickAsyncImageProvider>
#include <QThreadPool>
#include <QVariantList>
#include <memory>

// What the page provider's worker threads share with a BookDocument
struct BookCore
{
    pdfrender::Client reader;
    QMutex lock;          // a layout and the pages drawn from it take turns
    int revision = 0;     // the layout the reader holds now
    double pageW = 0, pageH = 0;
    bool scroll = false;
    QList<int> pages;     // pages in each chapter
};

namespace bookcores
{
int add(const std::shared_ptr<BookCore> &core);
std::shared_ptr<BookCore> get(int id);
void remove(int id);
/** The safe book reader: $ZIRAH_READER_BOOK, /usr/libexec/zirah-reader-book, or the build tree's. */
QString program();
/** Where books' marks are kept, and where one book's are. */
QString marksDir();
QString marksPath(const QString &bookId);
/** ~/.local/share/zirah/reader/reading.json: seconds read each day, on this computer only. */
void addReading(const QString &bookId, int seconds);
}

class BookDocument : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int docId READ docId CONSTANT)
    Q_PROPERTY(QString path READ path NOTIFY openedChanged)
    Q_PROPERTY(QString status READ status NOTIFY openedChanged)       // "", "opening", "ok", "drm", "not-epub", "damaged", "too-big", "error"
    Q_PROPERTY(QString error READ error NOTIFY openedChanged)
    Q_PROPERTY(QString title READ title NOTIFY openedChanged)
    Q_PROPERTY(QString author READ author NOTIFY openedChanged)
    Q_PROPERTY(QVariantMap meta READ meta NOTIFY openedChanged)
    Q_PROPERTY(QString bookId READ bookId NOTIFY openedChanged)
    Q_PROPERTY(int chapterCount READ chapterCount NOTIFY openedChanged)
    Q_PROPERTY(bool laying READ laying NOTIFY layingChanged)
    Q_PROPERTY(int layoutRevision READ layoutRevision NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList pageCounts READ pageCounts NOTIFY layoutChanged)
    Q_PROPERTY(int totalPages READ totalPages NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList toc READ toc NOTIFY layoutChanged)            // [{title, level, chapter, page}]
    Q_PROPERTY(QVariantList chapterTitles READ chapterTitles NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList heights READ heights NOTIFY layoutChanged)    // scrolling: each chapter's height
    // Letters with no font on this computer, drawn as boxes (empty when none):
    // {share (of the book's letters), chapters: [share], cjk, other}
    Q_PROPERTY(QVariantMap missing READ missing NOTIFY layoutChanged)
    Q_PROPERTY(qreal pageWidth READ pageWidth NOTIFY layoutChanged)
    Q_PROPERTY(qreal pageHeight READ pageHeight NOTIFY layoutChanged)
    Q_PROPERTY(bool scrolling READ scrolling NOTIFY layoutChanged)
    // What the person made (the marks file)
    Q_PROPERTY(QVariantMap where READ where NOTIFY marksChanged)          // {chapter, char, progress, when}
    Q_PROPERTY(QVariantMap before READ before NOTIFY marksChanged)        // where they were before the last jump
    Q_PROPERTY(QVariantList highlights READ highlights NOTIFY marksChanged)
    Q_PROPERTY(QVariantList bookmarks READ bookmarks NOTIFY marksChanged)
    Q_PROPERTY(bool finished READ finished NOTIFY marksChanged)
    Q_PROPERTY(int readSeconds READ readSeconds NOTIFY marksChanged)
    Q_PROPERTY(qreal secondsPerPage READ secondsPerPage NOTIFY marksChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)

  public:
    explicit BookDocument(QObject *parent = nullptr);
    ~BookDocument() override;

    int docId() const { return m_id; }
    QString path() const { return m_path; }
    QString status() const { return m_status; }
    QString error() const { return m_error; }
    QString title() const;
    QString author() const;
    QVariantMap meta() const { return m_meta; }
    QString bookId() const { return m_bookId; }
    int chapterCount() const { return int(m_chapterNames.size()); }
    bool laying() const { return m_laying; }
    int layoutRevision() const { return m_revision; }
    QVariantList pageCounts() const;
    int totalPages() const { return m_total; }
    QVariantList toc() const { return m_toc; }
    QVariantList chapterTitles() const;
    QVariantList heights() const { return m_heights; }
    QVariantMap missing() const { return m_missing; }
    qreal pageWidth() const { return m_pageW; }
    qreal pageHeight() const { return m_pageH; }
    bool scrolling() const { return m_scroll; }
    QVariantMap where() const;
    QVariantMap before() const;
    QVariantList highlights() const;
    QVariantList bookmarks() const;
    bool finished() const;
    int readSeconds() const;
    qreal secondsPerPage() const;
    bool searching() const { return m_searching; }

    /** Open a book file (its bytes go to a new safe reader). */
    Q_INVOKABLE void open(const QString &path);
    /**
     * Lay the book out: page w × h (points), type size em, Zirah's stylesheet
     * (the Look), whether the book's own stylesheet counts, pages or one long
     * column per chapter. Asked again while one runs: the latest wins.
     */
    Q_INVOKABLE void layout(qreal w, qreal h, qreal em, const QString &css, bool bookCss, bool scroll);
    /** The words on a page: [{x, y, w, h, c (char), n (chars), t (text), l (line)}] */
    Q_INVOKABLE QVariantList words(int chapter, int page);
    /** The page of a chapter where a place (chapter + character) is now. */
    Q_INVOKABLE int locate(int chapter, qint64 character);
    /** The links on a page: [{x, y, w, h, uri} or {x, y, w, h, chapter, page}] */
    Q_INVOKABLE QVariantList links(int chapter, int page);
    /** Search the whole book; searchFinished() brings the hits. */
    Q_INVOKABLE void search(const QString &text);
    Q_INVOKABLE int globalPage(int chapter, int page) const;
    Q_INVOKABLE QVariantMap pageAt(int global) const;                 // {chapter, page}
    Q_INVOKABLE QString chapterTitle(int chapter) const;
    /** A page as a picture (image://book/…), drawn on the paper's colour. */
    Q_INVOKABLE QString pageSource(int chapter, int page, qreal scale, const QString &paper) const;
    /** Part of a page (scrolling draws a chapter in strips). */
    Q_INVOKABLE QString tileSource(int chapter, int page, qreal scale, const QString &paper, int x, int y, int w, int h) const;

    // ---- the marks ---------------------------------------------------------------
    /** Where you are; page and pages (this layout's, for the library to say "page 112 of 296") */
    Q_INVOKABLE void setWhere(int chapter, qint64 character, qreal progress, int page = -1);
    /** Before a jump (contents, a link, a search hit): "Back where you were" goes here. */
    Q_INVOKABLE void rememberBefore(int chapter, qint64 character);
    Q_INVOKABLE void forgetBefore();
    Q_INVOKABLE QString addHighlight(int chapter, qint64 character, qint64 length, const QString &quote, const QString &colour, const QString &note);
    Q_INVOKABLE void setHighlightColour(const QString &id, const QString &colour);
    Q_INVOKABLE void setNote(const QString &id, const QString &note);
    Q_INVOKABLE void removeHighlight(const QString &id);
    Q_INVOKABLE QString addBookmark(int chapter, qint64 character, const QString &label);
    Q_INVOKABLE void removeBookmark(const QString &id);
    Q_INVOKABLE void setFinished(bool on);
    /** Time spent reading (counted while the page is in front and someone turns pages). */
    Q_INVOKABLE void addReading(int seconds, int pagesTurned);
    /** Every highlight and note as a Markdown file; "" or a message. */
    Q_INVOKABLE QString exportMarkdown(const QString &path) const;
    /** The plain text of a range on a page's words (copying). */
    Q_INVOKABLE QString textBetween(int chapter, int page, qint64 from, qint64 to);

  signals:
    void openedChanged();
    void layingChanged();
    void layoutChanged();
    void marksChanged();
    void searchingChanged();
    void searchFinished(const QVariantList &hits, bool more);

  private:
    void finishOpen(const QString &status, const QString &error, const QVariantMap &meta, const QStringList &chapters, const QByteArray &sha);
    void runLayout();
    void loadMarks();
    void saveMarks();
    QJsonObject markOf(int chapter, qint64 character) const;
    int chapterOf(const QJsonObject &place) const;

    int m_id;
    std::shared_ptr<BookCore> m_core;
    QString m_path, m_status, m_error, m_bookId;
    QVariantMap m_meta;
    QStringList m_chapterNames;   // each chapter's file in the book (its spine)
    QByteArray m_sha;
    // layout
    bool m_laying = false;
    bool m_layoutQueued = false;
    QVariantMap m_layoutWanted;
    int m_revision = 0;
    QList<int> m_pages;
    int m_total = 0;
    QVariantList m_toc;
    QVariantList m_heights;
    QVariantMap m_missing;
    qreal m_pageW = 0, m_pageH = 0;
    bool m_scroll = false;
    QHash<quint64, QVariantList> m_wordCache, m_linkCache;
    bool m_searching = false;
    QJsonObject m_marks;
};

/**
 * Pages as pictures for QML, drawn by the book's safe reader:
 *   image://book/<doc>/<revision>/<chapter>/<page>/<scale×1000>/<paper rrggbb>[/<x>/<y>/<w>/<h>]
 * A picture from an older layout isn't drawn (the id says which layout).
 */
class BookPageProvider : public QQuickAsyncImageProvider
{
  public:
    BookPageProvider();
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
    static void forget(int docId);

  private:
    QThreadPool m_pool;
};
