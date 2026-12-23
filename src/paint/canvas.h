#pragma once
// The picture on screen: zoom and pan (Ctrl+wheel, pinch, the middle button,
// Space), every tool's pointer work, pen pressure from tablets, the marching
// ants, the picture's own shadow and see-through checks, the brush's outline
// under the pointer, Turn or resize's handles, the crop frame, and tidy
// shapes (a brush stroke held still at its end for 0.6 s).
#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QPolygonF>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class QTabletEvent;
class QWindow;

namespace Paint
{
class Document;
class PaintApp;

class Canvas : public QQuickPaintedItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(PaintCanvas)
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY toolChanged)
    Q_PROPERTY(qreal zoom READ zoom NOTIFY viewChanged)
    Q_PROPERTY(int zoomPercent READ zoomPercent NOTIFY viewChanged)
    Q_PROPERTY(QRectF pictureRect READ pictureRect NOTIFY viewChanged)          // item pixels
    Q_PROPERTY(QRectF selectionRect READ selectionRect NOTIFY selectionRectChanged)
    Q_PROPERTY(QPoint pointer READ pointer NOTIFY pointerChanged)               // picture pixels
    Q_PROPERTY(bool pointerInside READ pointerInside NOTIFY pointerChanged)
    Q_PROPERTY(bool split READ split WRITE setSplit NOTIFY splitChanged)        // before and after
    Q_PROPERTY(qreal splitAt READ splitAt WRITE setSplitAt NOTIFY splitChanged) // 0..1 across the picture
    Q_PROPERTY(bool monoLook READ monoLook WRITE setMonoLook NOTIFY lookChanged)
    Q_PROPERTY(bool squareLook READ squareLook WRITE setSquareLook NOTIFY lookChanged)
    Q_PROPERTY(QColor inkColour READ inkColour WRITE setInkColour NOTIFY lookChanged)   // the one-bit theme's outline
    Q_PROPERTY(bool transforming READ transforming NOTIFY transformingChanged)
    Q_PROPERTY(bool cropping READ cropping NOTIFY cropChanged)
    Q_PROPERTY(QSize cropSize READ cropSize NOTIFY cropChanged)
    Q_PROPERTY(bool tabletSeen READ tabletSeen NOTIFY tabletSeenChanged)

  public:
    explicit Canvas(QQuickItem *parent = nullptr);
    ~Canvas() override;

    QString tool() const { return m_tool; }
    void setTool(const QString &tool);
    qreal zoom() const { return m_zoom; }
    int zoomPercent() const { return int(std::lround(m_zoom * 100)); }
    QRectF pictureRect() const;
    QRectF selectionRect() const;
    QPoint pointer() const { return m_pointerDoc; }
    bool pointerInside() const { return m_pointerInside; }
    bool split() const { return m_split; }
    void setSplit(bool on);
    qreal splitAt() const { return m_splitAt; }
    void setSplitAt(qreal f);
    bool monoLook() const { return m_mono; }
    void setMonoLook(bool on);
    bool squareLook() const { return m_square; }
    void setSquareLook(bool on);
    QColor inkColour() const { return m_ink; }
    void setInkColour(const QColor &c);
    bool transforming() const { return m_transforming; }
    bool cropping() const { return !m_crop.isEmpty(); }
    QSize cropSize() const { return m_crop.size(); }
    bool tabletSeen() const { return m_tabletSeen; }

    void paint(QPainter *painter) override;

    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void zoomTo(qreal percent);
    Q_INVOKABLE void fit();
    Q_INVOKABLE QPointF toItem(qreal docX, qreal docY) const;
    Q_INVOKABLE QPointF toDoc(qreal itemX, qreal itemY) const;
    Q_INVOKABLE void startTransform();          // Turn or resize
    Q_INVOKABLE void finishTransform(bool keep);
    Q_INVOKABLE void applyCrop();
    Q_INVOKABLE void cancelCrop();
    Q_INVOKABLE bool dropLasso();               // Esc: a lasso being drawn goes (true when there was one)
    Q_INVOKABLE QPoint visibleCentre() const;   // the middle of what's on screen, picture pixels
    // For --screenshot: where the pointer seems to be, and a tablet seen
    Q_INVOKABLE void showPointerAt(qreal docX, qreal docY);
    Q_INVOKABLE void pretendTablet();
    // For tests: a stroke as if drawn, with the hold at its end (tidy shapes)
    Q_INVOKABLE bool drawStroke(const QVariantList &points, bool holdAtEnd);

  signals:
    void toolChanged();
    void viewChanged();
    void selectionRectChanged();
    void pointerChanged();
    void splitChanged();
    void lookChanged();
    void transformingChanged();
    void cropChanged();
    void tabletSeenChanged();
    void textRequested(QPointF docPos, QPointF itemPos);
    void colourPicked(const QColor &colour);
    void blocked(const QString &why);               // the layer is locked or hidden
    void tidied(const QString &shapeName);          // circle, square, arrow…
    void message(const QString &text);
    void touched();                                 // pressed: pop-ups over the picture close

  protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void hoverLeaveEvent(QHoverEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void touchEvent(QTouchEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    // Qt's own forgets "all of it" when a patch is asked for before the next frame
    // (QQuickPaintedItem::update): only the patch under the pointer was painted, on
    // an empty surface. So "all of it" is said as a patch too.
    void update(const QRect &patch = QRect()) { QQuickPaintedItem::update(patch.isNull() ? boundingRect().toAlignedRect() : patch); }
    bool eventFilter(QObject *watched, QEvent *e) override;

  private:
    Document *doc() const;
    void press(QPointF pos, Qt::MouseButton button, Qt::KeyboardModifiers mods, qreal pressure, bool tablet, bool eraserEnd);
    void move(QPointF pos, Qt::KeyboardModifiers mods, qreal pressure);
    void release(QPointF pos, Qt::KeyboardModifiers mods);
    void setPointer(QPointF itemPos, bool inside);
    void holdCheck();
    void zoomAround(qreal factor, QPointF itemPos);
    void setZoom(qreal z, QPointF anchorItem);
    void clampOffset();
    QRectF docToItem(const QRectF &r) const;
    QTransform view() const;
    void updateCursor();
    void updateDoc(const QRect &docRect);
    qreal brushRadiusItem() const;
    bool paintsWithBrush() const;
    void docSizeChanged();
    const QImage &pictureAt(qreal zoom);     // the picture, or a smaller copy of it when shown small
    // Turn or resize
    enum class Grip { None, Move, Rotate, Corner };
    Grip gripAt(QPointF itemPos, int *corner) const;
    QTransform floatTransform() const;
    QPolygonF floatCorners() const;     // item pixels
    void applyFloat();

    QString m_tool = QStringLiteral("brush");
    qreal m_zoom = 1;
    QPointF m_offset;                   // the picture's top-left, item pixels
    bool m_fitted = true;               // follows the window until zoomed by hand
    QPoint m_pointerDoc;
    QPointF m_pointerItem;
    bool m_pointerInside = false;
    bool m_split = false;
    qreal m_splitAt = 0.5;
    bool m_mono = false, m_square = false;
    QColor m_ink = Qt::black;

    // What a press started
    enum class Action { None, Paint, Shape, RectSelect, Lasso, Move, Pan, Crop, CropMove, Grip, Picker };
    Action m_action = Action::None;
    Qt::MouseButton m_button = Qt::NoButton;
    QPointF m_pressItem, m_lastItem, m_pressDoc;
    QPolygonF m_lasso;
    QRectF m_rubber;                    // a rectangle being drawn, picture pixels
    QRect m_crop;
    QPointF m_cropGrab;
    bool m_spaceDown = false;
    bool m_eraserEnd = false;
    QString m_toolBeforePicker;

    // Turn or resize
    bool m_transforming = false;
    QPointF m_tOffset;
    qreal m_tScaleX = 1, m_tScaleY = 1, m_tAngle = 0;
    Grip m_grip = Grip::None;
    int m_gripCorner = -1;
    QPointF m_gripStartOffset;

    // Tidy shapes: the pen held still at the end of a stroke
    QTimer m_hold;
    QPointF m_holdAnchor;
    bool m_holdArmed = false;

    // The picture at a half, a quarter and an eighth, kept up to date where it
    // changes: drawn small from the full size, a big photo would shimmer
    QImage m_mips[3];
    QRect m_mipDirty;

    // Marching ants
    QTimer m_ants;
    qreal m_antsPhase = 0;

    // Tablets (pressure), and two-finger pinch
    QPointer<QWindow> m_filtered;
    bool m_tabletSeen = false, m_tabletDown = false;
    qreal m_pinchStart = 0, m_pinchZoom = 1;
    QPointF m_pinchCentre;
};
}
