#pragma once
// A Markdown file as a reading view: GitHub-flavoured Markdown laid out by
// QTextDocument in the theme's type and colours, with the pictures it points
// to. Pictures next to the file are shown; pictures on the internet are not
// fetched at all (Zirah Reader has no network): "Open them in Firefox" hands
// their addresses to Firefox (remoteImageUrls), so opening a file tells no server
// about it. Text can be selected, copied and searched, and the whole file
// exported as a PDF (then it can be marked up like any other).
//
// The item is the size of the visible area; QML scrolls it with contentY.
#include <QColor>
#include <QHash>
#include <QImage>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QSet>
#include <QUrl>
#include <QVariantList>

class QTextDocument;

class MarkdownView : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QString title READ title NOTIFY loaded)
    Q_PROPERTY(QString error READ error NOTIFY loaded)
    Q_PROPERTY(qreal contentY READ contentY WRITE setContentY NOTIFY contentYChanged)
    Q_PROPERTY(qreal contentHeight READ contentHeight NOTIFY layoutChanged)
    Q_PROPERTY(int zoom READ zoom WRITE setZoom NOTIFY styleChanged)
    Q_PROPERTY(QString fontFamily MEMBER m_fontFamily WRITE setFontFamily NOTIFY styleChanged)
    Q_PROPERTY(QString monoFamily MEMBER m_monoFamily WRITE setMonoFamily NOTIFY styleChanged)
    Q_PROPERTY(QColor textColor MEMBER m_text WRITE setTextColor NOTIFY styleChanged)
    Q_PROPERTY(QColor mutedColor MEMBER m_muted WRITE setMutedColor NOTIFY styleChanged)
    Q_PROPERTY(QColor linkColor MEMBER m_link WRITE setLinkColor NOTIFY styleChanged)
    Q_PROPERTY(QColor codeBackground MEMBER m_codeBg WRITE setCodeBackground NOTIFY styleChanged)
    Q_PROPERTY(QColor ruleColor MEMBER m_rule WRITE setRuleColor NOTIFY styleChanged)
    Q_PROPERTY(QColor selectionColor MEMBER m_selection NOTIFY styleChanged)
    Q_PROPERTY(QColor selectedTextColor MEMBER m_selectedText NOTIFY styleChanged)
    Q_PROPERTY(QColor matchColor MEMBER m_match NOTIFY styleChanged)
    Q_PROPERTY(QColor currentMatchColor MEMBER m_currentMatch NOTIFY styleChanged)
    Q_PROPERTY(int remoteImageCount READ remoteImageCount NOTIFY imagesChanged)
    Q_PROPERTY(QString remoteState READ remoteState NOTIFY imagesChanged)   // "", "loading", "done"
    Q_PROPERTY(int remoteFailed READ remoteFailed NOTIFY imagesChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList headings READ headings NOTIFY layoutChanged)
    Q_PROPERTY(int matchCount READ matchCount NOTIFY matchesChanged)
    Q_PROPERTY(int matchIndex READ matchIndex NOTIFY matchesChanged)

  public:
    explicit MarkdownView(QQuickItem *parent = nullptr);
    ~MarkdownView() override;

    QString source() const { return m_source; }
    void setSource(const QString &path);
    QString title() const { return m_title; }
    QString error() const { return m_error; }
    qreal contentY() const { return m_contentY; }
    void setContentY(qreal y);
    qreal contentHeight() const;
    int zoom() const { return m_zoom; }
    void setZoom(int percent);
    void setFontFamily(const QString &f);
    void setMonoFamily(const QString &f);
    void setTextColor(const QColor &c);
    void setMutedColor(const QColor &c);
    void setLinkColor(const QColor &c);
    void setCodeBackground(const QColor &c);
    void setRuleColor(const QColor &c);
    int remoteImageCount() const { return int(m_remoteNames.size()); }
    QString remoteState() const { return m_remoteState; }
    int remoteFailed() const { return m_remoteFailed; }
    bool hasSelection() const { return m_anchor != m_position; }
    QVariantList headings() const { return m_headings; }
    int matchCount() const { return int(m_matches.size()); }
    int matchIndex() const { return m_matchIndex; }

    void paint(QPainter *painter) override;

    /** The file's pictures on the internet, to open in Firefox (Zirah Reader never fetches them). */
    Q_INVOKABLE QStringList remoteImageUrls() const;
    /** The whole file as a PDF, pictures included. Returns { ok, error }. */
    Q_INVOKABLE QVariantMap exportPdf(const QString &path);
    Q_INVOKABLE void copy();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void reload();
    /** Find text: the matches are marked; returns the y to scroll to for the current one, or -1. */
    Q_INVOKABLE qreal find(const QString &text, bool backward, bool matchCase, bool fromStart);
    Q_INVOKABLE void clearFind();

  signals:
    void sourceChanged();
    void loaded();
    void contentYChanged();
    void layoutChanged();
    void styleChanged();
    void imagesChanged();
    void selectionChanged();
    void matchesChanged();
    /** A link was clicked: a web address, or a local file (another Markdown file, say). */
    void linkActivated(const QString &link);
    /** Scroll so this y is at the top (a link to a heading in the file). */
    void jumpRequested(qreal y);

  protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;

  private:
    friend class MdDocument;
    QVariant imageFor(const QUrl &name);
    QImage placeholder(const QUrl &url, bool broken) const;
    QTextDocument *build(bool forPrint, qreal width);
    void restyle();
    void relayout();
    void fitImages(QTextDocument *doc, qreal width);
    qreal columnWidth() const;
    qreal left() const;
    int hit(const QPointF &p) const;
    QString anchorAt(const QPointF &p) const;
    void updateHeadings();

    QString m_source;
    QString m_markdown;
    QString m_title;
    QString m_error;
    QUrl m_base;
    QTextDocument *m_doc = nullptr;
    qreal m_contentY = 0;
    int m_zoom = 100;
    QString m_fontFamily = QStringLiteral("Inter");
    QString m_monoFamily = QStringLiteral("JetBrains Mono");
    QColor m_text = QColor("#0F172A"), m_muted = QColor("#475569"), m_link = QColor("#2563EB");
    QColor m_codeBg = QColor("#F1F5F9"), m_rule = QColor("#CBD5E1");
    QColor m_selection = QColor(37, 99, 235, 70), m_selectedText;
    QColor m_match = QColor("#FDE68A"), m_currentMatch = QColor("#F59E0B");
    QHash<QString, QImage> m_images;          // by resolved URL
    QSet<QString> m_remoteNames;              // remote pictures, as written in the file
    QHash<QString, QImage> m_fetched;         // remote pictures, once fetched
    QString m_remoteState;
    int m_remoteFailed = 0;
    int m_anchor = 0, m_position = 0;
    bool m_dragging = false;
    QPointF m_pressAt;
    QString m_pressLink;
    QVariantList m_headings;
    QList<QPair<int, int>> m_matches;
    int m_matchIndex = -1;
    bool m_restylePending = false;
};
