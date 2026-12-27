#pragma once
// Read-only pictures of a board: thumbnails (frames, templates, the export
// preview, library shapes) and the Present view, one frame per slide with
// the laser pointer and a pen that doesn't change the board.
#include "board.h"
#include "render.h"

#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <cmath>

namespace Wb
{
class BoardThumb : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Wb::Board *board READ board WRITE setBoard NOTIFY changed)
    Q_PROPERTY(int frameId MEMBER m_frameId NOTIFY changed)               // just this frame's part
    Q_PROPERTY(int page MEMBER m_page NOTIFY changed)                     // this page (unset: the one shown)
    Q_PROPERTY(QVariantList only MEMBER m_only NOTIFY changed)            // just these elements
    Q_PROPERTY(QString templateName READ templateName WRITE setTemplateName NOTIFY changed)
    Q_PROPERTY(bool sketchy MEMBER m_sketchy NOTIFY changed)              // templates: the style they're drawn in
    Q_PROPERTY(bool hand MEMBER m_hand NOTIFY changed)                    // templates: words in the hand-drawn type
    Q_PROPERTY(QString symbol MEMBER m_symbol NOTIFY changed)             // a library shape's icon
    Q_PROPERTY(QString item MEMBER m_item NOTIFY changed)                 // a Shapes library item, drawn as placed
    Q_PROPERTY(QVariantMap itemSettings MEMBER m_itemSettings NOTIFY changed)
    Q_PROPERTY(QColor ink MEMBER m_ink NOTIFY changed)
    Q_PROPERTY(bool darkPaper MEMBER m_dark NOTIFY changed)
    Q_PROPERTY(bool paper MEMBER m_paper NOTIFY changed)                  // false: see-through
    Q_PROPERTY(qreal padding MEMBER m_padding NOTIFY changed)
    Q_PROPERTY(QString normalFont MEMBER m_normalFont NOTIFY changed)
    Q_PROPERTY(QString handFont MEMBER m_handFont NOTIFY changed)
    Q_PROPERTY(QString mermaid READ mermaid WRITE setMermaid NOTIFY changed)   // Mermaid text, drawn as the board would
    Q_PROPERTY(qreal maxScale MEMBER m_maxScale NOTIFY changed)               // 0: any; else never larger than this

  public:
    explicit BoardThumb(QQuickItem *parent = nullptr);
    QString mermaid() const { return m_mermaid; }
    void setMermaid(const QString &text);
    Board *board() const { return m_board; }
    void setBoard(Board *b);
    QString templateName() const { return m_template; }
    void setTemplateName(const QString &name);
    void paint(QPainter *p) override;

  protected:
    void updatePolish() override;

  signals:
    void changed();

  private:
    QPointer<Board> m_board;
    Board *m_own = nullptr;
    int m_frameId = 0;
    int m_page = Board::kHere;
    quint64 m_drawn = 0;            // a page of its own: what was on it when last drawn
    QVariantList m_only;
    QString m_template, m_symbol, m_mermaid, m_ownKey, m_item;
    QVariantMap m_itemSettings;
    qreal m_maxScale = 0;
    bool m_sketchy = true, m_hand = true, m_dark = false, m_paper = true;
    QColor m_ink = QColor(0x1E, 0x29, 0x3B);
    qreal m_padding = 8;
    QString m_normalFont = QStringLiteral("Inter"), m_handFont = QStringLiteral("Caveat");
    Renderer m_renderer;
};

