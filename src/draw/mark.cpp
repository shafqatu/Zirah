#include "mark.h"

#include <QFont>
#include <QFontMetricsF>
#include <QGlyphRun>
#include <QJsonArray>
#include <QPainterPath>
#include <QPolygonF>
#include <QRawFont>
#include <QTextLayout>
#include <cmath>
#include <memory>
#include <vector>

namespace ZirahDraw
{
namespace
{
struct KindInfo { Kind kind; const char *name; };
const KindInfo kinds[] = {
    {Kind::Rect, "rect"}, {Kind::Ellipse, "ellipse"}, {Kind::Line, "line"}, {Kind::Arrow, "arrow"},
    {Kind::Pen, "pen"}, {Kind::Highlighter, "highlighter"}, {Kind::Text, "text"}, {Kind::Step, "step"},
    {Kind::Blur, "blur"}, {Kind::Pixelate, "pixelate"}, {Kind::Spotlight, "spotlight"}, {Kind::Magnify, "magnify"},
    {Kind::Crop, "crop"}, {Kind::Triangle, "triangle"}, {Kind::Diamond, "diamond"},
};
// A file can hold at most this many points per mark; more is a broken or hostile file.
constexpr int maxPoints = 200000;
}

QString kindName(Kind kind)
{
    for (const KindInfo &k : kinds)
        if (k.kind == kind) return QString::fromLatin1(k.name);
    return QString();
}

Kind kindFromName(const QString &name, bool *ok)
{
    for (const KindInfo &k : kinds)
        if (name == QLatin1String(k.name)) {
            if (ok) *ok = true;
            return k.kind;
        }
    if (ok) *ok = false;
    return Kind::Rect;
}

QString fillName(Fill fill) { return fill == Fill::Solid ? "solid" : (fill == Fill::Semi ? "semi" : "none"); }
Fill fillFromName(const QString &name) { return name == "solid" ? Fill::Solid : (name == "semi" ? Fill::Semi : Fill::None); }
QString styleName(Style style) { return style == Style::Sketchy ? "sketchy" : "normal"; }
Style styleFromName(const QString &name) { return name == "sketchy" ? Style::Sketchy : Style::Normal; }

bool isBoxKind(Kind k)
{
    return k == Kind::Rect || k == Kind::Ellipse || k == Kind::Blur || k == Kind::Pixelate || k == Kind::Spotlight
        || k == Kind::Magnify || k == Kind::Crop;
}
bool isPolygonKind(Kind k) { return k == Kind::Triangle || k == Kind::Diamond; }
bool isEffectKind(Kind k) { return k == Kind::Blur || k == Kind::Pixelate || k == Kind::Spotlight || k == Kind::Magnify; }
// Effects and crop stay square to the picture: they work on its pixel grid.
bool canRotate(Kind k)
{
    return k == Kind::Rect || k == Kind::Ellipse || k == Kind::Text || k == Kind::Pen || k == Kind::Highlighter
        || k == Kind::Triangle || k == Kind::Diamond;
}
bool canFill(Kind k) { return k == Kind::Rect || k == Kind::Ellipse || k == Kind::Triangle || k == Kind::Diamond; }
bool scalesPoints(Kind k) { return k == Kind::Pen || k == Kind::Highlighter || isPolygonKind(k); }

QRectF boxRect(const Mark &m)
{
    if (m.points.size() < 2) return m.points.isEmpty() ? QRectF() : QRectF(m.points[0], QSizeF(0, 0));
    return QRectF(m.points[0], m.points[1]).normalized();
}

bool arrowCurved(const Mark &m) { return m.kind == Kind::Arrow && m.points.size() >= 3; }

QPointF arrowControl(const Mark &m)
{
    if (!arrowCurved(m)) return m.points.size() >= 2 ? (m.points[0] + m.points[1]) / 2 : QPointF();
    // B(½) = ¼P0 + ½C + ¼P1 must be the middle point the person dragged
    return 2 * m.points[2] - (m.points[0] + m.points[1]) / 2;
}

qreal stepRadius(const Mark &m) { return std::max<qreal>(6, m.fontSize / 2); }
qreal highlighterWidth(const Mark &m) { return std::max<qreal>(4, m.width * 4.5); }
// Blocks of at least 8 pixels: smaller ones leave text guessable.
qreal effectBlock(const Mark &m) { return std::max<qreal>(8, m.width * 3.5); }

QRectF rawBounds(const Mark &m)
{
    if (m.points.isEmpty()) return QRectF();
    switch (m.kind) {
    case Kind::Line:
    case Kind::Arrow:
        if (m.points.size() < 2) return QRectF(m.points[0], QSizeF(0, 0));
        if (arrowCurved(m)) {
            QPainterPath p(m.points[0]);
            p.quadTo(arrowControl(m), m.points[1]);
            return p.boundingRect();
        }
        return QRectF(m.points[0], m.points[1]).normalized();
    case Kind::Pen:
    case Kind::Highlighter:
    case Kind::Triangle:
    case Kind::Diamond:
        return QPolygonF(m.points).boundingRect();
    case Kind::Text:
        return QRectF(m.points[0], layoutText(m).size);
    case Kind::Step: {
        const qreal r = stepRadius(m);
        return QRectF(m.points[0] - QPointF(r, r), QSizeF(2 * r, 2 * r));
    }
    default:
        return boxRect(m);
    }
}

QPointF pivot(const Mark &m) { return rawBounds(m).center(); }

QTransform markTransform(const Mark &m)
{
    if (m.rotation == 0 || !canRotate(m.kind)) return QTransform();
    const QPointF c = pivot(m);
    QTransform t;
    t.translate(c.x(), c.y());
    t.rotate(m.rotation);
    t.translate(-c.x(), -c.y());
    return t;
}

QRectF visualBounds(const Mark &m)
{
    qreal pad = 0;
    switch (m.kind) {
    case Kind::Arrow: pad = m.width * 3 + 8; break;
    case Kind::Highlighter: pad = highlighterWidth(m) / 2 + 1; break;
    case Kind::Text: pad = std::max<qreal>(2, m.fontSize * 0.12); break;
    case Kind::Step: pad = 2; break;
    case Kind::Blur: case Kind::Pixelate: case Kind::Spotlight: case Kind::Crop: pad = 0; break;
    default: pad = m.width / 2 + std::max<qreal>(1.5, m.width * 0.4) + (m.style == Style::Sketchy ? m.width + 3 : 0); break;
    }
    return markTransform(m).mapRect(rawBounds(m).adjusted(-pad, -pad, pad, pad));
}

// ---- text -----------------------------------------------------------------------------------

QFont textFont(const Mark &m)
{
    QFont f(m.font.isEmpty() ? QStringLiteral("Inter") : m.font);
    f.setPixelSize(std::max(4, int(std::lround(m.fontSize))));
    f.setWeight(QFont::Bold);
    // Unhinted outlines keep the layout the same at every zoom, so the
    // saved picture wraps where the screen did.
    f.setHintingPreference(QFont::PreferNoHinting);
    f.setStyleStrategy(QFont::PreferAntialias);
    return f;
}

qreal textWrapWidth(const Mark &m)
{
    if (m.kind != Kind::Text || m.points.size() < 2) return 0;
    return std::max<qreal>(m.fontSize, m.points[1].x() - m.points[0].x());
}

namespace
{
// Paragraphs laid out with QTextLayout, kept alive while one call uses them.
struct Laid {
    QFont font;
    std::vector<std::unique_ptr<QTextLayout>> paras;
    QList<int> starts;          // each paragraph's first character in the whole text
    QSizeF size;
    qreal lineHeight = 0;
};

void lay(const Mark &m, Laid &out)
{
    out.font = textFont(m);
    const QFontMetricsF fm(out.font);
    out.lineHeight = fm.height();
    const qreal wrap = textWrapWidth(m);
    const QStringList paras = m.text.split(QLatin1Char('\n'));
    qreal y = 0, widest = 0;
    int start = 0;
    for (const QString &para : paras) {
        auto layout = std::make_unique<QTextLayout>(para, out.font);
        QTextOption opt;
        opt.setWrapMode(wrap > 0 ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::NoWrap);
        layout->setTextOption(opt);
        layout->setCacheEnabled(true);
        layout->beginLayout();
        for (;;) {
            QTextLine line = layout->createLine();
            if (!line.isValid()) break;
            // (an unwrapped line still needs a width, or hit tests clamp to its start)
            line.setLineWidth(wrap > 0 ? wrap : 1e6);
            line.setPosition(QPointF(0, y));
            y += line.height();
            widest = std::max(widest, line.naturalTextWidth());
        }
        layout->endLayout();
        out.paras.push_back(std::move(layout));
        out.starts << start;
        start += para.size() + 1;
    }
    out.size = QSizeF(wrap > 0 ? wrap : std::max(widest, m.fontSize * 0.6), std::max(y, out.lineHeight));
}
}

TextLayoutResult layoutText(const Mark &m)
{
    Laid laid;
    lay(m, laid);
    TextLayoutResult r;
    r.size = laid.size;
    for (size_t p = 0; p < laid.paras.size(); ++p) {
        QTextLayout *l = laid.paras[p].get();
        for (int i = 0; i < l->lineCount(); ++i) {
            const QTextLine line = l->lineAt(i);
            TextLine tl;
            tl.text = l->text().mid(line.textStart(), line.textLength());
            tl.start = laid.starts[p] + line.textStart();
            tl.pos = line.position();
            tl.width = line.naturalTextWidth();
            tl.height = line.height();
            tl.ascent = line.ascent();
            r.lines << tl;
        }
    }
    return r;
}

QPainterPath textPath(const Mark &m)
{
    QPainterPath path;
    if (m.points.isEmpty()) return path;
    Laid laid;
    lay(m, laid);
    const QPointF origin = m.points[0];
    for (const auto &l : laid.paras) {
        for (const QGlyphRun &run : l->glyphRuns()) {
            const QRawFont raw = run.rawFont();
            const QList<quint32> glyphs = run.glyphIndexes();
            const QList<QPointF> positions = run.positions();
            for (int i = 0; i < glyphs.size() && i < positions.size(); ++i)
                path.addPath(raw.pathForGlyph(glyphs[i]).translated(origin + positions[i]));
        }
    }
    path.setFillRule(Qt::WindingFill);
    return path;
}

QRectF textCaretRect(const Mark &m, int position)
{
    if (m.points.isEmpty()) return QRectF();
    Laid laid;
    lay(m, laid);
    const QPointF origin = m.points[0];
    for (size_t p = 0; p < laid.paras.size(); ++p) {
        const int start = laid.starts[p];
        QTextLayout *l = laid.paras[p].get();
        if (position < start || position > start + l->text().size()) continue;
        const int local = position - start;
        for (int i = 0; i < l->lineCount(); ++i) {
            const QTextLine line = l->lineAt(i);
            // A position where a wrapped line breaks belongs to the next line
            if (i < l->lineCount() - 1 && local >= l->lineAt(i + 1).textStart()) continue;
            const qreal x = line.cursorToX(local);
            return QRectF(origin + QPointF(x, line.y()), QSizeF(std::max<qreal>(1.5, m.fontSize * 0.08), line.height()));
        }
    }
    return QRectF(origin, QSizeF(std::max<qreal>(1.5, m.fontSize * 0.08), laid.lineHeight));
}

int textPositionAt(const Mark &m, const QPointF &unrotated)
{
    if (m.points.isEmpty()) return 0;
    Laid laid;
    lay(m, laid);
    const QPointF local = unrotated - m.points[0];
    int best = m.text.size();
    for (size_t p = 0; p < laid.paras.size(); ++p) {
        QTextLayout *l = laid.paras[p].get();
        for (int i = 0; i < l->lineCount(); ++i) {
            const QTextLine line = l->lineAt(i);
            const bool lastLine = p == laid.paras.size() - 1 && i == l->lineCount() - 1;
            if (local.y() < line.y() + line.height() || lastLine)
                return laid.starts[p] + line.xToCursor(local.x());
        }
    }
    return best;
}

// ---- JSON -----------------------------------------------------------------------------------

QJsonObject toJson(const Mark &m)
{
    QJsonObject o;
    o["id"] = m.id;
    o["kind"] = kindName(m.kind);
    QJsonArray pts;
    for (const QPointF &p : m.points) pts.append(QJsonArray{p.x(), p.y()});
    o["points"] = pts;
    o["color"] = m.color.name(m.color.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb);
    o["width"] = m.width;
    if (m.fill != Fill::None) o["fill"] = fillName(m.fill);
    if (m.style != Style::Normal) o["style"] = styleName(m.style);
    if (m.rotation != 0) o["rotation"] = m.rotation;
    o["seed"] = double(m.seed);
    if (m.kind == Kind::Text) {
        o["text"] = m.text;
        if (!m.font.isEmpty()) o["font"] = m.font;
    }
    if (m.kind == Kind::Text || m.kind == Kind::Step) o["fontSize"] = m.fontSize;
    if (m.kind == Kind::Step) o["number"] = m.number;
    if (m.kind == Kind::Magnify) o["factor"] = m.factor;
    return o;
}

bool fromJson(const QJsonObject &o, Mark *out)
{
    bool ok = false;
    Mark m;
    m.kind = kindFromName(o.value("kind").toString(), &ok);
    if (!ok) return false;
    m.id = o.value("id").toInt();
    const QJsonArray pts = o.value("points").toArray();
    if (pts.size() > maxPoints) return false;
    for (const QJsonValue &v : pts) {
        const QJsonArray xy = v.toArray();
        if (xy.size() != 2) return false;
        const double x = xy[0].toDouble(), y = xy[1].toDouble();
        if (!std::isfinite(x) || !std::isfinite(y) || std::abs(x) > 1e7 || std::abs(y) > 1e7) return false;
        m.points << QPointF(x, y);
    }
    // Each kind needs its points
    const int need = (m.kind == Kind::Text || m.kind == Kind::Step) ? 1
                   : (m.kind == Kind::Triangle ? 3 : (m.kind == Kind::Diamond ? 4 : 2));
    if (m.points.size() < need) return false;
    const QColor c = QColor::fromString(o.value("color").toString("#DC2626"));
    if (c.isValid()) m.color = c;
    m.width = std::clamp(o.value("width").toDouble(4), 0.5, 400.0);
    m.fill = fillFromName(o.value("fill").toString());
    m.style = styleFromName(o.value("style").toString());
    m.rotation = std::fmod(o.value("rotation").toDouble(0), 360.0);
    if (!std::isfinite(m.rotation)) m.rotation = 0;
    m.seed = quint32(o.value("seed").toDouble(1));
    m.text = o.value("text").toString().left(100000);
    m.font = o.value("font").toString().left(200);
    m.fontSize = std::clamp(o.value("fontSize").toDouble(20), 4.0, 2000.0);
    m.number = std::clamp(o.value("number").toInt(m.kind == Kind::Step ? 1 : 0), 0, 99999);
    m.factor = std::clamp(o.value("factor").toDouble(2), 1.1, 8.0);
    *out = m;
    return true;
}
}
