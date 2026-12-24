#pragma once
// The graph: the worksheet's functions over a grid you can drag and zoom,
// with the roots, crossings and highest and lowest points in view worked out
// numerically, and a trace of every function's value under the pointer.
// Colours and type come from QML (the LCD's ink); functions are drawn from
// the engine's compiled Programs, by name. With showFigure it draws what a
// program plotted instead (the engine's figure: lines, markers, bars, axis
// labels and a legend), in each series' own colour or the ink; noColour
// (Mono) turns colours into line styles.
#include "program.h"

#include <QColor>
#include <QFontMetricsF>
#include <QPen>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QVariantList>

class Plot : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    // [{ name, color, dash }]: dash 0 solid, 1 dashed, 2 dotted
    Q_PROPERTY(QVariantList functions READ functions WRITE setFunctions NOTIFY functionsChanged)
    Q_PROPERTY(double xMin READ xMin NOTIFY viewChanged)
    Q_PROPERTY(double xMax READ xMax NOTIFY viewChanged)
    Q_PROPERTY(double yMin READ yMin NOTIFY viewChanged)
    Q_PROPERTY(double yMax READ yMax NOTIFY viewChanged)
    Q_PROPERTY(QColor gridColor MEMBER m_gridColor NOTIFY styleChanged)
    Q_PROPERTY(int gridStyle MEMBER m_gridStyle NOTIFY styleChanged)           // 0 lines, 1 dotted lines, 2 dots where they cross
    Q_PROPERTY(QColor inkColor MEMBER m_inkColor NOTIFY styleChanged)          // a program's lines without a colour
    Q_PROPERTY(bool noColour MEMBER m_noColour NOTIFY styleChanged)            // Mono: styles, never colours
    Q_PROPERTY(bool showFigure READ showFigure WRITE setShowFigure NOTIFY showFigureChanged)
    Q_PROPERTY(bool hasFigure READ hasFigure NOTIFY showFigureChanged)
    Q_PROPERTY(QColor axisColor MEMBER m_axisColor NOTIFY styleChanged)
    Q_PROPERTY(QColor labelColor MEMBER m_labelColor NOTIFY styleChanged)
    Q_PROPERTY(QColor markFill MEMBER m_markFill NOTIFY styleChanged)
    Q_PROPERTY(QString fontFamily MEMBER m_fontFamily NOTIFY styleChanged)
    Q_PROPERTY(int fontSize MEMBER m_fontSize NOTIFY styleChanged)
    Q_PROPERTY(double hoverPx READ hoverPx WRITE setHoverPx NOTIFY hoverChanged)   // −1: not over the graph
    Q_PROPERTY(QVariantList trace READ trace NOTIFY hoverChanged)                 // [{ name, color, value, py }]
    Q_PROPERTY(QString traceX READ traceX NOTIFY hoverChanged)
    Q_PROPERTY(QVariantList facts READ facts NOTIFY factsChanged)                 // [{ label, value }]

  public:
    explicit Plot(QQuickItem *parent = nullptr);

    QVariantList functions() const { return m_functionsIn; }
    void setFunctions(const QVariantList &list);
    double xMin() const { return m_x0; }
    double xMax() const { return m_x1; }
    double yMin() const { return m_y0; }
    double yMax() const { return m_y1; }
    double hoverPx() const { return m_hoverPx; }
    void setHoverPx(double px);
    QVariantList trace() const { return m_trace; }
    QString traceX() const { return m_traceX; }
    QVariantList facts() const { return m_facts; }
    bool showFigure() const { return m_showFigure; }
    void setShowFigure(bool on);
    bool hasFigure() const;

    Q_INVOKABLE void pan(double dxPx, double dyPx);
    Q_INVOKABLE void zoomAt(double px, double py, double factor);
    Q_INVOKABLE void resetView();
    Q_INVOKABLE void setView(double x0, double x1, double y0, double y1);
    Q_INVOKABLE void fitHeight();

    void paint(QPainter *painter) override;

    /** How the graph writes a number: 0, π, 2π, −1.5, 1.373 */
    static QString number(double v, double scale = 1.0);

  signals:
    void functionsChanged();
    void viewChanged();
    void styleChanged();
    void hoverChanged();
    void factsChanged();
    void showFigureChanged();

  protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

  private:
    struct Fn
    {
        QString name;
        QColor color;
        int dash = 0;
        ProgramPtr program;
    };
    struct Mark
    {
        double x, y;
        int kind;   // 0 root, 1 highest or lowest, 2 crossing
        QColor color;
    };
    double toPx(double x) const { return (x - m_x0) / (m_x1 - m_x0) * width(); }
    double toPy(double y) const { return (1.0 - (y - m_y0) / (m_y1 - m_y0)) * height(); }
    double toX(double px) const { return m_x0 + px / width() * (m_x1 - m_x0); }
    void viewMoved(bool byHand);
    void computeFacts();
    void computeTrace();
    void fitFigure();
    void figureArrived();
    void paintFigure(QPainter *p, const QFontMetricsF &fm);
    QPen linePen(const QColor &colour, int dash, double width) const;

    QVariantList m_functionsIn;
    QList<Fn> m_fns;
    double m_x0 = -10, m_x1 = 10, m_y0 = -6, m_y1 = 6;
    bool m_movedByHand = false;
    QColor m_gridColor = QColor(0, 0, 0, 25), m_axisColor = Qt::gray, m_labelColor = Qt::gray, m_markFill = Qt::white;
    int m_gridStyle = 0;
    QColor m_inkColor = Qt::black;
    bool m_noColour = false;
    bool m_showFigure = false, m_figureConnected = false;
    QString m_fontFamily;
    int m_fontSize = 11;
    double m_hoverPx = -1;
    QVariantList m_trace, m_facts;
    QString m_traceX;
    QList<Mark> m_marks;
    QTimer m_factsTimer;
};
