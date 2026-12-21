#pragma once
// DrawCanvas: the drawing on screen, and drawing on it. It shows a
// DrawDocument through the same renderer that saves it, with zoom and
// panning, and turns pointer and keys into marks: drawing, selecting,
// moving, resizing and turning them, typing text, undo and redo.
#include "drawdocument.h"
#include "renderer.h"

#include <QPointer>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include <functional>

class DrawCanvas : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(DrawDocument *document READ document WRITE setDocument NOTIFY documentChanged)
    // select, crop, arrow, line, rect, ellipse, triangle, diamond, pen, highlighter,
    // text, step, blur, pixelate, spotlight, magnify, pan
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY toolChanged)
    // The look of new marks (and of the selected one, when changed)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    Q_PROPERTY(qreal lineWidth READ lineWidth WRITE setLineWidth NOTIFY lineWidthChanged)   // screen pixels: 2, 4, 7…
    Q_PROPERTY(QString fill READ fill WRITE setFill NOTIFY fillChanged)                    // none, solid, semi
    Q_PROPERTY(QString style READ style WRITE setStyle NOTIFY styleChanged)                // normal, sketchy
    Q_PROPERTY(bool shapeDetection READ shapeDetection WRITE setShapeDetection NOTIFY shapeDetectionChanged)
    // The view
    Q_PROPERTY(qreal zoom READ zoom WRITE setZoom NOTIFY viewChanged)                // item pixels per document pixel
    Q_PROPERTY(bool fit READ fit WRITE setFit NOTIFY viewChanged)
    Q_PROPERTY(qreal zoomPercent READ zoomPercent NOTIFY viewChanged)                // 100 = the shot's own size
    Q_PROPERTY(qreal originX READ originX NOTIFY viewChanged)                        // where document (0, 0) is
    Q_PROPERTY(qreal originY READ originY NOTIFY viewChanged)
    Q_PROPERTY(qreal padding READ padding WRITE setPadding NOTIFY viewChanged)        // room around a fitted page
    Q_PROPERTY(bool interactive READ interactive WRITE setInteractive NOTIFY interactiveChanged)
    // Theme colours for handles and the page's shadow (the marks keep their own colours)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY lookChanged)
    Q_PROPERTY(bool squareHandles READ squareHandles WRITE setSquareHandles NOTIFY lookChanged)
    Q_PROPERTY(bool pageShadow READ pageShadow WRITE setPageShadow NOTIFY lookChanged)
    // Selection
    Q_PROPERTY(int selectedId READ selectedId NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedKind READ selectedKind NOTIFY selectionChanged)
    Q_PROPERTY(QRectF selectionRect READ selectionRect NOTIFY selectionRectChanged)   // item pixels
    Q_PROPERTY(bool editingText READ editingText NOTIFY editingChanged)

  public:
    explicit DrawCanvas(QQuickItem *parent = nullptr);
    ~DrawCanvas() override;

    DrawDocument *document() const { return m_doc; }
    void setDocument(DrawDocument *doc);
    QString tool() const { return m_tool; }
    void setTool(const QString &tool);
    QColor color() const { return m_color; }
    void setColor(const QColor &c);
    qreal lineWidth() const { return m_lineWidth; }
    void setLineWidth(qreal w);
    QString fill() const { return m_fill; }
    void setFill(const QString &f);
    QString style() const { return m_style; }
    void setStyle(const QString &s);
    bool shapeDetection() const { return m_shapeDetection; }
    void setShapeDetection(bool on);
    qreal zoom() const { return m_zoom; }
    void setZoom(qreal z);
    bool fit() const { return m_fit; }
    void setFit(bool on);
    qreal zoomPercent() const;
    qreal originX() const { return m_origin.x(); }
    qreal originY() const { return m_origin.y(); }
    qreal padding() const { return m_padding; }
    void setPadding(qreal p);
    bool interactive() const { return m_interactive; }
    void setInteractive(bool on);
    QColor accent() const { return m_accent; }
    void setAccent(const QColor &c);
    bool squareHandles() const { return m_squareHandles; }
    void setSquareHandles(bool on);
    bool pageShadow() const { return m_pageShadow; }
    void setPageShadow(bool on);
    int selectedId() const { return m_selected; }
    QString selectedKind() const;
    QRectF selectionRect() const;
    bool editingText() const { return m_editing >= 0; }

    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void deleteSelected();
    Q_INVOKABLE void duplicateSelected();
    Q_INVOKABLE void bringToFront();
    Q_INVOKABLE void sendToBack();
    Q_INVOKABLE void selectMark(int id);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void finishEditing();
    Q_INVOKABLE void editText(int id);
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void zoomTo(qreal percent);                // 100 = the shot's own size
    Q_INVOKABLE void fitToView() { setFit(true); }
    Q_INVOKABLE QPointF mapFromDocument(qreal x, qreal y) const;
    Q_INVOKABLE QPointF mapToDocument(qreal x, qreal y) const;
    Q_INVOKABLE QRectF mapRectFromDocument(const QRectF &r) const;

    void paint(QPainter *painter) override;

  signals:
    void documentChanged();
    void toolChanged();
    void colorChanged();
    void lineWidthChanged();
    void fillChanged();
    void styleChanged();
    void shapeDetectionChanged();
    void viewChanged();
    void interactiveChanged();
    void lookChanged();
    void selectionChanged();
    void selectionRectChanged();
    void editingChanged();
    void markCreated(int id, const QString &kind);
    void shapeRecognized(const QString &name);
    void contextMenuRequested(qreal x, qreal y, int id);
    void escapePressed();

  protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void inputMethodEvent(QInputMethodEvent *e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
    bool event(QEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;

  private:
    enum class HandleType { None, Corner, Edge, Rotate, Point, Mid, Spot };
    struct Handle { HandleType type = HandleType::None; int index = 0; QPointF at; };
    enum class Drag { None, Create, Move, Resize, Pan };

    void documentChangedLater();
    bool bounded() const;
    QRectF docBounds() const;
    void updateFit();
    void clampView();
    void zoomAround(qreal factor, QPointF itemPoint);
    QPointF toDoc(QPointF item) const { return (item - m_origin) / m_zoom; }
    QPointF toItem(QPointF doc) const { return doc * m_zoom + m_origin; }
    QTransform docToItem() const;
    qreal unit() const;

    int hitTest(QPointF doc, bool includeCrop) const;
    bool hits(const ZirahDraw::Mark &m, QPointF doc, qreal tolerance) const;
    QList<Handle> handles(const ZirahDraw::Mark &m) const;
    Handle handleAt(QPointF item) const;
    void updateCursor(QPointF item, Qt::KeyboardModifiers mods);

    void beginCreate(QPointF doc, Qt::KeyboardModifiers mods);
    void updateCreate(QPointF doc, Qt::KeyboardModifiers mods);
    void finishCreate();
    void dragHandle(QPointF doc, Qt::KeyboardModifiers mods);
    void moveSelected(QPointF delta);
    ZirahDraw::Mark styledMark(ZirahDraw::Kind kind) const;
    void applyToSelected(const std::function<void(ZirahDraw::Mark &)> &change);
    void syncFromSelection();
    void select(int id);

    void startEditing(int id, int caret, bool continueChange);
    void insertText(const QString &s);
    void setCaret(int pos);
    void moveCaretLine(int dir);

    QPointer<DrawDocument> m_doc;
    DrawDocument *m_ownDoc = nullptr;
    ZirahDraw::Renderer m_renderer;
    QString m_tool = QStringLiteral("select");
    QColor m_color = QColor(0xDC, 0x26, 0x26);
    QHash<QString, QColor> m_toolColors;   // the highlighter keeps its own colour
    qreal m_lineWidth = 4;
    QString m_fill = QStringLiteral("none");
    QString m_style = QStringLiteral("normal");
    bool m_shapeDetection = true;
    bool m_syncing = false;

    qreal m_zoom = 1;
    QPointF m_origin;
    bool m_fit = true;
    qreal m_padding = 28;
    bool m_interactive = true;
    QColor m_accent = QColor(0x25, 0x63, 0xEB);
    bool m_squareHandles = false;
    bool m_pageShadow = true;

    int m_selected = -1;
    Drag m_drag = Drag::None;
    Handle m_handle;
    ZirahDraw::Mark m_original;
    QPointF m_pressDoc, m_pressItem, m_lastItem;
    int m_creating = -1;
    bool m_spaceHeld = false;
    bool m_panOnEmpty = false;

    int m_editing = -1;
    int m_caret = 0;
    bool m_caretOn = true;
    QTimer m_caretTimer;

    QImage m_scaledBg;
    qint64 m_scaledKey = 0;
    QRectF m_lastSelectionRect;
};
