#pragma once
// A picture in Paint: its layers (bottom first), the selection, the history,
// and the picture as shown (every visible layer mixed in its blend mode),
// kept up to date only where something changed.
//
// Undo keeps patches: for a stroke, the pixels of the rectangle it touched as
// they were and as they became, never whole layers. Whole layers are kept only
// where the change is the whole layer (adding, deleting, joining, cropping).
#include "brush.h"
#include "pixels.h"

#include <QObject>
#include <QPainterPath>
#include <QPolygonF>
#include <QTransform>

namespace ZirahDraw::Shapes { struct Result; }

namespace Paint
{
struct Layer {
    quint32 id = 0;
    QString name;
    QImage image;               // ARGB32_Premultiplied, the document's size
    bool visible = true;
    bool locked = false;
    qreal opacity = 1;
    Blend blend = Blend::Normal;
};

struct LayerProps {
    QString name;
    bool visible = true;
    bool locked = false;
    qreal opacity = 1;
    Blend blend = Blend::Normal;
    bool operator==(const LayerProps &) const = default;
};

// One change inside an undo step
struct Change {
    enum class Type { Pixels, Props, Add, Remove, Move, Canvas, Selection };
    Type type = Type::Pixels;
    quint32 layer = 0;
    QRect rect;
    QImage before, after;               // Pixels: the rect's pixels; Selection: the hard mask's
    LayerProps propsBefore, propsAfter;
    int index = 0, toIndex = 0;         // Add, Remove: where; Move: from → to
    Layer whole;                        // Add, Remove: the layer itself
    QSize sizeBefore, sizeAfter;        // Canvas: every layer, before and after
    QList<Layer> layersBefore, layersAfter;
    bool hadSelection = false, hasSelection = false;   // Selection
    QPainterPath outlineBefore, outlineAfter;
    qint64 bytes() const;
};

struct Step {
    QString label;
    QList<Change> changes;
};

enum class ShapeKind { Rectangle, Ellipse, Line, Arrow, Triangle, Diamond };
enum class ShapeFill { Outline, Filled, Both };
QString shapeKindId(ShapeKind k);
ShapeKind shapeKindFromId(const QString &id);
QString shapeFillId(ShapeFill f);
ShapeFill shapeFillFromId(const QString &id);

class Document : public QObject
{
    Q_OBJECT

  public:
    explicit Document(QObject *parent = nullptr);

    // ---- the picture ----------------------------------------------------------------------
    QSize size() const { return m_size; }
    const QList<Layer> &layers() const { return m_layers; }
    int currentIndex() const { return m_current; }
    const Layer *current() const { return m_current >= 0 && m_current < m_layers.size() ? &m_layers[m_current] : nullptr; }
    int indexOf(quint32 id) const;
    const Layer *layerById(quint32 id) const;
    void setCurrent(int index);

    // A new picture of one layer (background: a colour, or transparent), no history
    void reset(QSize size, const QColor &background, const QString &layerName);
    // An opened picture's layers (bottom first), no history
    void load(QSize size, QList<Layer> layers, int current);
    quint32 newId() { return ++m_nextId; }

    QString path() const { return m_path; }
    void setPath(const QString &path);
    bool modified() const { return m_modified; }
    void setModified(bool on);

    // ---- the picture as shown -----------------------------------------------------------------
    const QImage &composite();                    // up to date
    QImage flattened() const;                     // a fresh copy of every visible layer mixed (saving)
    const QImage &compositeBefore();              // while previewing: without the preview
    void invalidate(const QRect &rect);

    // ---- history ----------------------------------------------------------------------------
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    QString undoLabel() const { return m_undo.isEmpty() ? QString() : m_undo.last().label; }
    QString redoLabel() const { return m_redo.isEmpty() ? QString() : m_redo.last().label; }
    int undoCount() const { return int(m_undo.size()); }
    qint64 historyBytes() const;                  // what undo and redo keep
    void undo();
    void redo();
    void push(Step step);                         // already done; becomes undoable
    void clearHistory();

    // ---- layers (each undoable) ---------------------------------------------------------------
    void addLayer(const QString &name);           // above the current one
    void addLayerWith(const Layer &layer, int index, const QString &label);
    void copyLayer(const QString &copyName);
    bool joinDown();                              // with the layer below; false when there's none
    bool deleteLayer();                           // false for the only layer
    void moveLayer(int from, int to);
    void setProps(int index, const LayerProps &props, const QString &label);
    // Opacity while a slider drags: shown at once, one undo step when it's let go
    void dragOpacity(int index, qreal opacity, bool done);
    static LayerProps propsOf(const Layer &l);

    // ---- selection -----------------------------------------------------------------------------
    bool hasSelection() const { return !m_selHard.isNull(); }
    const QImage &selectionMask() const { return m_selMask; }      // with its soft edge
    const QImage &selectionHard() const { return m_selHard; }
    const QPainterPath &selectionOutline() const { return m_selOutline; }
    QRect selectionBounds() const { return m_selBounds; }      // with the soft edge: what changes
    QRect selectionHardBounds() const { return m_selHardBounds; }   // as drawn: what people read
    int feather() const { return m_feather; }
    void setFeather(int px);                      // the soft edge, live on the current selection
    void selectRect(const QRect &rect);
    void selectPolygon(const QPolygonF &polygon);
    void selectMask(const QImage &hard, const QString &label);   // the wand's; the outline is traced
    void selectAll();
    void deselect();
    void invertSelection();

