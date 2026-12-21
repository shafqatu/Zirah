#pragma once
// One mark of a drawing: what it is, where it is and how it looks. Marks are
// plain values so a whole drawing can be copied for undo in one go (the point
// lists are shared until one of them changes).
#include <QColor>
#include <QJsonObject>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QTransform>

class QFont;
class QPainterPath;

namespace ZirahDraw
{
enum class Kind {
    Rect, Ellipse, Line, Arrow, Pen, Highlighter, Text, Step,
    Blur, Pixelate, Spotlight, Magnify, Crop, Triangle, Diamond
};
enum class Fill { None, Solid, Semi };
enum class Style { Normal, Sketchy };

// Geometry by kind (document pixels, y down):
//   Rect, Ellipse, Blur, Pixelate, Spotlight, Crop  points[0], points[1]: opposite corners
//   Magnify                                         the same for the lens, points[2] (optional): the spot it shows
//   Line, Arrow                                     points[0] start, points[1] end; an arrow's points[2]
//                                                   (optional) is a point the curve passes through halfway
//   Pen, Highlighter                                the stroke's points
//   Triangle, Diamond                               the corners
//   Text                                            points[0] top-left; points[1] (optional) sets the wrap width
//   Step                                            points[0] the badge's centre
struct Mark {
    int id = 0;
    Kind kind = Kind::Rect;
    QList<QPointF> points;
    QColor color = QColor(0xDC, 0x26, 0x26);
    qreal width = 4;            // the pen size picked (already in document pixels)
    Fill fill = Fill::None;
    Style style = Style::Normal;
    qreal rotation = 0;         // degrees clockwise, around the centre of the unrotated bounds
    quint32 seed = 1;           // the sketchy style's randomness, fixed per mark so it never wobbles
    QString text;
    qreal fontSize = 20;        // text: pixel size; step: the badge's diameter
    QString font;               // text: family, "" for the default
    int number = 0;             // step: the number shown
    qreal factor = 2;           // magnify: how much larger

    bool operator==(const Mark &) const = default;
};

QString kindName(Kind kind);
Kind kindFromName(const QString &name, bool *ok = nullptr);
QString fillName(Fill fill);
Fill fillFromName(const QString &name);
QString styleName(Style style);
Style styleFromName(const QString &name);

// What a kind takes
bool isBoxKind(Kind kind);        // two corners
bool isPolygonKind(Kind kind);    // Triangle, Diamond
bool isEffectKind(Kind kind);     // changes the picture: Blur, Pixelate, Spotlight, Magnify
bool canRotate(Kind kind);
bool canFill(Kind kind);
bool scalesPoints(Kind kind);     // resized by scaling every point (pen, highlighter, polygons)

QRectF boxRect(const Mark &mark);              // the two corners, normalised
QRectF rawBounds(const Mark &mark);            // unrotated geometry, without the stroke
QPointF pivot(const Mark &mark);               // centre of rawBounds: what rotation turns around
QTransform markTransform(const Mark &mark);    // unrotated → drawn
QRectF visualBounds(const Mark &mark);         // everything drawn, rotation and stroke included
qreal stepRadius(const Mark &mark);
qreal highlighterWidth(const Mark &mark);
qreal effectBlock(const Mark &mark);           // blur/pixelate strength in pixels

// A curved arrow's control point (the curve passes through points[2] halfway)
QPointF arrowControl(const Mark &mark);
bool arrowCurved(const Mark &mark);

// Text layout, shared by drawing, hit tests and the caret
QFont textFont(const Mark &mark);
struct TextLine { QString text; int start = 0; QPointF pos; qreal width = 0; qreal height = 0; qreal ascent = 0; };
struct TextLayoutResult { QList<TextLine> lines; QSizeF size; };
TextLayoutResult layoutText(const Mark &mark);
qreal textWrapWidth(const Mark &mark);         // 0 = no wrapping
QPainterPath textPath(const Mark &mark);       // the glyphs as outlines, unrotated, in document pixels
QRectF textCaretRect(const Mark &mark, int position);
int textPositionAt(const Mark &mark, const QPointF &unrotated);

QJsonObject toJson(const Mark &mark);
bool fromJson(const QJsonObject &o, Mark *mark);
}