class PresentView : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Wb::Board *board READ board WRITE setBoard NOTIFY boardChanged)
    Q_PROPERTY(int slide READ slide WRITE setSlide NOTIFY slideChanged)
    Q_PROPERTY(int slideCount READ slideCount NOTIFY boardChanged)
    Q_PROPERTY(QString slideName READ slideName NOTIFY slideChanged)
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)   // laser, pen
    Q_PROPERTY(bool darkPaper MEMBER m_dark NOTIFY lookChanged)
    Q_PROPERTY(QString normalFont MEMBER m_normalFont NOTIFY lookChanged)
    Q_PROPERTY(QString handFont MEMBER m_handFont NOTIFY lookChanged)
    Q_PROPERTY(QColor laserColour MEMBER m_laser NOTIFY lookChanged)
    Q_PROPERTY(QRectF barArea MEMBER m_barArea NOTIFY lookChanged)      // where the bar is: the pointer shows there
    Q_PROPERTY(QRectF area READ shownArea NOTIFY viewChanged)           // the board on the screen: the slide, or the part zoomed in on
    Q_PROPERTY(qreal zoom READ zoom NOTIFY viewChanged)                 // 1: the whole slide; 2: twice as close
    Q_PROPERTY(int page READ slidePage NOTIFY slideChanged)             // the page it is on

  public:
    explicit PresentView(QQuickItem *parent = nullptr);
    ~PresentView() override;
    Board *board() const { return m_board; }
    void setBoard(Board *b);
    int slide() const { return m_slide; }
    void setSlide(int s);
    int slideCount() const;
    QString slideName() const;
    QString mode() const { return m_mode; }
    void setMode(const QString &m);
    Q_INVOKABLE void next() { setSlide(m_slide + 1); }
    Q_INVOKABLE void previous() { setSlide(m_slide - 1); }
    Q_INVOKABLE void clearInk();
    // Zooming in on the slide (pinch, Ctrl or ⌘ and scroll, + and −), and back to all of it
    qreal zoom() const { return m_zoom; }
    Q_INVOKABLE void zoomIn() { zoomBy(std::sqrt(2.0), keyPoint()); }
    Q_INVOKABLE void zoomOut() { zoomBy(1 / std::sqrt(2.0), keyPoint()); }
    Q_INVOKABLE void wholeSlide();
    Q_INVOKABLE void zoomBy(qreal factor, QPointF screen);
    Q_INVOKABLE void moveBy(QPointF screen);   // the slide moves this far on the screen
    static constexpr qreal kMaxZoom = 8;
    void paint(QPainter *p) override;

  signals:
    void boardChanged();
    void slideChanged();
    void modeChanged();
    void lookChanged();
    void viewChanged();
    // The laser on the board (board points), for others on a shared board
    void pointerMoved(qreal x, qreal y);
    void pointerLeft();

  protected:
    void hoverMoveEvent(QHoverEvent *e) override;
    void hoverLeaveEvent(QHoverEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void touchEvent(QTouchEvent *e) override;
    bool event(QEvent *e) override;

  private:
    void hidePointer(bool hide);
    void reapplyPointer();
    QRectF slideArea() const;
    QRectF shownArea() const;
    QRectF room() const;              // where the whole slide goes on the screen
    qreal fitZoom() const;            // the zoom that shows the whole slide in the room
    QPointF centre() const;           // the board point in the middle of the room
    QPointF keyPoint() const;         // where a key zooms: the laser, or the middle
    void viewMoved();
    void press(QPointF at, Qt::MouseButton button);
    void move(QPointF at);
    void release();
    int slidePage() const;
    Board::Slide current() const;
    QTransform toScreen() const;
    void pointAt(QPointF screen);
    void addTrail(QPointF p);

    QPointer<Board> m_board;
    int m_slide = 0;
    QString m_mode = QStringLiteral("laser");
    bool m_dark = false;
    QString m_normalFont = QStringLiteral("Inter"), m_handFont = QStringLiteral("Caveat");
    QColor m_laser = QColor(0xEF, 0x44, 0x44);
    Renderer m_renderer;
    struct TrailPoint { QPointF at; qint64 ms; };
    QList<TrailPoint> m_trail;
    QPointF m_dot;
    bool m_showDot = false;
    QElapsedTimer m_clock;
    QTimer m_fade;
    QList<QList<QPointF>> m_ink;     // the presenter's pen, in board pixels, this slide only
    QImage m_slideCache;             // the slide as drawn, so the laser only repaints itself
    QString m_cacheKey;
    bool m_inking = false;
    bool m_pointerHidden = false;
    int m_reapplied = 0;
    QElapsedTimer m_reapplyClock;
    QRectF m_barArea;
    qreal m_zoom = 1;
    QPointF m_centre;                 // asked for; centre() keeps the slide on the screen
    bool m_moving = false;            // the middle button (or two fingers) moving a zoomed slide
    QPointF m_movedFrom;
    QList<int> m_pinchIds;            // the two fingers zooming
    qreal m_pinchDist = 0;
    QPointF m_pinchMid;
    int m_finger = -1;                // one finger on a touch screen: the mouse
};
}