    // ---- painting --------------------------------------------------------------------------------
    // Why the current layer can't be painted on: "", "locked" or "hidden"
    QString paintBlocker() const;
    bool beginStroke(const BrushSettings &brush, const QColor &colour, bool eraser, QPointF at, qreal pressure, bool hasPressure);
    void strokeTo(QPointF at, qreal pressure);
    void endStroke();
    bool strokeActive() const { return m_stroking; }
    const QList<QPointF> &strokePoints() const { return m_engine.points(); }
    // Tidy shapes: the stroke being drawn becomes `shape`, outlined in the
    // same brush. Undo brings the rough stroke back (two steps at endStroke).
    bool tidyStroke(const ZirahDraw::Shapes::Result &shape, ShapeFill fill, const QColor &fillColour);
    bool strokeTidied() const { return m_tidied; }

    // The shapes tool: shown while dragging, kept on commitShape
    void previewShape(ShapeKind kind, QPointF from, QPointF to, const BrushSettings &brush, ShapeFill fill,
                      const QColor &stroke, const QColor &fillColour);
    void commitShape();
    void cancelShape();
    bool fillAt(QPoint at, const QColor &colour, int tolerance, qreal opacity);
    bool drawText(QPointF topLeft, const QString &text, const QFont &font, const QColor &colour);
    bool fillSelection(const QColor &colour);
    bool clearSelection();
    QImage copySelection() const;                 // the current layer's selected pixels, cropped
    QPoint copyOrigin() const;                    // where the copy came from
    void pasteAsLayer(const QImage &picture, QPoint at, const QString &name);
    bool crop(const QRect &rect);
    QColor colourAt(QPoint at, bool allLayers);

    // ---- floating pixels (Move, Turn or resize) ---------------------------------------------------
    bool lift();                                  // the selection (or the whole layer) comes loose
    bool floating() const { return !m_float.isNull(); }
    const QImage &floatImage() const { return m_float; }
    QRect floatSource() const { return m_floatSource; }
    QTransform floatTransform() const { return m_floatTransform; }
    void setFloatTransform(const QTransform &t);
    void dropFloat(bool keep, const QString &label);

    // ---- adjustments and filters, previewed on the current layer ------------------------------------
    bool previewing() const { return !m_preview.isNull(); }
    void setPreview(const QImage &layerImage);    // the current layer as it would become
    void clearPreview();
    bool applyPreview(const QString &label);
    // Adjust or filter the current layer (only the selection when there is one)
    QImage adjustedLayer(const Adjust &a) const;
    QImage filteredLayer(Filter f, int strength) const;
    QRect workRect() const;                       // the selection's bounds, or the whole picture

  signals:
    void pixelsChanged(const QRect &rect);        // the picture as shown changed there
    void layersChanged();                         // list, names, properties, order
    void thumbnailsChanged();
    void selectionChanged();
    void historyChanged();
    void sizeChanged();
    void modifiedChanged();
    void pathChanged();
    void floatChanged();

  private:
    Layer *layerPtr(quint32 id);
    void applyChange(const Change &c, bool forward);
    void putPixels(quint32 id, const QRect &rect, const QImage &pixels);
    void setSelectionRaw(const QImage &hard, const QPainterPath &outline);
    Change selectionChange(const QImage &newHard, const QPainterPath &newOutline) const;
    void layStroke(const QRect &rect);
    QRect shapeIntoMasks(const QPainterPath &path, bool closed, const BrushSettings &brush, ShapeFill fill, qreal pressure);
    void touched(const QRect &rect);              // composite out of date there, tell the view
    void trimHistory();

    QSize m_size;
    QList<Layer> m_layers;
    int m_current = -1;
    quint32 m_nextId = 0;
    QString m_path;
    bool m_modified = false;

    QImage m_composite;
    QRect m_dirty;
    QImage m_before;                              // the composite without the preview
    QRect m_beforeDirty;

    QList<Step> m_undo, m_redo;

    QImage m_selHard, m_selMask;
    QPainterPath m_selOutline;
    QRect m_selBounds, m_selHardBounds;
    int m_feather = 0;

    // A stroke (or a shape) in progress
    bool m_stroking = false, m_tidied = false, m_shaping = false;
    StrokeEngine m_engine;
    QImage m_strokeBase, m_strokeMask, m_fillMask;
    QColor m_strokeColour, m_fillColour;
    qreal m_strokeOpacity = 1;
    bool m_eraser = false;
    BrushSettings m_brush;
    QRect m_roughRect, m_shapeRect;
    QImage m_rough;

    QImage m_float, m_floatBase, m_floatHard;
    QRect m_floatSource;
    QTransform m_floatTransform;
    QPainterPath m_floatOutline;
    bool m_floatHadSelection = false;

    QImage m_preview;
    quint32 m_previewLayer = 0;

    qreal m_dragStartOpacity = -1;
};

// The clean outline of a recognised shape, and of the shapes tool's kinds
QPainterPath tidyPath(const ZirahDraw::Shapes::Result &shape, qreal width, bool *closed);
QPainterPath shapePath(ShapeKind kind, QPointF from, QPointF to, qreal width, bool *closed);
// Points along a path, close enough for dabs
QList<QPointF> pathPoints(const QPainterPath &path, qreal step);
}
