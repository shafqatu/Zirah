#pragma once
// Notes' Markdown page: GitHub-flavoured Markdown laid out by QTextDocument in
// the theme's type and colours, beside the text (or alone, in View). It shows
// one file, or a folder as one book: each chapter its own laid-out document,
// stacked with a numbered divider above it.
//
// Every picture form shows: inline and reference-style Markdown pictures and
// HTML <img> tags (other HTML stays text), with paths taken from each file's
// own folder. Pictures are drawn by zirah-notes-pictures behind walls
// (picturehelper.h); Notes never decodes them itself. Pictures on the
// internet load only from the sites the person allowed (allowedSites); the
// others are listed in blockedSites for the bar that asks. ```mermaid blocks
// are drawn by Zirah Whiteboard's own Mermaid reader.
//
// Ticking a checkbox asks the window to change the text (taskToggled);
// nothing here writes a file. The item is the size of the visible area; QML
// scrolls it with contentY.
#include <QColor>
#include <QDateTime>
#include <QHash>
#include <QImage>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

class QTextDocument;
class QPainter;
class PictureHelper;
class QProcess;

class MdPreview : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    // [{ path, text?, title, number, draft, part }]: text is the unsaved text
    // (left out: read from the file); part: a part's title (no path)
    Q_PROPERTY(QVariantList chapters READ chapters WRITE setChapters NOTIFY chaptersChanged)
    Q_PROPERTY(bool book READ book WRITE setBook NOTIFY styleChanged)
    // Off while the page isn't shown (only its headings are needed): no pictures are fetched
    Q_PROPERTY(bool loadPictures READ loadPictures WRITE setLoadPictures NOTIFY styleChanged)
    Q_PROPERTY(qreal contentY READ contentY WRITE setContentY NOTIFY contentYChanged)
    Q_PROPERTY(qreal contentHeight READ contentHeight NOTIFY layoutChanged)
    Q_PROPERTY(int zoom READ zoom WRITE setZoom NOTIFY styleChanged)
    Q_PROPERTY(QString fontFamily MEMBER m_fontFamily WRITE setFontFamily NOTIFY styleChanged)
    Q_PROPERTY(QString monoFamily MEMBER m_monoFamily WRITE setMonoFamily NOTIFY styleChanged)
    Q_PROPERTY(QColor textColor MEMBER m_text WRITE setTextColor NOTIFY styleChanged)
    Q_PROPERTY(QColor mutedColor MEMBER m_muted WRITE setMutedColor NOTIFY styleChanged)
    Q_PROPERTY(QColor linkColor MEMBER m_link WRITE setLinkColor NOTIFY styleChanged)
    Q_PROPERTY(QColor accentColor MEMBER m_accent WRITE setAccentColor NOTIFY styleChanged)
    Q_PROPERTY(QColor codeBackground MEMBER m_codeBg WRITE setCodeBackground NOTIFY styleChanged)
    Q_PROPERTY(QColor ruleColor MEMBER m_rule WRITE setRuleColor NOTIFY styleChanged)
    Q_PROPERTY(QColor selectionColor MEMBER m_selection NOTIFY styleChanged)
    Q_PROPERTY(QColor selectedTextColor MEMBER m_selectedText NOTIFY styleChanged)
    Q_PROPERTY(QColor matchColor MEMBER m_match NOTIFY styleChanged)
    Q_PROPERTY(QColor currentMatchColor MEMBER m_currentMatch NOTIFY styleChanged)
    // [{ title, level (0 = #), y, chapter, line (in the chapter's text, from 0; -1 unknown) }]
    Q_PROPERTY(QVariantList headings READ headings NOTIFY layoutChanged)
    // Where each chapter starts (its divider's top), for the contents
    Q_PROPERTY(QVariantList chapterTops READ chapterTops NOTIFY layoutChanged)
    Q_PROPERTY(QStringList allowedSites READ allowedSites WRITE setAllowedSites NOTIFY picturesChanged)
    Q_PROPERTY(QStringList blockedSites READ blockedSites NOTIFY picturesChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(int matchCount READ matchCount NOTIFY matchesChanged)
    Q_PROPERTY(int matchIndex READ matchIndex NOTIFY matchesChanged)

  public:
    explicit MdPreview(QQuickItem *parent = nullptr);
    ~MdPreview() override;

    QVariantList chapters() const { return m_chapterList; }
    void setChapters(const QVariantList &list);
    bool book() const { return m_book; }
    void setBook(bool on);
    bool loadPictures() const { return m_loadPictures; }
    void setLoadPictures(bool on);
    qreal contentY() const { return m_contentY; }
    void setContentY(qreal y);
    qreal contentHeight() const { return m_contentHeight; }
    int zoom() const { return m_zoom; }
    void setZoom(int percent);
    void setFontFamily(const QString &f);
    void setMonoFamily(const QString &f);
    void setTextColor(const QColor &c);
    void setMutedColor(const QColor &c);
    void setLinkColor(const QColor &c);
    void setAccentColor(const QColor &c);
    void setCodeBackground(const QColor &c);
    void setRuleColor(const QColor &c);
    QVariantList headings() const { return m_headings; }
    QVariantList chapterTops() const;
    QStringList allowedSites() const { return m_allowed; }
    void setAllowedSites(const QStringList &sites);
    QStringList blockedSites() const;
    bool hasSelection() const { return m_selChapter >= 0 && m_anchor != m_position; }
    int matchCount() const { return int(m_matches.size()); }
    int matchIndex() const { return m_matchIndex; }

    void paint(QPainter *painter) override;

    Q_INVOKABLE void copy();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE QString selectedText() const;
    /** Find text everywhere: the matches are marked; returns the y to scroll to, or -1. */
    Q_INVOKABLE qreal find(const QString &text, bool backward, bool matchCase, bool fromStart);
    Q_INVOKABLE void clearFind();
    /** The y of a line of a chapter's text (from 0, may be fractional), for scrolling side by side. */
    Q_INVOKABLE qreal yForLine(int chapter, qreal line) const;
    /** The chapter and line (fractional) at a y: { chapter, line }. */
    Q_INVOKABLE QVariantMap lineForY(qreal y) const;
    Q_INVOKABLE int chapterAt(qreal y) const;
    /** The y where a chapter's divider starts. */
    Q_INVOKABLE qreal chapterTop(int chapter) const;
    /** Everything as one PDF (a book: a contents page, each chapter from a new page). { ok, error } */
    Q_INVOKABLE QVariantMap exportPdf(const QString &path, const QString &title, const QString &paper = QStringLiteral("A4"), bool landscape = false);
    /** Everything as one HTML file, pictures inside it. { ok, error } */
    Q_INVOKABLE QVariantMap exportHtml(const QString &path, const QString &title);

  signals:
    void chaptersChanged();
    void contentYChanged();
    void layoutChanged();
    void styleChanged();
    void picturesChanged();
    void selectionChanged();
    void matchesChanged();
    /** A link was clicked: a web address, or a file (not one of the book's chapters). */
    void linkActivated(const QString &link);
    /** Scroll so this y is at the top (a link to a heading, or to a chapter of the book). */
    void jumpRequested(qreal y);
    /** A checkbox was clicked: the index-th task of the chapter's text, now checked or not. */
    void taskToggled(int chapter, int index, bool checked);
    /** A picture on this computer was clicked. */
    void pictureActivated(const QString &path);

  protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;

  private:
    friend class NoteDocument;
    struct Chapter
    {
        QString path, title, number, part;
        bool draft = false;
        bool isPart = false;           // only a part's title
        QString source;                // the Markdown text
        bool fromFile = false;
        QDateTime mtime;
        qint64 size = -1;
        QTextDocument *doc = nullptr;
        QList<int> headingLines;       // the text's line of each heading block (-1: unknown)
        QList<int> taskLines;          // the text's line of each task item
        int lineCount = 1;
        qreal head = 0;                // the divider (and part title) above it
        qreal top = 0;                 // where its text starts
        qreal height = 0;
    };
    struct Picture
    {
        enum State { Loading, Ready, Missing, Failed, Blocked, Offline };
        State state = Loading;
        QImage image;
        QString detail;
    };
    struct Match { int chapter, pos, len; };

    QTextDocument *buildDoc(Chapter &c, bool forPrint, qreal width);
    void loadSource(Chapter &c, const QVariantMap &entry);
    void rebuildAll();
    void relayout();
    void fitImages(QTextDocument *doc, qreal width);
    qreal columnWidth() const;
    qreal left() const;
    qreal dividerHeight(const Chapter &c) const;
    void drawDivider(QPainter *p, const Chapter &c, int index, qreal y, qreal width, bool forPrint) const;
    void drawDoc(QPainter *p, QTextDocument *doc, const QRectF &clip, int chapter, bool selections) const;
    int chapterIndexAt(qreal contentY) const;
    QPointF docPoint(int chapter, const QPointF &itemPoint) const;
    int hit(int chapter, const QPointF &p) const;
    QString anchorAt(const QPointF &p, int *chapter = nullptr) const;
    bool taskAt(const QPointF &p, int *chapter, int *index, bool *checked) const;
    void updateHeadings();
    void scheduleRefresh();
    void refreshPictures();

    // Pictures
    QVariant imageFor(const QUrl &url);
    QImage placeholder(const QUrl &url, const Picture &pic) const;
    void requestPicture(const QString &key, const QUrl &url);
    void pictureDone(int id, const QImage &image, const QString &error);
    void drawMermaid();

    QVariantList m_chapterList;
    QList<Chapter> m_chapters;
    bool m_book = false;
    bool m_loadPictures = true;
    bool m_deferred = false;                   // pictures were left out while off
    qreal m_contentY = 0;
    qreal m_contentHeight = 0;
    int m_zoom = 100;
    QString m_fontFamily = QStringLiteral("Inter");
    QString m_monoFamily = QStringLiteral("JetBrains Mono");
    QColor m_text = QColor("#0F172A"), m_muted = QColor("#475569"), m_link = QColor("#2563EB"), m_accent = QColor("#2563EB");
    QColor m_codeBg = QColor("#F1F5F9"), m_rule = QColor("#CBD5E1");
    QColor m_selection = QColor(37, 99, 235, 70), m_selectedText;
    QColor m_match = QColor("#FDE68A"), m_currentMatch = QColor("#F59E0B");
    QVariantList m_headings;

    // The selection, within one chapter
    int m_selChapter = -1;
    int m_anchor = 0, m_position = 0;
    bool m_dragging = false;
    QPointF m_pressAt;
    QString m_pressLink;
    int m_pressLinkChapter = -1;
    QString m_pressImage;
    QList<Match> m_matches;
    int m_matchIndex = -1;

    QHash<QString, Picture> m_pictures;        // by address (without #fxw=)
    QHash<int, QString> m_requests;            // helper request id → address
    int m_nextId = 1;
    QSet<QString> m_changed;                   // addresses whose picture changed
    QTimer m_refresh;
    QTimer m_restyle;                          // colours and fonts change together: one rebuild
    QStringList m_allowed;
    PictureHelper *m_localHelper = nullptr;
    PictureHelper *m_webHelper = nullptr;
    QHash<QString, QString> m_mermaid;         // hash → the diagram's text
    QStringList m_mermaidQueue;
    int m_mermaidRunning = 0;
};
