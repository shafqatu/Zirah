#pragma once
// The endless board on screen: pan and zoom (wheel, Ctrl+wheel, pinch, the
// hand), the dot grid, every tool, selection with handles (move, resize,
// turn), arrows that join shapes, shape detection on the pen, tablet
// pressure, the eraser, cropping pictures, and the editing commands
// (style, order, group, lock, align, clipboard, mind map).
#include "board.h"
#include "mermaid.h"
#include "render.h"

#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QHash>
#include <QQuickPaintedItem>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QTabletEvent;

namespace Wb
{
class Canvas : public QQuickPaintedItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(BoardCanvas)
    Q_PROPERTY(Wb::Board *board READ board WRITE setBoard NOTIFY boardChanged)
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY toolChanged)
    Q_PROPERTY(bool detectShapes READ detectShapes WRITE setDetectShapes NOTIFY optionsChanged)
    Q_PROPERTY(bool pressure READ pressure WRITE setPressure NOTIFY optionsChanged)
    Q_PROPERTY(bool smoothLines READ smoothLines WRITE setSmoothLines NOTIFY optionsChanged)
    Q_PROPERTY(bool grid READ grid WRITE setGrid NOTIFY optionsChanged)
    Q_PROPERTY(bool darkPaper READ darkPaper WRITE setDarkPaper NOTIFY lookChanged)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY lookChanged)
    Q_PROPERTY(bool squareHandles READ squareHandles WRITE setSquareHandles NOTIFY lookChanged)
    Q_PROPERTY(QString normalFont READ normalFont WRITE setNormalFont NOTIFY lookChanged)
    Q_PROPERTY(QString handFont READ handFont WRITE setHandFont NOTIFY lookChanged)
    Q_PROPERTY(qreal zoom READ zoom NOTIFY viewChanged)
    Q_PROPERTY(int zoomPercent READ zoomPercent NOTIFY viewChanged)
    Q_PROPERTY(QRectF viewArea READ viewArea NOTIFY viewChanged)                    // the board in view
    // Following someone on a shared board: the part of the board they see,
    // kept in view (fitted, again when this one is resized). Moving the view
    // oneself stops it (brokeAway). Empty: not following.
    Q_PROPERTY(QRectF followArea READ followArea WRITE setFollowArea NOTIFY followAreaChanged)
    Q_PROPERTY(QVariantMap defaults READ defaults WRITE setDefaults NOTIFY defaultsChanged)
    Q_PROPERTY(QVariantList selection READ selection NOTIFY selectionChanged)
    Q_PROPERTY(int selectionCount READ selectionCount NOTIFY selectionChanged)
    Q_PROPERTY(QString selectionType READ selectionType NOTIFY selectionChanged)     // "", a type's name, or "mixed"
    Q_PROPERTY(QString selectionLabel READ selectionLabel NOTIFY selectionChanged)   // "Rectangle"
    Q_PROPERTY(QVariantMap selectionStyle READ selectionStyle NOTIFY selectionChanged)
    Q_PROPERTY(bool selectionLocked READ selectionLocked NOTIFY selectionChanged)
    Q_PROPERTY(bool selectionGrouped READ selectionGrouped NOTIFY selectionChanged)
    Q_PROPERTY(QRectF selectionBox READ selectionBox NOTIFY selectionBoxChanged)     // item pixels
    Q_PROPERTY(bool cropping READ cropping NOTIFY croppingChanged)
    Q_PROPERTY(int editingId READ editingId NOTIFY editingChanged)
    Q_PROPERTY(QString hint READ hint NOTIFY hintChanged)                          // a chip near the pointer
    Q_PROPERTY(QPointF hintAt READ hintAt NOTIFY hintChanged)
    Q_PROPERTY(bool tabletSeen READ tabletSeen NOTIFY tabletSeenChanged)
    // The Mermaid diagram the selection is in (its block outline and toolbar show)
    Q_PROPERTY(int diagramId READ diagramId NOTIFY selectionChanged)
    Q_PROPERTY(bool diagramWhole READ diagramWhole NOTIFY selectionChanged)        // all of it, not one of its shapes
    Q_PROPERTY(QRectF diagramBox READ diagramBox NOTIFY selectionBoxChanged)       // item pixels
    Q_PROPERTY(QString diagramName READ diagramName NOTIFY selectionChanged)
    Q_PROPERTY(bool diagramSketchy READ diagramSketchy NOTIFY selectionChanged)
    // The part selected (canvasparts.cpp): {part, name, keys, settings, ref}; or a wire's {bus}; empty: neither
    Q_PROPERTY(QVariantMap partInfo READ partInfo NOTIFY selectionChanged)

  public:
    explicit Canvas(QQuickItem *parent = nullptr);
    ~Canvas() override;

    Board *board() const { return m_board; }
    void setBoard(Board *board);
    QString tool() const { return m_tool; }
    void setTool(const QString &tool);
    bool detectShapes() const { return m_detect; }
    void setDetectShapes(bool on);
    bool pressure() const { return m_pressure; }
    void setPressure(bool on);
    bool smoothLines() const { return m_smooth; }
    void setSmoothLines(bool on);
    bool grid() const { return m_grid; }
    void setGrid(bool on);
    bool darkPaper() const { return m_look.darkPaper; }
    void setDarkPaper(bool dark);
    QColor accent() const { return m_accent; }
    void setAccent(const QColor &c);
    bool squareHandles() const { return m_square; }
    void setSquareHandles(bool on);
    QString normalFont() const { return m_look.normalFont; }
    void setNormalFont(const QString &f);
    QString handFont() const { return m_look.handFont; }
    void setHandFont(const QString &f);
    qreal zoom() const { return m_zoom; }
    int zoomPercent() const { return int(std::lround(m_zoom * 100)); }
    QRectF viewArea() const;
    QRectF followArea() const { return m_follow; }
    void setFollowArea(const QRectF &area);
    QVariantMap defaults() const { return m_defaults; }
    void setDefaults(const QVariantMap &map);
    QVariantList selection() const;
    int selectionCount() const { return int(m_sel.size()); }
    QString selectionType() const;
    QString selectionLabel() const;
    QVariantMap selectionStyle() const;
    bool selectionLocked() const;
    bool selectionGrouped() const;
    QRectF selectionBox() const;
    bool cropping() const { return m_cropId != 0; }
    int editingId() const { return m_editingId; }
    QString hint() const { return m_hint; }
    QPointF hintAt() const { return m_hintAt; }
    bool tabletSeen() const { return m_tabletSeen; }
    QList<int> selectedIds() const { return m_sel; }
    // ---- for AI apps (aibridge.h) ----
    Element styleFor(Type type) const { return styled(type); }      // new things' look, as the person set it
    QRectF visibleArea() const;                                      // the board in sight (board pixels)
    void bringIntoView(const QList<int> &ids, bool select);          // zoomed out to fit if need be, never in
    // What an AI changed lately: drawn with a soft glow
    Q_INVOKABLE void setGlow(const QVariantList &ids);
    const Look &look() const { return m_look; }
    int diagramId() const;
    bool diagramWhole() const;
    QRectF diagramBox() const;
    QString diagramName() const;
    bool diagramSketchy() const;

    void paint(QPainter *painter) override;

    // ---- view ------------------------------------------------------------------
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void zoomTo(qreal percent);
    Q_INVOKABLE void showEverything();
    Q_INVOKABLE void centreOn(qreal boardX, qreal boardY);
    Q_INVOKABLE QPointF toBoard(qreal x, qreal y) const;
    Q_INVOKABLE QPointF toItem(qreal bx, qreal by) const;
    Q_INVOKABLE QRectF itemRectOf(int id) const;     // an element's drawn bounds on screen

    // ---- editing ----------------------------------------------------------------
    Q_INVOKABLE void setStyle(const QString &key, const QVariant &value);   // the selection's, and the next shapes'
    Q_INVOKABLE void undo();
    Q_INVOKABLE void keepAsDrawn();                    // the shape just tidied goes back to the drawing
    Q_INVOKABLE void redo();
    Q_INVOKABLE void deleteSelected();
    Q_INVOKABLE void duplicate();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void selectIds(const QVariantList &ids);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void group();
    Q_INVOKABLE void ungroup();
    Q_INVOKABLE void toggleLock();
    Q_INVOKABLE void bringToFront();
    Q_INVOKABLE void sendToBack();
    Q_INVOKABLE void bringForward();
    Q_INVOKABLE void sendBackward();
    Q_INVOKABLE void align(const QString &how);        // left hcentre right top vcentre bottom hspread vspread
    Q_INVOKABLE void copy();
    Q_INVOKABLE void cut();
    Q_INVOKABLE void paste();
    Q_INVOKABLE bool copyAsPicture();                  // the selection, or the whole board
    Q_INVOKABLE void editText(int id = 0);             // the selected element's words
    Q_INVOKABLE QVariantMap editInfo() const;          // where and how the words editor goes
    Q_INVOKABLE void finishEdit(const QString &text);
    Q_INVOKABLE void cancelEdit();
    Q_INVOKABLE void addMindIdea(bool beside);         // Tab: a branch; Enter: one beside it
    Q_INVOKABLE void startCrop();
    Q_INVOKABLE void endCrop();
    Q_INVOKABLE void drawOnPicture();
    Q_INVOKABLE bool addPictureFile(const QString &pathOrUrl, qreal x = -1, qreal y = -1);
    Q_INVOKABLE bool addPictureImage(const QImage &image, qreal x = -1, qreal y = -1);
    bool addPictureBytes(const QByteArray &data, qreal x = -1, qreal y = -1);
    Q_INVOKABLE void addSymbol(const QString &id, qreal x = -1, qreal y = -1);

    // ---- the Shapes library and parts (canvasparts.cpp) --------------------------------
    // The library's items: all of them, or the best matches for `query` ({id, part, name, category, settings})
    Q_INVOKABLE QVariantList shapeItems(const QString &query = QString()) const;
    Q_INVOKABLE QStringList shapeCategories() const;
    // Puts an item on the board, centred at x, y (item pixels; -1: the middle of the view). Dropped on a
    // wire, a part with an input and an output goes into it. Returns its id (0: no such item).
    Q_INVOKABLE int addItem(const QString &id, qreal x = -1, qreal y = -1, const QVariantMap &settings = {});
    Q_INVOKABLE void rotateSelection(qreal degrees);
    Q_INVOKABLE void flipSelection(bool horizontal);
    Q_INVOKABLE void setPartSetting(const QString &key, const QVariant &value);   // the selected parts' (or wires' "bus")
    Q_INVOKABLE void setPartText(const QString &text);  // a timing diagram's text: it redraws, and takes the size it needs
    QVariantMap partInfo() const;
    Q_INVOKABLE void addFrame();
    Q_INVOKABLE void applyTemplate(const QString &name);
    Q_INVOKABLE void renameFrame(int id, const QString &name);
    Q_INVOKABLE void moveFrame(int id, int toIndex);   // in the slide order
    Q_INVOKABLE void focusFrame(int id);
    Q_INVOKABLE void deleteFrame(int id);

    // ---- Mermaid diagrams (canvasmermaid.cpp) ---------------------------------------
    Mermaid::Options mermaidOptions() const;           // the type words are measured in
    // A new diagram from Mermaid text, its top-left at x, y (item pixels; -1: the middle of the view).
    // sketchy: 1, 0, or -1 for the style of the next shapes. Returns its id (linked) or 0.
    Q_INVOKABLE int addDiagram(const QString &text, qreal x = -1, qreal y = -1, bool linked = true, int sketchy = -1);
    Q_INVOKABLE void redrawDiagram(int id, const QString &text);    // the editor: typing makes one undo step
    Q_INVOKABLE QString diagramText(int id) const;
    Q_INVOKABLE void setDiagramStyle(int id, bool sketchy);
    Q_INVOKABLE void makeDiagramPlain(int id);
    Q_INVOKABLE bool copyDiagramText(int id);
    Q_INVOKABLE void selectDiagram(int id);
    Q_INVOKABLE void showDiagram(int id);              // all of it in view, with room for its tab and toolbar
    Q_INVOKABLE bool pasteMermaid();                   // Ctrl+Shift+V: the clipboard's text as a diagram
    Q_INVOKABLE void pasteAsTextInstead();             // the diagram just pasted becomes words instead

    static qreal roughFor(const QString &level);
    static qreal widthFor(const QString &name);
    static qreal penWidthFor(const QString &name);
    static qreal sizeFor(const QString &name);

  signals:
    void shapesRequested();      // S: the Shapes library
    void waveTextRequested();    // a timing diagram double-clicked: its text, to edit
    void quickAddRequested(qreal x, qreal y);    // / or Ctrl+K: a part by name, put where the pointer is (item pixels)
    void boardChanged();
    void toolChanged();
    void optionsChanged();
    void lookChanged();
    void viewChanged();
    void defaultsChanged();
    void selectionChanged();
    void selectionBoxChanged();
    void croppingChanged();
    void editingChanged();
    void hintChanged();
    void tabletSeenChanged();
    void shapeDetected(const QString &name, qreal x, qreal y);       // where to show the chip (item pixels)
    void contextMenuRequested(qreal x, qreal y, bool onSelection);
    void toolDone();                                                  // a shape was drawn: back to Select
    void message(const QString &text);
    void diagramPasted(int id);                                       // plain Ctrl+V of Mermaid text
    void diagramEditRequested(int id);                                // double-click: its text in the editor
    void mermaidMenuRequested();                                      // M
    void followAreaChanged();
    void brokeAway();                                                 // the view moved while following
    // Where the pointer is on the board (board points), for others on a shared board
    void pointerMoved(qreal x, qreal y);
    void pointerLeft();

  protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void touchEvent(QTouchEvent *e) override;
    void mouseUngrabEvent() override;
    void touchUngrabEvent() override;
    void focusOutEvent(QFocusEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    bool event(QEvent *e) override;
    bool eventFilter(QObject *watched, QEvent *e) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

  private:
    bool mayCopy();
    enum class Drag { None, Pan, Marquee, Move, Resize, Rotate, Create, CreateLinear, Draw, Erase, EndPoint, Bend, Crop, Pinch };
    struct Handle { int kind = -1; QPointF at; };   // kind: 0..7 box handles (NW N NE E SE S SW W), 8 turn, 9 start, 10 end, 11 bend
    // Where an arrow end joins a shape: its spot on the outline (a fraction of
    // the box), that spot on the board, and whether it was pressed well inside
    struct Target { int id = 0; QPointF at; QPointF point; bool deep = false; };

    void press(QPointF pos, Qt::MouseButton button, Qt::KeyboardModifiers mods, qreal pressure, bool tablet, bool eraserEnd);
    void move(QPointF pos, Qt::KeyboardModifiers mods, qreal pressure, bool tablet);
    void release(QPointF pos, Qt::KeyboardModifiers mods);
    bool onItem(QPointF pos) const;               // a press here takes hold of something (not the empty board)
    bool heldByMouse() const;                     // the gesture in progress is a mouse button's
    void letGo();                                 // its release won't come: it ends where it got to
    void endLost();                               // a pen or finger whose end never came
    void dropGesture();                           // taken away (Esc, a pinch, the desktop): as if it never was
    void openAt(QPointF pos);                     // a double-click: words, a diagram's text, cropping
    void finishStroke(Qt::KeyboardModifiers mods);
    bool mergeHead(const QList<QPointF> &stroke, int strokeId);
    void finishCreate(Qt::KeyboardModifiers mods);
    void updateHover(QPointF pos);
    void restoreCursor();

    QPointF boardAt(QPointF itemPos) const;
    QPointF itemAt(QPointF boardPos) const;
    qreal tol() const { return 6 / m_zoom; }
    int elementAt(QPointF b, bool includeLocked = true) const;
    bool hits(const Element &e, QPointF b, qreal t) const;
    QList<int> withGroups(const QList<int> &ids) const;
    void setSelection(const QList<int> &ids);
    void pruneSelection();
    QRectF selectionBounds() const;               // board, axis-aligned
    QList<Handle> handles() const;
    int handleAt(QPointF itemPos) const;
    Target bindTarget(QPointF b, int exclude, const QPointF *toward = nullptr) const;
    QList<int> movingSet() const;                 // selection plus frames' contents and mind map branches
    void applyMove(QPointF delta);
    void applyResize(QPointF b, Qt::KeyboardModifiers mods);
    void applyRotate(QPointF b, Qt::KeyboardModifiers mods);
    void applyCrop(QPointF b);
    void eraseAlong(QPointF from, QPointF to);
    Element styled(Type type) const;              // a new element in the current style
    void createDefault(Type type, QPointF at);
    void setHint(const QString &text, QPointF at = QPointF());
    void zoomAt(qreal factor, QPointF itemPos);
    void setView(QPointF origin, qreal zoom);
    void fitFollowArea();
    void storeView();
    bool putPicture(const QString &pid, QSizeF size, qreal x, qreal y);
    QPointF freeSpot(QSizeF size) const;          // the centre of the nearest clear room for it, from the middle of the view
    void startEdit(int id, bool fresh);
    void fitText(Element &e) const;
    QImage renderSelection(qreal scale) const;
    void paintGrid(QPainter *p);
    void paintOverlay(QPainter *p);
    void paintHandle(QPainter *p, QPointF at, bool round, qreal size = 10) const;
    void boardChangedSlot();
    void pageShown();
    void emitSelection();
    int diagramOf(int id) const;                  // the Mermaid diagram an element belongs to (or is)
    QList<int> removeWithText(const QList<int> &ids);   // inside a step: diagrams' text follows
    void paintDiagramBlock(QPainter *p);

    QPointer<Board> m_board;
    Renderer m_renderer;
    Look m_look;
    QString m_tool = QStringLiteral("select");
    bool m_detect = true, m_pressure = true, m_smooth = true, m_grid = true;
    // Shape detection: the line it just made (a head drawn at an end of it in the
    // next few seconds joins it), a lone wing waiting for the other, and the step
    // "Keep as drawn" takes back
    struct Recent { int id = 0; qint64 at = 0; int wing = 0, wingEnd = -1, wingSide = 0; };
    Recent m_recentLine;
    int m_detectedStep = -1;
    QColor m_accent = QColor(0x25, 0x63, 0xEB);
    bool m_square = false;
    QPointF m_origin;            // the board point at the item's top-left
    qreal m_zoom = 1;
    bool m_viewSet = false;
    QRectF m_follow;             // followArea
    int m_shownPage = 0;         // the page in view
    QHash<int, std::pair<QPointF, qreal>> m_pageViews;   // where each page was last seen, and how big
    bool m_fitting = false;      // the view moving to the follow area, not by hand
    QVariantMap m_defaults;
    QList<int> m_glow;               // changed by an AI just now (a soft glow)
    QList<int> m_sel;

    // the gesture in progress
    Drag m_drag = Drag::None;
    QPointF m_pressItem, m_pressBoard, m_lastItem, m_lastBoard;
    Qt::MouseButton m_button = Qt::NoButton;
    int m_handle = -1;
    int m_activeId = 0;          // the element being made or changed
    QList<Element> m_snapshot;   // the moving elements as they were at the press
    QRectF m_startBounds;
    qreal m_startAngle = 0;
    bool m_moved = false;
    bool m_double = false;       // this press is a double-click's second: it opens on release, unless it became a drag
    QList<QPointF> m_stroke;
    QList<qreal> m_strokePressure;
    bool m_strokeHasPressure = false;
    QSet<int> m_erasing;
    QRectF m_marquee;            // board
    QList<int> m_marqueeBase;
    Target m_target;             // where an arrow end would join
    bool m_startDeep = false;    // the arrow being drawn was started well inside a shape
    int m_hoverShape = 0;        // a shape whose joining points show
    int m_hoverPart = 0;         // a part under the pointer: its pins show
    Target pinTarget(QPointF board) const;          // a part's pin within reach of the pointer
    QString nextRef(const QString &prefix) const;   // U4, R2…
    bool insertIntoWire(int partId);
    bool m_space = false;
    int m_cropId = 0;
    int m_drawOnPicture = 0;
    int m_enterOnClick = 0;      // a click (no drag) on this shape of a whole diagram: just that shape
    int m_pastedDiagram = 0;     // the diagram the last Ctrl+V made
    QString m_pastedText;
    QRectF m_diagramTab;         // the block's name tab (item pixels): pressing it takes the whole diagram
    int m_editingId = 0;
    bool m_editFresh = false;
    QString m_hint;
    QPointF m_hintAt;
    QPointF m_pointer;           // last pointer position (item)
    bool m_pointerInside = false;
    bool m_tabletDown = false;
    qint64 m_heardAt = 0;        // when the pen or finger that's down last said something
    bool m_tabletSeen = false;
    bool m_eraserEnd = false;
    QPointer<QQuickWindow> m_filtered;
    // fingers
    int m_finger = -1;           // the one that acts as the mouse (its point's id)
    qint64 m_tapAt = 0;          // the last tap: a second one close by is a double-click
    QPointF m_tapPos;
    QList<int> m_pinchIds;
    qreal m_pinchDist = 0;
    QPointF m_pinchMid;
    qreal m_pinchZoom = 1;
    QPointF m_pinchOrigin;
};
}
